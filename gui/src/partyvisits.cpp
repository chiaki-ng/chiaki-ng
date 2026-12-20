// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "partyvisits.h"

#include <QLoggingCategory>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <utility>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

using namespace libchiaking::party;

VoiceProblem ProblemOf(VoiceChatProblem problem)
{
	switch(problem)
	{
		case VoiceChatProblem::join_refused: return VoiceProblem::JoinRefused;
		case VoiceChatProblem::start_refused: return VoiceProblem::StartRefused;
		case VoiceChatProblem::party_unreadable: return VoiceProblem::PartyUnreadable;
		case VoiceChatProblem::bridge_refused: return VoiceProblem::BridgeRefused;
		case VoiceChatProblem::connection_failed: return VoiceProblem::ConnectionFailed;
		case VoiceChatProblem::connection_lost: return VoiceProblem::ConnectionLost;
		case VoiceChatProblem::timeout: return VoiceProblem::Timeout;
		case VoiceChatProblem::party_ended: return VoiceProblem::PartyEnded;
		case VoiceChatProblem::removed: return VoiceProblem::Removed;
		case VoiceChatProblem::leave_incomplete: return VoiceProblem::LeaveIncomplete;
	}
	return VoiceProblem::ConnectionFailed;
}

VoiceProblem ProblemOf(VoiceJoinRefusal refusal)
{
	switch(refusal)
	{
		case VoiceJoinRefusal::signed_out: return VoiceProblem::SignedOut;
		case VoiceJoinRefusal::invalid_party: return VoiceProblem::JoinRefused;
		case VoiceJoinRefusal::unavailable:
		case VoiceJoinRefusal::internal: break;
	}
	return VoiceProblem::Unavailable;
}

struct PartyVisits::Visit final : VoiceChatListener
{
	uint64_t id = 0;
	std::shared_ptr<VoiceSound> sound;
	std::thread thread;

	// What was asked of it, with the connection to tell once there is one. Not held while the core reports
	std::mutex asked_mutex;
	std::unique_ptr<VoiceConnection> connection;
	std::optional<bool> muted;
	std::atomic<bool> leave = false;
	std::chrono::steady_clock::time_point left_at;
	// Nothing recorded goes out from the moment it was asked to leave or to be silent, however long the core takes
	std::atomic<bool> silent = false;

	std::mutex reports_mutex;
	std::condition_variable reported;
	std::deque<VoiceChatStatus> reports;

	void on_status(const VoiceChatStatus &status) override
	{
		{
			const std::lock_guard lock(reports_mutex);
			// Who talks changes often, and only the newest counts
			if(!reports.empty() && reports.back().stage == status.stage)
				reports.back() = status;
			else
				reports.push_back(status);
		}
		reported.notify_one();
	}

	void on_playback(std::span<const std::int16_t> samples) override { sound->Play(samples); }

	std::optional<std::chrono::steady_clock::time_point> waits_until;

	void WaitOnlyUntil(std::chrono::steady_clock::time_point time)
	{
		{
			const std::lock_guard lock(reports_mutex);
			waits_until = time;
		}
		reported.notify_one();
	}

	// Nothing once it has waited for long enough
	std::optional<VoiceChatStatus> Next()
	{
		std::unique_lock lock(reports_mutex);
		reported.wait(lock, [this] { return !reports.empty() || waits_until; });
		if(waits_until && !reported.wait_until(lock, *waits_until, [this] { return !reports.empty(); }))
			return std::nullopt;
		VoiceChatStatus status = std::move(reports.front());
		reports.pop_front();
		return status;
	}
};

PartyVisits::PartyVisits(std::shared_ptr<VoiceSound> sound, QObject *parent)
	: QObject(parent),
	sound(std::move(sound))
{
}

PartyVisits::~PartyVisits()
{
	Finish();
}

void PartyVisits::FinishSoon(std::chrono::milliseconds patience)
{
	Leave();
	for(const auto &one : all)
	{
		const auto visit = one.lock();
		if(!visit)
			continue;
		std::chrono::steady_clock::time_point left_at;
		{
			const std::lock_guard lock(visit->asked_mutex);
			left_at = visit->left_at;
		}
		visit->WaitOnlyUntil(left_at + patience);
	}
}

void PartyVisits::Finish(std::chrono::milliseconds patience)
{
	FinishSoon(patience);
	if(current && current->thread.joinable())
		current->thread.join();
}

void PartyVisits::Start(uint64_t id, Open open)
{
	auto before = std::move(current);
	current = std::make_shared<Visit>();
	current->id = id;
	current->sound = sound;
	std::erase_if(all, [](const auto &one) { return one.expired(); });
	all.push_back(current);
	running++;
	current->thread = std::thread([this, visit = current, before, open = std::move(open)]() mutable { Run(visit, before, std::move(open)); });
}

void PartyVisits::Leave()
{
	if(!current)
		return;
	const std::lock_guard lock(current->asked_mutex);
	if(!current->leave.exchange(true))
		current->left_at = std::chrono::steady_clock::now();
	if(current->connection)
		current->connection->Leave();
}

void PartyVisits::SetMuted(bool muted)
{
	if(!current)
		return;
	const std::lock_guard lock(current->asked_mutex);
	current->muted = muted;
	current->silent = muted;
	if(current->connection)
		current->connection->SetMuted(muted);
}

void PartyVisits::SetMemberMuted(uint64_t member, bool muted)
{
	if(!current)
		return;
	const std::lock_guard lock(current->asked_mutex);
	if(current->connection)
		current->connection->SetMemberMuted(member, muted);
}

void PartyVisits::Run(const std::shared_ptr<Visit> &visit, const std::shared_ptr<Visit> &before, Open open)
{
	// One voice chat and one use of the microphone at a time
	if(before && before->thread.joinable())
		before->thread.join();

	std::optional<VoiceProblem> problem;
	if(!visit->leave)
	{
		auto opened = open(*visit);
		if(opened)
		{
			VoiceConnection *connection = nullptr;
			{
				const std::lock_guard lock(visit->asked_mutex);
				visit->connection = std::move(opened.value());
				connection = visit->connection.get();
				if(visit->muted)
					connection->SetMuted(*visit->muted);
				if(visit->leave)
					connection->Leave();
			}
			bool heard = false;
			for(;;)
			{
				const auto reported = visit->Next();
				if(!reported)
				{
					problem = VoiceProblem::LeaveIncomplete;
					break;
				}
				const auto &status = *reported;
				if(status.stage == VoiceChatStage::left || status.stage == VoiceChatStage::failed)
				{
					if(status.problem)
						problem = ProblemOf(*status.problem);
					else if(status.stage == VoiceChatStage::failed)
						problem = VoiceProblem::ConnectionFailed;
					break;
				}
				if(status.stage == VoiceChatStage::live && !std::exchange(heard, true))
					sound->Start([visit = visit.get(), connection](auto samples) {
						if(!visit->leave && !visit->silent)
							connection->SendMicrophone(samples);
					});
				QMetaObject::invokeMethod(this, [this, id = visit->id, status] { emit Reported(id, status); }, Qt::QueuedConnection);
			}
			if(heard)
				sound->Stop();
			std::unique_ptr<VoiceConnection> closing;
			{
				const std::lock_guard lock(visit->asked_mutex);
				closing = std::move(visit->connection);
			}
		}
		else
			problem = ProblemOf(opened.error());
	}
	// It holds on to the user, and the core may close from here on
	open = nullptr;
	QMetaObject::invokeMethod(this, [this, id = visit->id, problem] {
		running--;
		emit Ended(id, problem);
		if(running == 0)
			emit Idle();
	}, Qt::QueuedConnection);
}
