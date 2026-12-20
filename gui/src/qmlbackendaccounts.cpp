// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// The parts of the backend for several PlayStation accounts in one settings profile

#include "qmlbackend.h"
#include "psnaccountid.h"

#include <algorithm>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

static QString StateName(const SavedAccounts &accounts, const SavedAccount &account)
{
    switch (accounts.KindOf(account.id)) {
    case AccountKind::IdOnly: return QStringLiteral("idOnly");
    case AccountKind::Expired: return QStringLiteral("expired");
    case AccountKind::Signed: break;
    }
    return QStringLiteral("signedIn");
}

QVariantList QmlBackend::accounts() const
{
    QVariantList out;
    const auto &held = settings->Accounts();
    for (const SavedAccount &account : held.All()) {
        out.append(QVariantMap{
            {"id", SavedAccounts::Base64Of(account.id)},
            {"name", held.ShownName(account)},
            {"hasOnlineId", !account.name.isEmpty()},
            {"picture", held.Picture(account.id)},
            {"inUse", account.id == held.InUse()},
            {"state", StateName(held, account)}});
    }
    return out;
}

void QmlBackend::followAccounts()
{
    connect(settings, &Settings::AccountsUpdated, this, &QmlBackend::accountsChanged);
    connect(core.get(), &CoreLibrary::PsnUserChanged, this, &QmlBackend::accountInUseChanged);
    connect(core.get(), &CoreLibrary::PsnUserChanged, this, &QmlBackend::updateSocial);
    connect(core.get(), &CoreLibrary::SignInLoaded, this, &QmlBackend::updateSocial);
    if (account_changes) {
        account_changes->SetSettings(settings);
        return;
    }
    account_changes = new AccountChanges(settings, {
        [this] { return accountBusy(); },
        [this] { forgetAccount(); },
        [this] { core->ReloadSignIn(); },
        [this](quint64 account) {
            if (account == settings->Accounts().InUse())
                social.SignOut();
            core->SignOut(account);
        },
        [this] { refreshPsnToken(); },
        [this] { social.Expire(); }}, this);
    // A voice chat belongs to the account it was joined with, and leaving it still takes that sign-in
    account_changes->wait_before = [this](const AccountChanges::GoOn &go_on) { party_voice->Finish(go_on, account_changes->IsAskedFor()); };
    connect(account_changes, &AccountChanges::changed, this, &QmlBackend::tellSignInChanged);
    connect(account_changes, &AccountChanges::refused, this, &QmlBackend::error);
    connect(account_changes, &AccountChanges::signInNeeded, this, &QmlBackend::psnCredsExpired);
}

AccountChanges::Busy QmlBackend::accountBusy() const
{
    const QString step = qr_sign_in.step();
    return {
        .streaming = session || lifecycle.StreamsAgain(),
        .waiting = autoConnect(),
        .starting = wakeup_start || sign_in_renewal.IsPending(),
        .registering = !findChildren<QmlRegist *>(Qt::FindDirectChildrenOnly).isEmpty(),
        .signing_in = step == QStringLiteral("preparing") || step == QStringLiteral("awaitingApproval") || step == QStringLiteral("signingIn")
            || std::ranges::any_of(findChildren<PSNAccountID *>(Qt::FindDirectChildrenOnly), [](const PSNAccountID *request) { return !request->property("otherProfile").toBool(); })};
}

void QmlBackend::tellSignInChanged()
{
    emit settings_qml->psnRefreshTokenChanged();
    emit settings_qml->psnAuthTokenChanged();
    emit settings_qml->psnAuthTokenExpiryChanged();
    emit settings_qml->psnAccountIdChanged();
    emit accountsChanged();
    emit psnTokenChanged();
    updateSocial();
}

bool QmlBackend::useAccount(const QString &id)
{
    return account_changes->Use(SavedAccounts::IdOf(id));
}

void QmlBackend::playWithAccount(const QString &id, const QString &console)
{
    account_changes->Use(SavedAccounts::IdOf(id), [this, console] { connectToHost(console); });
}

bool QmlBackend::addAccountById(const QString &id, const QString &name)
{
    const quint64 account = SavedAccounts::IdOf(id.trimmed());
    if (!account) {
        emit error(tr("Invalid Account-ID"), tr("The PSN Account-ID must be exactly %1 bytes encoded as base64.").arg(CHIAKI_PSN_ACCOUNT_ID_SIZE));
        return false;
    }
    return account_changes->AddById(account, name.trimmed());
}

void QmlBackend::nameAccount(const QString &id, const QString &name)
{
    settings->NameAccount(SavedAccounts::IdOf(id), name.trimmed());
}

void QmlBackend::signOut(const QString &id)
{
    account_changes->SignOut(SavedAccounts::IdOf(id));
}

void QmlBackend::useAccountOfSetConsole()
{
    if (!autoConnect())
        return;
    if (const quint64 account = settings->OtherAccountOf(console_wait.GetRequest().mac))
        account_changes->UseHere(account);
}
