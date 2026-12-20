// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// The parts of the backend the library and account screens ask for: consoles by hardware id, links and the account

#include "qmlbackend.h"
#include "consolelist.h"
#include "launchrequest.h"

#include <QtConcurrent>

using namespace libchiaking;

static HostMAC MacOf(const QString &mac)
{
    const QByteArray bytes = QByteArray::fromHex(mac.toUtf8());
    return bytes.size() == 6 ? HostMAC(reinterpret_cast<const uint8_t *>(bytes.constData())) : HostMAC();
}

void QmlBackend::addManualHost(const QString &mac, const QString &address)
{
    const HostMAC console = MacOf(mac);
    const bool registered = settings->GetRegisteredHostRegistered(console);
    settings->SetManualHost(ManualHost(-1, address, registered, registered ? console : HostMAC()));
}

// The console that is waited for has been found on this network
void QmlBackend::connectNearby()
{
    if (!console_wait.WantsNearby())
        return;
    const auto wanted = console_wait.GetRequest();
    const auto server = displayServer(wanted.mac.ToString());
    if (server.discovered && !connectTo(server, false, wanted.options))
        console_wait.GiveUp();
}

void QmlBackend::connectOverInternet()
{
    const auto wanted = console_wait.GetRequest();
    if (PsnHostOf(wanted.mac, PairConsoles(settings->GetRegisteredHosts(), psn_hosts))) {
        // Renewing the sign-in first may take a while
        console_wait.Hold();
        if (!connectTo(displayServer(wanted.mac.ToString()), true, wanted.options))
            console_wait.GiveUp();
    } else if (!settings->GetPsnRefreshToken().isEmpty()) {
        refreshPsnToken();
    } else if (!console_wait.WantsNearby()) {
        emit error(tr("Couldn't start the stream"), tr("Sign in to PlayStation to play over the internet."));
        console_wait.GiveUp();
    }
}

void QmlBackend::endWait()
{
    console_wait.Stop();
    if (std::exchange(discovery_for_wait, false))
        setDiscoveryEnabled(false);
}

void QmlBackend::waitGaveUp()
{
    endWait();
    sign_in_renewal.Cancel();
    window->setWindowAdjustable(true);
    emit wakeupStartFailed();
    emit autoConnectChanged();
}

void QmlBackend::startStream(const ConsoleWait::Request &request)
{
    if (leaves_app)
        return;
    // Both can have come up while this waited for its account
    if (opens_profile || session) {
        emit error(tr("Couldn't start the stream"), opens_profile ? tr("Another profile is opening. Try again in a moment.")
            : tr("Another stream is already starting or playing."));
        return;
    }
    // For what starts a stream by itself: the account the console is paired for goes with it
    if (const quint64 account = settings->OtherAccountOf(request.mac)) {
        account_changes->UseHere(account, [this, request] { startStream(request); });
        return;
    }
    if (!settings->GetRegisteredHostRegistered(request.mac)) {
        emit error(tr("Couldn't start the stream"), tr("This console isn't registered any more."));
        return;
    }
    const bool over_internet = request.route == QStringLiteral("remote");
    const auto server = displayServer(request.mac.ToString());
    if (over_internet ? PsnHostOf(request.mac, PairConsoles(settings->GetRegisteredHosts(), psn_hosts)).has_value() : server.discovered) {
        if (!connectTo(server, over_internet, request.options))
            window->setWindowAdjustable(true);
        return;
    }
    // Not found yet: wait for it the way connecting at launch does
    if (!discoveryEnabled() && !over_internet) {
        discovery_for_wait = true;
        setDiscoveryEnabled(true);
    }
    console_wait.Start(request);
    emit autoConnectChanged();
    emit wakeupStartInitiated();
}

void QmlBackend::streamConsole(const QString &mac, const QString &route)
{
    if (session || autoConnect()) {
        emit error(tr("Couldn't start the stream"), tr("Another stream is already starting or playing."));
        return;
    }
    startStream({MacOf(mac), route, {}});
}

void QmlBackend::launchConsole(const HostMAC &mac, const LaunchOptions &options)
{
    startStream({mac, QString(), options});
}

void QmlBackend::openLink(const QString &text)
{
    const auto link = ParseStreamLink(text);
    if (!link) {
        emit error(tr("Couldn't open the link"), tr("chiaki-ng doesn't know this kind of link."));
        return;
    }
    // Also those of other accounts, which are then taken into use
    const auto registered = settings->GetConsoles();
    const auto consoles = FindRegisteredConsoles(registered, link->console);
    // What the link says is not repeated: anyone can have written it
    if (consoles.isEmpty()) {
        emit error(tr("Couldn't start the stream"), tr("The console the link names isn't registered here."));
        return;
    }
    if (session || autoConnect()) {
        emit error(tr("Couldn't start the stream"), tr("Another stream is already starting or playing."));
        return;
    }
    const auto &console = consoles.first();
    QString name = console.GetServerNickname();
    // Several of one name are told apart by the end of their hardware id, as in their settings
    if (std::count_if(registered.begin(), registered.end(), [&name](const RegisteredHost &host) { return host.GetServerNickname().compare(name, Qt::CaseInsensitive) == 0; }) > 1)
        name = tr("%1 (%2, hardware ID ending in %3)").arg(name, chiaki_target_is_ps5(console.GetTarget()) ? "PS5" : "PS4", console.GetServerMAC().ToString().right(4).toUpper());
    emit streamLinkRequested(name, console.GetServerMAC().ToString(),
        link->route == StreamLink::Route::local ? QStringLiteral("local") : link->route == StreamLink::Route::remote ? QStringLiteral("remote") : QString());
}

QString QmlBackend::consoleAddress(const QString &mac) const
{
    return ConsoleAddress(settings->GetManualHosts(), MacOf(mac));
}

bool QmlBackend::setConsoleAddress(const QString &mac, const QString &address)
{
    if (!settings->GetRegisteredHostRegistered(MacOf(mac)))
        return false;
    return SetConsoleAddress(settings, MacOf(mac), address);
}

void QmlBackend::forgetConsolePin(const QString &mac)
{
    if (!settings->GetRegisteredHostRegistered(MacOf(mac)))
        return;
    settings->ChangePairing(settings->GetRegisteredHost(MacOf(mac)), [](RegisteredHost &host) { host.SetConsolePin(host, QString()); });
}

void QmlBackend::dismissAllInvitations()
{
    const auto user = core->PsnAppUser();
    if (!user || game_invitations.empty())
        return;
    auto ids = game_invitations.front().notification_ids;
    for (size_t i = 1; i < game_invitations.size(); i++)
        ids.insert(ids.end(), game_invitations[i].notification_ids.begin(), game_invitations[i].notification_ids.end());
    dismissed_notifications.insert(ids.begin(), ids.end());
    for (const auto &invitation : game_invitations)
        social.Alerts()->Forget(QString::fromStdString(invitation.session_id));
    game_invitations.clear();
    shown_invitations.clear();
    unread_invitations = 0;
    emit invitationsChanged();
    invitation_dismissals.removeIf([](const QFuture<void> &dismissal) { return dismissal.isFinished(); });
    invitation_dismissals.append(QtConcurrent::run([library = core.get(), user, ids, stop = invitation_stop.token()] {
        static_cast<void>(library->Chiaki().consoles().dismiss_invitations(*user, ids, stop));
    }));
}

void QmlBackend::stopAccountWork()
{
    account_stop.request_stop();
    account_future.waitForFinished();
    account_run++;
}

void QmlBackend::forgetAccountDetails()
{
    stopAccountWork();
    account_details.clear();
    emit accountDetailsChanged();
}

void QmlBackend::loadAccountDetails()
{
    if (account_future.isRunning())
        return;
    core->ReloadSignIn();
    const auto user = core->PsnAppUser();
    if (!user)
        return;
    const quint64 account = settings->Accounts().InUse();
    account_stop = {};
    account_future = QtConcurrent::run([this, user, account, run = account_run, stop = account_stop.token()] {
        QVariantMap details;
        if (const auto profile = user->get_my_profile(stop); profile && profile->avatar_url)
            details.insert("avatar", QString::fromStdString(*profile->avatar_url));
        if (stop.stop_requested())
            return;
        if (const auto answer = user->get_my_membership(stop)) {
            const auto &membership = answer->membership;
            if (const auto member = membership.is_ps_plus_member())
                details.insert("plus", *member);
            if (const auto tier = membership.tier()) {
                using Tier = std::decay_t<decltype(*tier)>;
                details.insert("tier", *tier == Tier::premium ? QStringLiteral("premium") : *tier == Tier::extra ? QStringLiteral("extra")
                    : *tier == Tier::essential ? QStringLiteral("essential") : QString());
            }
        }
        if (stop.stop_requested())
            return;
        QMetaObject::invokeMethod(this, [this, run, account, details] {
            if (run != account_run)
                return;
            account_details = details;
            if (const QString picture = details.value("avatar").toString(); !picture.isEmpty())
                settings->SetAccountPicture(account, picture);
            emit accountDetailsChanged();
        }, Qt::QueuedConnection);
    });
}
