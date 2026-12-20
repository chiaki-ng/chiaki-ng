// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "psninvite.h"

#include <QPointer>

#include <algorithm>

namespace consoles = libchiaking::consoles;

namespace
{

// Of what was played last, only these may be the game that runs
constexpr size_t MOST_TITLES = 3;

// What was said about a session that is over says nothing about the next
void ForgetOld(QString &failure)
{
	if(failure == QStringLiteral("gone") || failure == QStringLiteral("moved"))
		failure.clear();
}

const libchiaking::users::Unanswered NOT_ASKED{libchiaking::users::Unanswered::Reason::unavailable};

}

PsnInvite::PsnInvite(PsnFriends *friends, QThreadPool *pool, std::shared_ptr<PsnPause> pause, QObject *parent)
	: QObject(parent),
	pause(std::move(pause)),
	friends(friends),
	invite_call(this, pool)
{
	connect(friends, &PsnFriends::friendsChanged, this, &PsnInvite::KeepListed);
}

void PsnInvite::SetService(std::shared_ptr<PsnService> service)
{
	if(!service && !this->service)
		return;
	this->service = std::move(service);
	Forget();
	// It was the party of the account before
	target.reset();
	emit inviteChanged();
}

void PsnInvite::SetTarget(std::optional<Target> target)
{
	if(this->target && target && this->target->kind == target->kind && this->target->session_id == target->session_id)
		return;
	Forget();
	this->target = std::move(target);
	emit inviteChanged();
}

void PsnInvite::Forget()
{
	invite_call.Cancel();
	chosen.clear();
	failure.clear();
	invited = 0;
	maybe_invited = 0;
}

// Who isn't a friend any more can't be invited
void PsnInvite::KeepListed()
{
	QSet<QString> listed;
	for(const auto &someone : friends->All())
		listed.insert(PsnFriends::KeyOf(someone.account_id));
	if(!listed.contains(chosen))
	{
		chosen.intersect(listed);
		emit inviteChanged();
	}
}

void PsnInvite::choose(const QString &key)
{
	if(!std::ranges::any_of(friends->All(), [&key](const auto &someone) { return PsnFriends::KeyOf(someone.account_id) == key; }))
		return;
	if(!chosen.remove(key))
		chosen.insert(key);
	failure.clear();
	invited = 0;
	maybe_invited = 0;
	emit inviteChanged();
}

void PsnInvite::invite()
{
	if(!CanInvite())
		return;
	std::vector<libchiaking::AccountId> accounts;
	for(const auto &someone : friends->All())
	{
		if(chosen.contains(PsnFriends::KeyOf(someone.account_id)))
			accounts.push_back(someone.account_id);
	}
	failure.clear();
	invited = 0;
	maybe_invited = 0;
	invite_call.Start([service = service, target = *target, accounts, check = BeforeInviting(), clock = pause->Clock()](const auto &stop) {
		Sent sent;
		sent.asked = clock.elapsed();
		if(check)
		{
			const auto now = check(*service, stop);
			if(!now)
			{
				sent.error = now.error();
				return sent;
			}
			sent.checked = true;
			sent.session = *now;
			if(!*now || (*now)->session_id != target.session_id)
				return sent;
		}
		// In groups from here, as after a failure the core doesn't say which of its own went out
		sent.tried = true;
		const std::span<const libchiaking::AccountId> all(accounts);
		while(sent.accepted < all.size())
		{
			const auto group = all.subspan(sent.accepted, std::min(MOST_AT_ONCE, all.size() - sent.accepted));
			sent.asked = clock.elapsed();
			if(const auto answer = service->Invite(target, group, stop); !answer)
			{
				sent.error = answer.error();
				return sent;
			}
			sent.accepted += group.size();
		}
		return sent;
	}, [this, accounts, session = target->session_id](const Sent &sent) { Finish(accounts, session, sent); });
	emit inviteChanged();
}

void PsnInvite::Finish(const std::vector<libchiaking::AccountId> &accounts, const std::string &session, const Sent &sent)
{
	const auto unselect = [&](size_t from, size_t count) {
		for(size_t i = from; i < from + count; i++)
			chosen.remove(PsnFriends::KeyOf(accounts[i]));
		return static_cast<int>(count);
	};
	invited = unselect(0, sent.accepted);
	maybe_invited = 0;
	failure.clear();
	if(sent.error)
	{
		const auto trouble = PsnTroubleOf(*sent.error);
		if(trouble == PsnTrouble::SlowDown)
			pause->SlowDown(sent.asked);
		failure = NameOf(trouble);
		if(sent.tried && trouble == PsnTrouble::Unavailable)
		{
			maybe_invited = unselect(sent.accepted, std::min(MOST_AT_ONCE, accounts.size() - sent.accepted));
			failure = QStringLiteral("maybe");
		}
	}
	else
		pause->Worked(sent.asked);
	if(sent.checked)
	{
		if(!sent.session)
			failure = QStringLiteral("gone");
		else if(sent.session->session_id != session)
			failure = QStringLiteral("moved");
		Checked(sent.session);
	}
	emit inviteChanged();
}

std::optional<libchiaking::NpTitleId> TitleIdOf(const std::string &title)
{
	// A console leaves the last part out
	return libchiaking::NpTitleId::parse(title.size() == 9 ? title + "_00" : title);
}

PsnGameInvite::PsnGameInvite(PsnFriends *friends, QThreadPool *pool, std::shared_ptr<PsnPause> pause, QObject *parent)
	: PsnGameInvite(friends, pool, std::move(pause), parent, Pace()) {}

PsnGameInvite::PsnGameInvite(PsnFriends *friends, QThreadPool *pool, std::shared_ptr<PsnPause> pause, QObject *parent, Pace pace)
	: PsnInvite(friends, pool, std::move(pause), parent),
	pace(pace),
	look_call(this, pool),
	link_call(this, pool)
{
	look_timer.setSingleShot(true);
	connect(&look_timer, &QTimer::timeout, this, [this] {
		if(this->pause->IsOn())
			LookLater();
		else
			Look();
	});
	this->pause->WhenCutShort([self = QPointer(this)] {
		if(self && self->look_timer.isActive())
			self->LookLater();
	});
}

void PsnGameInvite::SetService(std::shared_ptr<PsnService> service)
{
	PsnInvite::SetService(std::move(service));
	if(std::exchange(started, false))
		start();
}

void PsnGameInvite::RenewService(std::shared_ptr<PsnService> service)
{
	PsnInvite::RenewService(std::move(service));
	if(session_failure == NameOf(PsnTrouble::SignIn))
		lookAgain();
	else if(look_call.IsRunning())
	{
		// The old one would still answer it
		looks--;
		Look();
	}
}

void PsnGameInvite::SetGame(std::optional<Game> game)
{
	this->game = std::move(game);
	Forget();
	emit inviteChanged();
	if(std::exchange(started, false))
		start();
}

void PsnGameInvite::Forget()
{
	PsnInvite::Forget();
	look_wanted = false;
	look_timer.stop();
	look_call.Cancel();
	played = std::make_shared<Played>();
	SetSession({});
	session_failure.clear();
	ForgetLink();
}

void PsnGameInvite::ForgetLink()
{
	link_call.Cancel();
	link.clear();
	link_picture.clear();
	share_failure.clear();
}

void PsnGameInvite::SetSession(const OwnSession &now)
{
	if(!now || !session || now->session_id != session->session_id)
	{
		link.clear();
		link_picture.clear();
	}
	session = now;
	target.reset();
	if(now)
		target = Target{.kind = Target::Kind::game, .session_id = now->session_id};
}

QString PsnGameInvite::Session() const
{
	if(session)
		return QStringLiteral("found");
	// Also while looking again, until that has an answer
	if(!session_failure.isEmpty())
		return QStringLiteral("failed");
	return look_call.IsRunning() && looks <= 1 ? QStringLiteral("finding") : QStringLiteral("none");
}

void PsnGameInvite::start()
{
	if(started || !service || !game)
		return;
	started = true;
	looks = 0;
	// Another game may be running by now
	SetSession({});
	session_failure.clear();
	ForgetLink();
	played = std::make_shared<Played>();
	Look();
}

void PsnGameInvite::stop()
{
	if(!started)
		return;
	started = false;
	look_wanted = false;
	look_timer.stop();
	look_call.Cancel();
	link_call.Cancel();
	emit inviteChanged();
}

void PsnGameInvite::rest(bool resting)
{
	if(this->resting == resting)
		return;
	this->resting = resting;
	if(!resting)
	{
		if(std::exchange(look_wanted, false))
			LookLater(0);
		return;
	}
	if(look_call.IsRunning())
	{
		look_call.Cancel();
		looks--;
		look_wanted = true;
	}
	if(look_timer.isActive())
	{
		look_timer.stop();
		look_wanted = true;
	}
}

void PsnGameInvite::lookAgain()
{
	if(!started || session || look_call.IsRunning())
		return;
	looks = 0;
	session_failure.clear();
	Look();
}

void PsnGameInvite::LookLater()
{
	LookLater(looks <= pace.early_looks ? pace.look_ms : pace.later_look_ms);
}

void PsnGameInvite::LookLater(int wait)
{
	if(resting)
		look_wanted = true;
	else
		look_timer.start(std::max(wait, pause->Left()));
}

void PsnGameInvite::Look()
{
	if(!started || !service || !game)
		return;
	look_timer.stop();
	if(resting)
	{
		look_wanted = true;
		emit inviteChanged();
		return;
	}
	// One game at a time, so looking for several asks for no more
	look_call.Start([service = service, game = *game, played = played, turn = looks, clock = pause->Clock()](const auto &stop) -> Found {
		auto running = game.running(stop);
		qint64 asked = clock.elapsed();
		if(!running && game.console)
		{
			{
				QMutexLocker lock(&played->mutex);
				running = played->titles;
			}
			if(!running)
			{
				auto last = service->Played(*game.console, stop);
				if(!last)
					return {libchiaking::unexpected(last.error()), {}, asked};
				if(last->size() > MOST_TITLES)
					last->resize(MOST_TITLES);
				running = std::move(*last);
				QMutexLocker lock(&played->mutex);
				played->titles = running;
			}
		}
		std::vector<libchiaking::NpTitleId> titles;
		for(const auto &title : running.value_or(std::vector<std::string>()))
		{
			if(const auto id = TitleIdOf(title); id && std::ranges::find(titles, *id) == titles.end())
				titles.push_back(*id);
		}
		if(titles.empty())
			return {OwnSession(), {}, asked};
		const auto &title = titles[static_cast<size_t>(turn) % titles.size()];
		asked = clock.elapsed();
		return {service->OwnSession(title, game.platform, stop), title, asked};
	}, [this](const Found &found) {
		const auto trouble = found.answer ? PsnTrouble::None : PsnTroubleOf(found.answer.error());
		session_failure = NameOf(trouble);
		if(found.answer)
		{
			pause->Worked(found.asked);
			title = found.title;
			SetSession(*found.answer);
			if(session)
			{
				ForgetOld(failure);
				ForgetOld(share_failure);
			}
		}
		else if(trouble == PsnTrouble::SlowDown)
			pause->SlowDown(found.asked);
		// The game may go online while this is open, and a lost connection come back
		if(!session && trouble != PsnTrouble::SignIn && trouble != PsnTrouble::Refused)
			LookLater();
		emit inviteChanged();
	});
	looks++;
	emit inviteChanged();
}

PsnInvite::Check PsnGameInvite::BeforeInviting() const
{
	if(!title || !game)
		return {};
	return [title = *title, platform = game->platform](PsnService &service, const PsnService::StopToken &stop) { return service.OwnSession(title, platform, stop); };
}

void PsnGameInvite::Checked(const OwnSession &now)
{
	SetSession(now);
	// This one works, whatever became of the one before
	if(now && failure != QStringLiteral("moved"))
		ForgetOld(share_failure);
	if(!now && started && !look_call.IsRunning())
		LookLater();
}

void PsnGameInvite::share()
{
	const auto check = BeforeInviting();
	if(!CanShare() || !check || link_call.IsRunning())
		return;
	share_failure.clear();
	link_call.Start([service = service, check, id = session->session_id, clock = pause->Clock()](const auto &stop) -> Shared {
		const qint64 asked = clock.elapsed();
		Shared shared{check(*service, stop), libchiaking::unexpected(NOT_ASKED), asked};
		if(shared.session && *shared.session && (*shared.session)->session_id == id && (*shared.session)->open_to_anyone)
		{
			shared.asked = clock.elapsed();
			shared.link = service->Share(id, stop);
		}
		return shared;
	}, [this, id = session->session_id](const Shared &shared) {
		const auto failed = [this, &shared](const auto &error) {
			if(PsnTroubleOf(error) == PsnTrouble::SlowDown)
				pause->SlowDown(shared.asked);
			share_failure = NameOf(PsnTroubleOf(error));
		};
		if(!shared.session)
			failed(shared.session.error());
		else
		{
			const auto &now = *shared.session;
			if(now && now->session_id == id)
				ForgetOld(failure);
			share_failure.clear();
			Checked(now);
			if(!now)
				share_failure = QStringLiteral("gone");
			else if(now->session_id != id)
				share_failure = QStringLiteral("moved");
			else if(now->open_to_anyone && !shared.link)
				failed(shared.link.error());
			else if(now->open_to_anyone)
			{
				link = SecureAddress(shared.link->url);
				link_picture = link.isEmpty() ? QString() : SecureAddress(shared.link->image_url);
				if(link.isEmpty())
					share_failure = NameOf(PsnTrouble::Unavailable);
			}
		}
		emit inviteChanged();
	});
	emit inviteChanged();
}
