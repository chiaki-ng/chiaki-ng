// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PRIVATEDETAILS_H
#define CHIAKI_PRIVATEDETAILS_H

#include "logredactor.h"

class Settings;

// The shared redactor, with what these settings hold that nobody else should read in a log
LogRedactor RedactorFor(const Settings &settings);

#endif // CHIAKI_PRIVATEDETAILS_H
