// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_SETTINGSWRITE_H
#define CHIAKI_SETTINGSWRITE_H

#include <QSettings>

// Writes of accounts and pairings, one value at a time as the Windows registry keeps them. A test can stop after
// any of them, as a crash would.
namespace SettingsWrite
{
	inline void (*written)() = nullptr;

	inline void Set(QSettings &settings, const QString &key, const QVariant &value)
	{
		settings.setValue(key, value);
		if(written)
			written();
	}

	inline void Remove(QSettings &settings, const QString &key)
	{
		// The registry takes a group away value by value
		if(written)
			for(const QString &each : settings.allKeys())
				if(each.startsWith(key + '/'))
				{
					settings.remove(each);
					written();
				}
		settings.remove(key);
		if(written)
			written();
	}
}

#endif // CHIAKI_SETTINGSWRITE_H
