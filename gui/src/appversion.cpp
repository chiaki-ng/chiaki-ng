// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "appversion.h"
#include "buildinfo.h"

#include <QSysInfo>

QString AppVersionLabel()
{
	QString label = QStringLiteral("chiaki-ng standalone v" CHIAKI_VERSION);
	if(const QString commit = QStringLiteral(CHIAKI_GIT_COMMIT); !commit.isEmpty())
		label += QStringLiteral(" (%1)").arg(commit);
	return label;
}

QString AppStartedLine()
{
	return QStringLiteral("App started: %1 on %2, %3").arg(AppVersionLabel(), QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture());
}
