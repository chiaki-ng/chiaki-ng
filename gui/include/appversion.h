// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_APPVERSION_H
#define CHIAKI_APPVERSION_H

#include <QString>

// The app's name, version and commit as the logs show them, like chiaki-ng for Apple:
// "chiaki-ng standalone v2.0.0-beta (1a5a5c55)". The commit is left out when the build names none.
QString AppVersionLabel();

// The label, then the system and processor it runs on
QString AppStartedLine();

#endif
