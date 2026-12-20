// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_LANGUAGE_H
#define CHIAKI_LANGUAGE_H

#include <QString>
#include <QStringList>

// The translations: chiaki-ng_<language>.qm, built in from gui/translations or put into the app's data folder
namespace Language
{
	// The built-in folder and the one a translator can try a file in
	QStringList Folders();
	// Such as "de" or "pt_BR", sorted. English is the app's own and isn't among them.
	QStringList Available(const QStringList &in = Folders());
	// What a language calls itself
	QString Name(const QString &language);
	// For the whole run, before any text is shown. An empty language is the system's.
	// Returns the translation in use, or nothing for English.
	QString Load(const QString &language, const QStringList &in = Folders());
}

#endif // CHIAKI_LANGUAGE_H
