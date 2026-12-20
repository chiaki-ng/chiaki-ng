// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_LOGREDACTOR_H
#define CHIAKI_LOGREDACTOR_H

#include <QByteArray>
#include <QList>
#include <QString>

// Takes what is private out of log lines. The lines keep their shape: addresses and ids become salted tags
// such as [ip#1a2b3c4d], the same one for the same value during a run, and secrets become [redacted].
class LogRedactor
{
	public:
		explicit LogRedactor(const QByteArray &salt) : salt(salt) {}
		// One for the whole run, so that tags match between the logs, the viewer and a report
		static const LogRedactor &Shared();

		QString Redact(const QString &line) const;
		QString Tag(const QString &kind, const QString &value) const;
		// Something private with no shape to tell it by, such as a console's name
		void AddKnown(const QString &kind, const QString &value);
		// The same for a person's or a profile's name, which is only hidden as a word of its own
		void AddKnownName(const QString &kind, const QString &value);
		// The folder named after the person, however its path is written
		void AddHome(const QString &path);
		// What another one knows too, such as before the profile was switched
		void AddKnownFrom(const LogRedactor &other);

		static bool PatternsValid();

	private:
		QByteArray salt;
		struct Known
		{
			QString kind, value;
			bool whole_word;
			QString replacement;
			bool operator==(const Known &) const = default;
		};
		QList<Known> known;

		void Add(const Known &entry);
};

#endif // CHIAKI_LOGREDACTOR_H
