// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "consolewait.h"

ConsoleWait::ConsoleWait(QObject *parent, int retry_ms, int limit_ms)
	: QObject(parent)
{
	retry.setInterval(retry_ms);
	limit.setInterval(limit_ms);
	limit.setSingleShot(true);
	connect(&retry, &QTimer::timeout, this, &ConsoleWait::tryInternet);
	connect(&limit, &QTimer::timeout, this, &ConsoleWait::GiveUp);
}

void ConsoleWait::Start(const Request &request)
{
	this->request = request;
	if(request.route != QStringLiteral("local"))
		retry.start();
	else
		retry.stop();
	limit.start();
}

void ConsoleWait::StartSet(const HostMAC &mac)
{
	if(mac.GetValue() && !request)
		Start({mac, QString(), {}});
}

void ConsoleWait::Stop()
{
	retry.stop();
	limit.stop();
	request.reset();
}

void ConsoleWait::GiveUp()
{
	if(!request)
		return;
	Stop();
	emit gaveUp();
}

void WakingConsoles::Add(const HostMAC &mac)
{
	if(mac == HostMAC())
		return;
	const QString id = mac.ToString();
	ids.append(id);
	emit changed();
	// Told twice, it is expected until the second time is over
	QTimer::singleShot(expected_ms, this, [this, id] {
		ids.removeOne(id);
		emit changed();
	});
}
