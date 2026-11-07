// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_CLICOMMANDS_H
#define CHIAKI_CLICOMMANDS_H

#include <QStringList>

class Settings;

// The commands the Steam launcher scripts run. Their arguments and output are what those scripts
// look for, so changing either breaks launchers people have already generated.
const QStringList &CliCommandNames();
int RunCliCommand(Settings *settings, const QStringList &args);

#endif // CHIAKI_CLICOMMANDS_H
