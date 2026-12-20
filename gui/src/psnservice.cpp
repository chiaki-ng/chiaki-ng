// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "psnservice.h"

#include <QRegularExpression>
#include <QUrl>

#include <algorithm>

namespace consoles = libchiaking::consoles;
namespace messages = libchiaking::messages;
namespace users = libchiaking::users;

namespace
{

class CoreService : public PsnService
{
	public:
		CoreService(libchiaking::ChiakiNg &chiaki, std::shared_ptr<users::PsUser> user) : chiaki(chiaki), user(std::move(user)) {}

		Answer<std::vector<messages::Conversation>> Conversations(const StopToken &stop) override
		{
			return chiaki.messages().conversations(*user, stop);
		}

		Answer<messages::ChatThread> Thread(const std::string &group, const std::string &thread, const std::string &before,
				const StopToken &stop) override
		{
			return chiaki.messages().thread(*user, group, thread, before, stop);
		}

		Answer<messages::ChatMessage> Send(const std::string &group, const std::string &thread, const std::string &text,
				const StopToken &stop) override
		{
			return chiaki.messages().send(*user, group, thread, text, stop);
		}

		Answer<void> MarkRead(const std::string &group, const std::string &thread, const std::string &message,
				const StopToken &stop) override
		{
			return chiaki.messages().mark_read(*user, group, thread, message, stop);
		}

		Answer<std::vector<std::string>> Played(const libchiaking::consoles::HardwareId &console, const StopToken &stop) override
		{
			const auto all = chiaki.consoles().recently_played(*user, stop);
			if(!all)
				return libchiaking::unexpected(all.error());
			std::vector<std::string> titles;
			for(const auto &played : *all)
			{
				if(!played.console || played.console->hardware_id() != console)
					continue;
				for(const auto &title : played.titles)
					titles.push_back(title.title_id());
			}
			return titles;
		}

		Answer<std::vector<consoles::PsnFriend>> Friends(const StopToken &stop) override
		{
			return chiaki.consoles().friends(*user, stop);
		}

		Answer<std::optional<consoles::OwnGameSession>> OwnSession(const libchiaking::NpTitleId &title, consoles::GamePlatform platform,
				const StopToken &stop) override
		{
			return chiaki.consoles().own_game_session(*user, title, platform, stop);
		}

		Answer<consoles::SessionLink> Share(const std::string &session, const StopToken &stop) override
		{
			return chiaki.consoles().share_game_session(*user, session, stop);
		}

		Answer<void> Invite(const consoles::InvitationTarget &target, std::span<const libchiaking::AccountId> accounts, const StopToken &stop) override
		{
			return chiaki.consoles().invite_friends(*user, target, accounts, stop);
		}

		Answer<void> Watch(consoles::AlertWatcher &watcher, const StopToken &stop) override
		{
			return chiaki.consoles().watch_alerts(*user, watcher, stop);
		}

	private:
		libchiaking::ChiakiNg &chiaki;
		std::shared_ptr<users::PsUser> user;
};

class ExpiredService : public PsnService
{
	public:
		Answer<std::vector<messages::Conversation>> Conversations(const StopToken &) override { return Expired(); }
		Answer<messages::ChatThread> Thread(const std::string &, const std::string &, const std::string &, const StopToken &) override { return Expired(); }
		Answer<messages::ChatMessage> Send(const std::string &, const std::string &, const std::string &, const StopToken &) override { return Expired(); }
		Answer<void> MarkRead(const std::string &, const std::string &, const std::string &, const StopToken &) override { return Expired(); }
		Answer<std::vector<std::string>> Played(const libchiaking::consoles::HardwareId &, const StopToken &) override { return Expired(); }
		Answer<std::vector<consoles::PsnFriend>> Friends(const StopToken &) override { return Expired(); }
		Answer<std::optional<consoles::OwnGameSession>> OwnSession(const libchiaking::NpTitleId &, consoles::GamePlatform, const StopToken &) override { return Expired(); }
		Answer<consoles::SessionLink> Share(const std::string &, const StopToken &) override { return Expired(); }
		Answer<void> Invite(const consoles::InvitationTarget &, std::span<const libchiaking::AccountId>, const StopToken &) override { return Expired(); }
		Answer<void> Watch(consoles::AlertWatcher &, const StopToken &) override { return Expired(); }

	private:
		static libchiaking::Unexpected<users::Unanswered> Expired()
		{
			return libchiaking::unexpected(users::Unanswered{users::Unanswered::Reason::sign_in_expired});
		}
};

}

std::shared_ptr<PsnService> CorePsnService(libchiaking::ChiakiNg &chiaki, std::shared_ptr<users::PsUser> user)
{
	return std::make_shared<CoreService>(chiaki, std::move(user));
}

std::shared_ptr<PsnService> ExpiredPsnService()
{
	return std::make_shared<ExpiredService>();
}

PsnPause::PsnPause(int first_ms, int longest_ms) : first_ms(first_ms), longest_ms(longest_ms), next_ms(first_ms)
{
	clock.start();
}

void PsnPause::SlowDown(qint64 asked)
{
	if(IsOn() || asked < answered_ms)
		return;
	began_ms = clock.elapsed();
	until_ms = began_ms + next_ms;
	next_ms = std::min(next_ms * 2, longest_ms);
}

void PsnPause::Worked(qint64 asked)
{
	answered_ms = std::max(answered_ms, asked);
	if(asked < began_ms)
		return;
	const bool was_on = IsOn();
	Reset();
	if(!was_on)
		return;
	for(const auto &told : listeners)
		told();
}

void PsnPause::Reset()
{
	began_ms = -1;
	until_ms = 0;
	next_ms = first_ms;
}

int PsnPause::Left() const
{
	return static_cast<int>(std::max<qint64>(0, until_ms - clock.elapsed()));
}

PsnTrouble PsnTroubleOf(const users::Unanswered &why)
{
	using Reason = users::Unanswered::Reason;
	switch(why.reason)
	{
		case Reason::signed_out:
		case Reason::sign_in_expired:
		case Reason::store_access_lapsed:
		case Reason::remote_play_access_missing:
			return PsnTrouble::SignIn;
		case Reason::rejected:
			return PsnTrouble::Refused;
		case Reason::rate_limited:
			return PsnTrouble::SlowDown;
		default:
			return PsnTrouble::Unavailable;
	}
}

QString NameOf(PsnTrouble failure)
{
	switch(failure)
	{
		case PsnTrouble::None: return QString();
		case PsnTrouble::SignIn: return QStringLiteral("signIn");
		case PsnTrouble::Refused: return QStringLiteral("refused");
		case PsnTrouble::SlowDown: return QStringLiteral("slowDown");
		case PsnTrouble::Unavailable: break;
	}
	return QStringLiteral("unavailable");
}

QString PsnName(const std::string &name)
{
	static const QRegularExpression marks(QStringLiteral("[\\x{200E}\\x{200F}\\x{202A}-\\x{202E}\\x{2066}-\\x{2069}\\p{Cc}]"));
	return QString::fromStdString(name).replace(marks, QStringLiteral(" ")).simplified();
}

QString SecureAddress(const std::string &address, bool upgrade)
{
	QUrl url(QString::fromStdString(address), QUrl::StrictMode);
	if(upgrade && url.scheme() == QLatin1String("http"))
		url.setScheme(QStringLiteral("https"));
	return url.isValid() && url.scheme() == QLatin1String("https") && !url.host().isEmpty() ? url.toString(QUrl::FullyEncoded) : QString();
}
