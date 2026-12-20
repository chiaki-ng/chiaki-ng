// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "launchrequest.h"
#include "consolelist.h"
#include "settings.h"

#include <QFileOpenEvent>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>

static constexpr qsizetype max_link_length = 1024;

bool IsAppLink(const QString &text)
{
	return text.startsWith(QStringLiteral("chiaki-ng:"), Qt::CaseInsensitive);
}

std::optional<StreamLink> ParseStreamLink(const QString &text)
{
	if(!IsAppLink(text) || text.size() > max_link_length)
		return std::nullopt;
	const QUrl url(text, QUrl::StrictMode);
	if(!url.isValid() || url.host().compare(QStringLiteral("stream"), Qt::CaseInsensitive) != 0 || !url.userInfo().isEmpty() || url.port() != -1)
		return std::nullopt;
	const QString path = url.path(QUrl::FullyEncoded);
	if(!path.startsWith('/') || path.indexOf('/', 1) != -1)
		return std::nullopt;
	StreamLink link;
	link.console = QUrl::fromPercentEncoding(path.mid(1).toUtf8()).trimmed();
	// By whole characters, since an emoji is two halves that aren't printable alone
	const auto characters = link.console.toUcs4();
	if(link.console.isEmpty() || std::any_of(characters.begin(), characters.end(), [](uint c) { return !QChar::isPrint(c); }))
		return std::nullopt;
	const QString route = QUrlQuery(url).queryItemValue(QStringLiteral("route")).toLower();
	if(route == QStringLiteral("local"))
		link.route = StreamLink::Route::local;
	else if(route == QStringLiteral("remote"))
		link.route = StreamLink::Route::remote;
	return link;
}

std::optional<LaunchOptions> ParseLaunchOptions(bool fullscreen, bool zoom, bool stretch, const QString &passcode, QString *problem)
{
	if(int(fullscreen) + int(zoom) + int(stretch) > 1)
	{
		*problem = QStringLiteral("Must choose between fullscreen, zoom or stretch option.");
		return std::nullopt;
	}
	if(!passcode.isEmpty() && (passcode.length() != 4 || std::any_of(passcode.begin(), passcode.end(), [](QChar c) { return c < '0' || c > '9'; })))
	{
		*problem = QStringLiteral("Login passcode must be 4 digits.");
		return std::nullopt;
	}
	LaunchOptions options;
	options.passcode = passcode;
	if(fullscreen)
		options.window_type = WindowType::Fullscreen;
	else if(zoom)
		options.window_type = WindowType::Zoom;
	else if(stretch)
		options.window_type = WindowType::Stretch;
	return options;
}

std::optional<RegisteredHost> ConsoleToLaunch(const QList<RegisteredHost> &registered, const QString &wanted, QString *problem, const QList<HostMAC> &at_address)
{
	auto found = FindRegisteredConsoles(registered, wanted);
	if(found.size() > 1)
	{
		QList<RegisteredHost> there;
		for(const auto &host : std::as_const(found))
			if(at_address.contains(host.GetServerMAC()))
				there.append(host);
		if(there.size() == 1)
			return there.first();
	}
	if(found.size() == 1)
		return found.first();
	if(found.isEmpty())
	{
		*problem = QStringLiteral("No configuration found for '%1'").arg(wanted);
		return std::nullopt;
	}
	*problem = QStringLiteral("Several consoles are called '%1'. Use the hardware ID of the one you mean:").arg(wanted);
	for(const auto &host : found)
		*problem += QStringLiteral("\n  %1  %2  %3").arg(host.GetServerMAC().ToString(), chiaki_target_is_ps5(host.GetTarget()) ? "PS5" : "PS4", host.GetServerNickname());
	return std::nullopt;
}

void LinkOpener::Open(const QString &link)
{
	if(ready)
		emit opened(link);
	else
		waiting.append(link);
}

void LinkOpener::Start()
{
	ready = true;
	// Only the last one counts: each would ask the same question over the one before
	const QStringList links = std::exchange(waiting, {});
	if(!links.isEmpty())
		emit opened(links.last());
}

bool LinkOpener::eventFilter(QObject *object, QEvent *event)
{
	if(event->type() == QEvent::FileOpen)
	{
		const QString link = static_cast<QFileOpenEvent *>(event)->url().toString(QUrl::FullyEncoded);
		if(IsAppLink(link))
		{
			Open(link);
			return true;
		}
	}
	return QObject::eventFilter(object, event);
}
