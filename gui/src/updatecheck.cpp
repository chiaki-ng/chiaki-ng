// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "updatecheck.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>

namespace
{
	// v2.0.0, 2.0.0-beta, v2.0.0-rc1, 2.0.0-beta.1 or 2.0.0-rc-2; weekly builds are tagged weekly-canary-release-<commit>
	// and don't match
	const QRegularExpression &VersionPattern()
	{
		static const QRegularExpression pattern(QStringLiteral(R"(^v?(\d+)\.(\d+)\.(\d+)(?:-([A-Za-z]+)[.-]?(\d*))?$)"));
		return pattern;
	}
}

UpdateCheck::UpdateCheck(QObject *parent)
	: QObject(parent)
{
}

bool UpdateCheck::updatedBySystem() const
{
	return !qEnvironmentVariableIsEmpty("FLATPAK_ID");
}

int UpdateCheck::CompareVersions(const QString &a, const QString &b)
{
	const auto x = VersionPattern().match(a.trimmed());
	const auto y = VersionPattern().match(b.trimmed());
	if(!x.hasMatch() || !y.hasMatch())
		return x.hasMatch() - y.hasMatch();
	for(int part = 1; part <= 3; part++)
		if(const int diff = x.captured(part).toInt() - y.captured(part).toInt())
			return diff;
	const QString x_tag = x.captured(4).toLower(), y_tag = y.captured(4).toLower();
	// The release itself comes after any of its tags
	if(x_tag.isEmpty() || y_tag.isEmpty())
		return x_tag.isEmpty() - y_tag.isEmpty();
	// alpha, beta, rc: in that order already
	if(const int diff = x_tag.compare(y_tag))
		return diff;
	return x.captured(5).toInt() - y.captured(5).toInt();
}

std::optional<UpdateCheck::Release> UpdateCheck::Newest(const QJsonArray &releases, bool betas)
{
	std::optional<Release> newest;
	for(const QJsonValue &value : releases)
	{
		const QJsonObject release = value.toObject();
		const QString tag = release.value(QStringLiteral("tag_name")).toString();
		if(release.value(QStringLiteral("draft")).toBool() || !VersionPattern().match(tag).hasMatch())
			continue;
		if(release.value(QStringLiteral("prerelease")).toBool() && !betas)
			continue;
		if(!newest || CompareVersions(tag, newest->version) > 0)
			newest = Release{tag.startsWith('v') ? tag.mid(1) : tag, release.value(QStringLiteral("html_url")).toString()};
	}
	return newest;
}

void UpdateCheck::Answer(const QByteArray &json, const QString &running, bool betas)
{
	const QJsonDocument document = QJsonDocument::fromJson(json);
	if(!document.isArray())
	{
		Set(QStringLiteral("failed"));
		return;
	}
	// A version of its own making can't be compared, so it is never told of an update
	if(!VersionPattern().match(running.trimmed()).hasMatch())
	{
		Set(QStringLiteral("latest"), running);
		return;
	}
	const auto newest = Newest(document.array(), betas);
	// Nothing newer than what runs, such as a beta before any release without betas
	if(!newest)
	{
		Set(QStringLiteral("latest"), running);
		return;
	}
	if(CompareVersions(newest->version, running) > 0)
		Set(QStringLiteral("available"), newest->version, newest->url);
	else
		Set(QStringLiteral("latest"), running);
}

void UpdateCheck::check(bool betas)
{
	if(reply)
		return;
	if(!network)
		network = new QNetworkAccessManager(this);
	QNetworkRequest request(QUrl(QStringLiteral("https://api.github.com/repos/chiaki-ng/chiaki-ng/releases?per_page=30")));
	request.setRawHeader("Accept", "application/vnd.github+json");
	// GitHub refuses requests without one
	request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("chiaki-ng"));
	request.setTransferTimeout(15000);
	Set(QStringLiteral("checking"));
	reply = network->get(request);
	connect(reply, &QNetworkReply::finished, this, [this, betas, answered = reply] {
		answered->deleteLater();
		if(answered->error() != QNetworkReply::NoError)
			Set(QStringLiteral("failed"));
		else
			Answer(answered->readAll(), QStringLiteral(CHIAKI_VERSION), betas);
	});
}

void UpdateCheck::reset()
{
	if(reply)
	{
		// Its answer was for the choice before
		reply->disconnect(this);
		reply->abort();
		reply->deleteLater();
		reply = nullptr;
	}
	if(state_ != QStringLiteral("idle"))
		Set(QStringLiteral("idle"));
}

void UpdateCheck::Set(const QString &state, const QString &version, const QString &url)
{
	state_ = state;
	latest_version = version;
	release_url = url;
	emit changed();
}
