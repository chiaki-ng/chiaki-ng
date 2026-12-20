// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "language.h"

#include <QCoreApplication>
#include <QDir>
#include <QLibraryInfo>
#include <QLocale>
#include <QStandardPaths>
#include <QTranslator>

#include <algorithm>

static const QString prefix = QStringLiteral("chiaki-ng_");

QStringList Language::Folders()
{
	return {QStringLiteral(":/i18n"), QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/translations"};
}

QStringList Language::Available(const QStringList &in)
{
	QStringList languages;
	for(const QString &folder : in)
		for(const QString &file : QDir(folder).entryList({prefix + "*.qm"}, QDir::Files))
			languages.append(file.sliced(prefix.size()).chopped(3));
	languages.removeDuplicates();
	languages.sort();
	return languages;
}

QString Language::Name(const QString &language)
{
	const QLocale locale(language);
	QString name = locale.nativeLanguageName();
	if(name.isEmpty())
		return language;
	name[0] = name[0].toUpper();
	return language.contains('_') ? QStringLiteral("%1 (%2)").arg(name, locale.nativeTerritoryName()) : name;
}

QString Language::Load(const QString &language, const QStringList &in)
{
	const QStringList available = Available(in);
	// In the order the person wants them, English ending the search since it needs no file
	const QStringList wanted = language.isEmpty() ? QLocale::system().uiLanguages() : QStringList{language};
	for(const QString &name : wanted)
	{
		QString found = QString(name).replace('-', '_');
		// de_AT is served by de, and zh_Hans_CN by zh_CN
		QStringList tries = {found, QLocale(name).name(), found.section('_', 0, 0)};
		const auto it = std::ranges::find_if(tries, [&](const QString &choice) { return available.contains(choice); });
		if(it == tries.end())
		{
			if(found.section('_', 0, 0) == "en")
				return {};
			continue;
		}
		// The translator's own file comes after the built-in one, so it wins
		for(const QString &folder : in)
		{
			auto *translator = new QTranslator(QCoreApplication::instance());
			if(translator->load(prefix + *it, folder))
				QCoreApplication::installTranslator(translator);
			else
				delete translator;
		}
		// Qt's own buttons, such as Cancel
		auto *qt = new QTranslator(QCoreApplication::instance());
		if(qt->load(QLocale(*it), "qtbase", "_", QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
			QCoreApplication::installTranslator(qt);
		else
			delete qt;
		QLocale::setDefault(QLocale(*it));
		return *it;
	}
	return {};
}
