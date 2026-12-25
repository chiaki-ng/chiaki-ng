// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_SAVEDACCOUNTS_H
#define CHIAKI_SAVEDACCOUNTS_H

#include "host.h"

#include <QList>
#include <QMap>
#include <QString>

#include <functional>
#include <optional>

class QSettings;

// One PlayStation account of a profile, as it is saved
struct SavedAccount
{
	quint64 id = 0;
	QString name;
	// Remote Play access
	QString token;
	QString token_expiry; // as Settings writes it
	QString refresh_token;
	QString device_id;
	// Access to PSN's own pages, which only a QR code sign-in brings
	QString app_token;
	qint64 app_token_expiry = 0;
	QString app_refresh_token;

	bool HasSignIn() const { return !refresh_token.isEmpty(); }
	bool operator==(const SavedAccount &) const = default;
};

enum class AccountKind { Signed, IdOnly, Expired };

// The accounts of one profile. The one in use is in the keys that every version knows, and the others are
// beside them. See doc/saved-accounts.md for what is where and why in this order.
class SavedAccounts
{
	public:
		explicit SavedAccounts(QSettings &settings);

		// The account that this copy of the app uses, zero when there is none. Another copy can use another one.
		quint64 InUse() const;
		// The one that the next start of the app uses, and that every version knows
		quint64 InFile() const;
		// What is saved of the one in use, which is a sign-in without an ID where a released version saved that
		SavedAccount Current() const;
		// Whether this is an account that is kept but not the one the file has in use
		bool IsOther(quint64 id) const;
		bool Holds(quint64 id) const { return id && (id == InFile() || IsOther(id)); }
		bool HasOthers() const;
		static bool HasOthers(QSettings &settings);
		// In the order they were added
		QList<SavedAccount> All() const;
		std::optional<SavedAccount> Find(quint64 id) const;

		// Writes an account where it is, or beside the others when it is new
		void Save(const SavedAccount &account);
		// Makes this the account in use, which is false when it isn't held. The one before joins the others.
		bool Use(quint64 id);
		// The same for this copy of the app alone, until it ends
		bool UseHere(quint64 id);
		// Forgets an account; if it was in use, the first of the others takes its place. 0 is a sign-in without
		// an ID, which is in use.
		void Remove(quint64 id);

		AccountKind KindOf(quint64 id) const;
		void SetKind(quint64 id, AccountKind kind);
		QString Picture(quint64 id) const;
		void SetPicture(quint64 id, const QString &address);
		// What somebody calls it here, where the online ID isn't known. Kept apart, as the online ID goes to PlayStation.
		QString OwnName(quint64 id) const;
		void SetOwnName(quint64 id, const QString &name);
		// The online ID, or else that name
		QString ShownName(const SavedAccount &account) const;

		// The account that whoever wrote the file had in use, though it can have gone since. To be asked before
		// this is made, which notes the one that is in use then.
		static quint64 UsedBefore(const QSettings &settings);
		// Notes whose the keys of the account in use are, for when a released version changes them
		void NoteInUse();
		// This copy of the app keeps an account from here on, also when the one it had was signed out elsewhere
		void Settle() const;

		// Takes everything of the other accounts out of a file that leaves this computer
		static void LeaveOut(QSettings &settings);
		// Puts them back after an import has filled the profile with a file that has none of them
		static void KeepThrough(QSettings &target, const std::function<void()> &import);

		static quint64 IdOf(const QString &base64);
		// An ID someone typed: the base64 form, or the account number PSN's web pages show; 0 for neither
		static quint64 IdOfTyped(const QString &text);
		static QString Base64Of(quint64 id);

	private:
		// Read each time, as a profile can be open twice for a moment when it is loaded again
		QList<quint64> Others() const;
		SavedAccount ReadOther(quint64 id) const;
		SavedAccount ReadInFile() const;
		void WriteInFile(const SavedAccount &account);
		void WriteOther(const SavedAccount &account);
		void DropOther(quint64 id);
		// Whether it stays once another account is in use, unlike an ID that was only typed to register a console
		bool IsKept(const SavedAccount &account) const;
		void UseFirst();
		void Repair();
		void ForgetLast();
		int PlaceOf(quint64 id) const;

		QSettings &settings;
		mutable quint64 here = 0;
};

// Of what was saved, only the parts that changed since the account was given out (base) are taken over
SavedAccount MergedSignIn(const SavedAccount &base, const SavedAccount &saved, const SavedAccount &current);

// The pairings of one profile's consoles: registered has one for each console, that of the account in use where
// it has one, and others the rest
struct SavedPairings
{
	QMap<HostMAC, RegisteredHost> registered;
	QList<RegisteredHost> others;

	// Whether pairings are kept beside the rows, also when those were only about to be
	static bool SayWhose(QSettings &settings);
	// used_before is whose pairings are that a version made which doesn't say it
	void Load(QSettings &settings, quint64 in_use, quint64 used_before);
	// Where several accounts are held, each pairing is also kept by itself, which tells whose it is
	void Save(QSettings &settings, bool several, quint64 in_file) const;
	// A new pairing, or a change to a known one. Another account's is kept beside it only when several are held.
	void Add(const RegisteredHost &host, const SavedAccounts &accounts);
	std::optional<RegisteredHost> Find(const HostMAC &mac, quint64 account, quint64 in_use) const;
	// Puts this account's pairings in front
	void Use(quint64 account);
	// Says whose the registered pairings are that have no account
	void Claim(quint64 account);
	void Remove(const HostMAC &mac);
	// Takes one account's pairing away; the console goes with the last one
	void RemovePairing(const HostMAC &mac, quint64 account, quint64 in_use);
	QList<RegisteredHost> All() const;
};

#endif // CHIAKI_SAVEDACCOUNTS_H
