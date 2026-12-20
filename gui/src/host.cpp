// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <host.h>
#include "settingswrite.h"

#include <QSettings>

RegisteredHost::RegisteredHost()
{
	memset(rp_regist_key, 0, sizeof(rp_regist_key));
	memset(rp_key, 0, sizeof(rp_key));
}

RegisteredHost::RegisteredHost(const RegisteredHost &o)
	: target(o.target),
	ap_ssid(o.ap_ssid),
	ap_bssid(o.ap_bssid),
	ap_key(o.ap_key),
	ap_name(o.ap_name),
	server_mac(o.server_mac),
	server_nickname(o.server_nickname),
	rp_key_type(o.rp_key_type),
	console_pin(o.console_pin),
	account_id(o.account_id),
	device_uid(o.device_uid),
	last_address(o.last_address)
{
	memcpy(rp_regist_key, o.rp_regist_key, sizeof(rp_regist_key));
	memcpy(rp_key, o.rp_key, sizeof(rp_key));
}

RegisteredHost::RegisteredHost(ChiakiTarget target, const HostMAC &server_mac, const QString &server_nickname,
		const QByteArray &rp_regist_key, const QByteArray &rp_key, uint32_t rp_key_type,
		quint64 account_id, const QString &device_uid, const QString &last_address)
	: target(target),
	server_mac(server_mac),
	server_nickname(server_nickname),
	rp_key_type(rp_key_type),
	account_id(account_id),
	device_uid(device_uid),
	last_address(last_address)
{
	memset(this->rp_regist_key, 0, sizeof(this->rp_regist_key));
	memset(this->rp_key, 0, sizeof(this->rp_key));
	memcpy(this->rp_regist_key, rp_regist_key.constData(), qMin(sizeof(this->rp_regist_key), static_cast<size_t>(rp_regist_key.size())));
	memcpy(this->rp_key, rp_key.constData(), qMin(sizeof(this->rp_key), static_cast<size_t>(rp_key.size())));
}

void RegisteredHost::KeepAppFields(const RegisteredHost &previous)
{
	ap_ssid = previous.ap_ssid;
	ap_bssid = previous.ap_bssid;
	ap_key = previous.ap_key;
	ap_name = previous.ap_name;
	console_pin = previous.console_pin;
}

void RegisteredHost::SetConsolePin(RegisteredHost &host, QString console_pin)
{
	host.console_pin = console_pin.toUtf8().constData();
}

void RegisteredHost::SaveToSettings(QSettings *settings) const
{
	SettingsWrite::Set(*settings, "target", (int)target);
	SettingsWrite::Set(*settings, "ap_ssid", ap_ssid);
	SettingsWrite::Set(*settings, "ap_bssid", ap_bssid);
	SettingsWrite::Set(*settings, "ap_key", ap_key);
	SettingsWrite::Set(*settings, "ap_name", ap_name);
	SettingsWrite::Set(*settings, "rp_regist_key", QByteArray(rp_regist_key, sizeof(rp_regist_key)));
	SettingsWrite::Set(*settings, "rp_key_type", rp_key_type);
	SettingsWrite::Set(*settings, "rp_key", QByteArray((const char *)rp_key, sizeof(rp_key)));
	SettingsWrite::Set(*settings, "console_pin", console_pin);
	SettingsWrite::Set(*settings, "account_id", account_id);
	// Released versions move consoles to other rows and leave these two where they were. Until both are this
	// console's, they are nobody's
	const QByteArray mine((const char *)server_mac.GetMAC(), 6);
	if(settings->value("device_of").toByteArray() != mine)
		SettingsWrite::Set(*settings, "device_of", QByteArray("-"));
	SettingsWrite::Set(*settings, "device_uid", device_uid);
	SettingsWrite::Set(*settings, "last_address", last_address);
	SettingsWrite::Set(*settings, "device_of", mine);
	// Last, as until then the row can be another console's, see MoveRows
	SettingsWrite::Set(*settings, "server_nickname", server_nickname);
	SettingsWrite::Set(*settings, "server_mac", QByteArray((const char *)server_mac.GetMAC(), 6));
}

RegisteredHost RegisteredHost::LoadFromSettings(QSettings *settings)
{
	RegisteredHost r;
	r.target = (ChiakiTarget)settings->value("target").toInt();
	r.ap_ssid = settings->value("ap_ssid").toString();
	r.ap_bssid = settings->value("ap_bssid").toString();
	r.ap_key = settings->value("ap_key").toString();
	r.ap_name = settings->value("ap_name").toString();
	r.server_nickname = settings->value("server_nickname").toString();
	auto server_mac = settings->value("server_mac").toByteArray();
	if(server_mac.size() == 6)
		r.server_mac = HostMAC((const uint8_t *)server_mac.constData());
	auto rp_regist_key = settings->value("rp_regist_key").toByteArray();
	if(rp_regist_key.size() == sizeof(r.rp_regist_key))
		memcpy(r.rp_regist_key, rp_regist_key.constData(), sizeof(r.rp_regist_key));
	r.rp_key_type = settings->value("rp_key_type").toUInt();
	auto rp_key = settings->value("rp_key").toByteArray();
	if(rp_key.size() == sizeof(r.rp_key))
		memcpy(r.rp_key, rp_key.constData(), sizeof(r.rp_key));
	r.console_pin = settings->value("console_pin").toString();
	r.account_id = settings->value("account_id").toULongLong();
	if(const auto device_of = settings->value("device_of").toByteArray(); device_of.isEmpty() || device_of == server_mac)
	{
		r.device_uid = settings->value("device_uid").toString();
		r.last_address = settings->value("last_address").toString();
	}
	return r;
}

void HiddenHost::SaveToSettings(QSettings *settings) const
{
	settings->setValue("server_nickname", server_nickname);
	settings->setValue("server_mac", QByteArray((const char *)server_mac.GetMAC(), 6));
}

HiddenHost HiddenHost::LoadFromSettings(QSettings *settings)
{
	HiddenHost r;
	r.server_nickname = settings->value("server_nickname").toString();
	auto server_mac = settings->value("server_mac").toByteArray();
	if(server_mac.size() == 6)
		r.server_mac = HostMAC((const uint8_t *)server_mac.constData());
	return r;
}

ManualHost::ManualHost()
{
	id = -1;
	registered = false;
}

ManualHost::ManualHost(int id, const QString &host, bool registered, const HostMAC &registered_mac)
	: id(id),
	host(host),
	registered(registered),
	registered_mac(registered_mac)
{
}

ManualHost::ManualHost(int id, const ManualHost &o)
	: id(id),
	host(o.host),
	registered(o.registered),
	registered_mac(o.registered_mac)
{
}

void ManualHost::SetHost(const QString &hostadd)
{
	host = hostadd;
}


void ManualHost::SaveToSettings(QSettings *settings) const
{
	settings->setValue("id", id);
	settings->setValue("host", host);
	settings->setValue("registered", registered);
	settings->setValue("registered_mac", QByteArray((const char *)registered_mac.GetMAC(), 6));
}

ManualHost ManualHost::LoadFromSettings(QSettings *settings)
{
	ManualHost r;
	r.id = settings->value("id", -1).toInt();
	r.host = settings->value("host").toString();
	r.registered = settings->value("registered").toBool();
	auto registered_mac = settings->value("registered_mac").toByteArray();
	if(registered_mac.size() == 6)
		r.registered_mac = HostMAC((const uint8_t *)registered_mac.constData());
	return r;
}

PsnHost::PsnHost()
{
	duid = QString();
	name = QString();
	ps5 = false;
}

PsnHost::PsnHost(const QString &duid, const QString &name, bool ps5, bool remote_play)
	: duid(duid),
	name(name),
	ps5(ps5),
	remote_play(remote_play)
{
}

ChiakiTarget PsnHost::GetTarget() const
{
	if(ps5)
	{
		ChiakiTarget target = CHIAKI_TARGET_PS5_1;
		return target;
	}
	else
	{
		ChiakiTarget target = CHIAKI_TARGET_PS4_10;
		return target;
	}
}
