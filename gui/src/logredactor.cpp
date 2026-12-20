// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "logredactor.h"

#include <QCryptographicHash>
#include <QDir>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

#include <algorithm>

static const QString secret = QStringLiteral("[redacted]");

// Never destroyed: threads can still log while the process ends
struct Patterns
{
	QRegularExpression home{R"re((/Users/|/home/|[A-Za-z]:\\+Users\\+)[^/\\\s"'\[\]\)]+)re"};
	QRegularExpression authorization{R"re(\b(Bearer|Basic)\s+[A-Za-z0-9._~+/=-]+)re"};
	// The value can have quotes of its own, and the line can end before it does
	QRegularExpression json_pair{R"re("([^"\\]{1,64})"\s*:\s*"((?:[^"\\]|\\.)*)(?:"|\\?$))re"};
	// JSON inside of a JSON text
	QRegularExpression escaped_pair{R"re((\\+")([^"\\]{1,64})\\+"\s*:\s*(?:\\+"([^"\\]*(?:\\(?!\\*")[^"\\]*)*)(?:\\+"|\\*$)|(\d+)))re"};
	QRegularExpression json_number{R"re("([^"\\]{1,64})"\s*:\s*(\d+))re"};
	QRegularExpression assignment{R"re((?<![A-Za-z0-9_])([A-Za-z_][A-Za-z0-9_.-]{0,63})=(?!\[redacted\])([^\s&;,"'\]\)]+))re"};
	QRegularExpression encoded_assignment{R"re(([A-Za-z_][A-Za-z0-9_.-]{0,63})%3[Dd](?!\[redacted\])((?:(?!%26)[^\s&;,"'\]\)])+))re"};
	QRegularExpression spaced_assignment{R"re((?<![A-Za-z0-9_])([A-Za-z_][A-Za-z0-9_.-]{0,63}\s+=\s+)([^\s&;,"'\[\]\)]+))re"};
	QRegularExpression jwt{R"re(\b[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]{8,}\b)re"};
	QRegularExpression mac{R"re((?<![0-9A-Za-z:])(?:[0-9A-Fa-f]{2}[-:]){5}[0-9A-Fa-f]{2}(?![0-9A-Za-z:]))re"};
	QRegularExpression uuid{R"re(\b[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}\b)re"};
	QRegularExpression ipv6_with_ipv4{R"re((?<![0-9A-Za-z:.])(?:[0-9A-Fa-f]{0,4}:){2,6}((?:\d{1,3}\.){3}\d{1,3})(?![0-9A-Za-z:]|\.[0-9A-Za-z]))re"};
	QRegularExpression ipv4{R"re((?<![0-9.])(?:\d{1,3}\.){3}\d{1,3}(?![0-9]|\.[0-9]))re"};
	QRegularExpression ipv6{R"re((?<![0-9A-Za-z:.])(?:[0-9A-Fa-f]{0,4}:){2,7}[0-9A-Fa-f]{0,4}(?![0-9A-Za-z:]|\.[0-9A-Za-z]))re"};
	QRegularExpression console_name{R"re("([^"]{1,64})" MAC\b)re"};
	QRegularExpression decimal_id{R"re((?<![0-9A-Za-z.#])\d{16,20}(?![0-9A-Za-z.]))re"};
	QRegularExpression hex_run{R"re((?<![0-9A-Za-z#])(?:0x)?[0-9A-Fa-f]{12,}(?![0-9A-Za-z]))re"};
	QRegularExpression blob{R"re((?<![A-Za-z0-9+/=_#-])[A-Za-z0-9+/_-]{40,}={0,2}(?![A-Za-z0-9+/=_-]))re"};
	// This app's own lines, which the Swift app has no like of
	QRegularExpression labeled{R"re(((?:(?:console|host|server|session|account|psn|online|public|remote)\s+(?:id|ip|address)|duid|npsso|morning|passcode|(?:login\s+)?pin|(?:rp[- ]?)?regist(?:ration)?[- ]?key|rp[- ]?key|(?:access|refresh|auth)\s+token|token|auth(?:orization)?\s+code)\s*[:=]\s*)([^\s,;\[]+))re",
		QRegularExpression::CaseInsensitiveOption};
	QRegularExpression pin{R"re(\b(pin\s+)\d{4,8}\b)re", QRegularExpression::CaseInsensitiveOption};
	QRegularExpression plain_mac{R"re(\b(mac[\s:=]+)([0-9A-Fa-f]{12})\b)re", QRegularExpression::CaseInsensitiveOption};
	QRegularExpression labeled_name{R"re(((?:(?:console|host|server|profile|user)[ _]name|nick_?name|current profile)\s*:\s*)("[^"]+"|[^\s\[",;][^",;\[]*))re",
		QRegularExpression::CaseInsensitiveOption};
	// Headphones are often named after who wears them. The name can have the same quotes in it
	QRegularExpression audio_device{R"re(((?:Device|Microphone) ')(.+)('(?= opened| was|: |$)))re"};
	QRegularExpression unquoted_audio_device{R"re((SDL Audio Device )([^'].*?)( for haptics))re"};
	QRegularExpression session_id{R"re((session\s+id\s+)([A-Za-z0-9+/=_-]{8,}))re", QRegularExpression::CaseInsensitiveOption};
	// Dumped packets, with the text beside them
	QRegularExpression dump{R"re((?<![0-9A-Za-z:])(?:[0-9A-Fa-f]{2}[ \t]+){7,}[0-9A-Fa-f]{2}\b.*)re"};

	QList<QRegularExpression> All() const
	{
		return {home, authorization, json_pair, escaped_pair, json_number, assignment, encoded_assignment, spaced_assignment, pin, plain_mac,
			labeled_name, audio_device, unquoted_audio_device, jwt, mac, uuid, ipv6_with_ipv4, ipv4, ipv6,
			console_name, decimal_id, hex_run, blob, labeled, session_id, dump};
	}
};

static const Patterns &patterns()
{
	static const auto *all = new Patterns;
	return *all;
}

bool LogRedactor::PatternsValid()
{
	const auto all = patterns().All();
	return std::ranges::all_of(all, [](const QRegularExpression &pattern) { return pattern.isValid(); });
}

const LogRedactor &LogRedactor::Shared()
{
	static const auto *shared = [] {
		QByteArray salt(16, 0);
		for(char &byte : salt)
			byte = static_cast<char>(QRandomGenerator::system()->bounded(256));
		auto *redactor = new LogRedactor(salt);
		redactor->AddHome(QDir::homePath());
		return redactor;
	}();
	return *shared;
}

QString LogRedactor::Tag(const QString &kind, const QString &value) const
{
	const QByteArray hash = QCryptographicHash::hash(salt + value.toUtf8(), QCryptographicHash::Sha256);
	return QStringLiteral("[%1#%2]").arg(kind, QString::fromLatin1(hash.left(4).toHex()));
}

void LogRedactor::AddKnown(const QString &kind, const QString &value)
{
	// Anything shorter would take pieces out of ordinary words
	if(value.trimmed().size() >= 4)
		Add({kind, value.trimmed(), false, Tag(kind, value.trimmed())});
}

void LogRedactor::AddKnownName(const QString &kind, const QString &value)
{
	static const QSet<QString> ordinary = {"ps4", "ps5", "default", "chiaki", "chiaki-ng"};
	const QString name = value.trimmed();
	if(name.size() >= 3 && !ordinary.contains(name.toLower()))
		Add({kind, name, true, Tag(kind, name)});
}

void LogRedactor::AddHome(const QString &path)
{
	const QString clean = QDir::fromNativeSeparators(path);
	const qsizetype slash = clean.lastIndexOf('/');
	// Nothing to hide in "/root", and too short to look for
	if(slash < 1 || clean.size() - slash < 2)
		return;
	const QString folder = clean.left(slash + 1);
	for(const char *separator : {"/", "\\", "\\\\"})
	{
		const auto written = [separator](QString text) { return text.replace('/', QLatin1String(separator)); };
		Add({"user", written(clean), true, written(folder) + "[user]"});
	}
}

void LogRedactor::AddKnownFrom(const LogRedactor &other)
{
	for(const Known &entry : other.known)
		Add(entry);
}

void LogRedactor::Add(const Known &entry)
{
	// As a web address has it
	const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(entry.value, "/:\\"));
	for(const QString &value : {entry.value, encoded})
	{
		const Known next{entry.kind, value, entry.whole_word, entry.replacement};
		if(!known.contains(next))
			known.append(next);
	}
	// A longer one first: a shorter one could take a piece out of it
	std::ranges::stable_sort(known, [](const Known &a, const Known &b) { return a.value.size() > b.value.size(); });
}

// What replace gives for each match; a null string leaves it as it is
template<typename Replace>
static void ReplaceAll(QString &text, const QRegularExpression &pattern, Replace replace)
{
	QString result;
	qsizetype cursor = 0;
	auto matches = pattern.globalMatch(text);
	while(matches.hasNext())
	{
		const QRegularExpressionMatch match = matches.next();
		const QString replaced = replace(match);
		if(replaced.isNull())
			continue;
		result += QStringView(text).mid(cursor, match.capturedStart() - cursor);
		result += replaced;
		cursor = match.capturedEnd();
	}
	if(cursor > 0)
		text = result + QStringView(text).mid(cursor);
}

static bool IsSecretKey(const QString &key)
{
	static const QStringList fragments = {"token", "npsso", "cookie", "secret", "password", "passwd", "passcode", "authorization", "authcode",
		"signature", "credential", "apikey", "privatekey", "bearer", "duid", "rpkey", "morning",
		"accountid", "onlineid", "npid", "nickname", "devicename", "consolename", "displayname", "firstname", "lastname", "realname"};
	// Secret as well, but not with one of the ends that tell what it is like
	static const QStringList loose = {"session", "refresh", "regist"};
	static const QStringList harmless = {"state", "status", "type", "kind", "mode", "count", "rate", "interval", "time", "timeout", "duration", "seconds",
		"ms", "hz", "version", "started", "ended", "ered", "eredhosts", "eredconsoles"};
	static const QStringList whole = {"code", "auth", "sig", "key", "pin", "otp", "account"};
	QString plain;
	for(const QChar c : key)
		if(c.isLetterOrNumber())
			plain += c.toLower();
	const auto contains = [&plain](const QString &fragment) { return plain.contains(fragment); };
	if(whole.contains(plain) || std::ranges::any_of(fragments, contains))
		return true;
	return std::ranges::any_of(loose, contains) && std::ranges::none_of(harmless, [&plain](const QString &end) { return plain.endsWith(end); });
}

// Keeps the words that say what kind of device it is; any other could be somebody's name
static QString DeviceKind(const LogRedactor &redactor, const QString &name)
{
	static const QSet<QString> ordinary = {"dualsense", "dualshock", "wireless", "controller", "edge", "default", "speaker", "speakers", "headphone",
		"headphones", "headset", "earphones", "earbuds", "microphone", "mic", "built", "in", "macbook", "air", "pro", "max", "imac", "mac", "mini",
		"studio", "display", "hdmi", "displayport", "usb", "audio", "output", "input", "digital", "analog", "stereo", "surround", "realtek",
		"nvidia", "amd", "intel", "high", "definition", "device", "line", "out", "airpods", "bluetooth", "hands", "free", "external", "internal",
		"monitor", "array", "system", "sound", "game", "chat", "steam", "streaming", "deck", "sony", "apple", "microsoft", "gen", "nd", "r", "tm"};
	static const QRegularExpression word(R"re([\p{L}\p{M}]+(?:['’][\p{L}\p{M}]+)*['’]?)re");
	if(name.contains("[name#"))
		return name;
	QString result;
	qsizetype cursor = 0, first = -1, last = 0;
	const auto hide = [&] {
		if(first < 0)
			return;
		result += QStringView(name).mid(cursor, first - cursor);
		result += redactor.Tag("name", name.mid(first, last - first));
		cursor = last;
		first = -1;
	};
	auto words = word.globalMatch(name);
	while(words.hasNext())
	{
		const auto match = words.next();
		if(ordinary.contains(match.captured().toLower()))
			hide();
		else
		{
			if(first < 0)
				first = match.capturedStart();
			last = match.capturedEnd();
		}
	}
	hide();
	return result + QStringView(name).mid(cursor);
}

QString LogRedactor::Redact(const QString &line) const
{
	const Patterns &p = patterns();
	const auto address4 = [this](const QString &address) -> QString {
		quint32 value = 0;
		for(const QString &part : address.split('.'))
		{
			const uint octet = part.toUInt();
			if(octet > 255)
				return {};
			value = value << 8 | octet;
		}
		if(value == 0 || value == 0xffffffff || value >> 24 == 127)
			return {};
		const bool home = value >> 24 == 10 || value >> 20 == 0xac1 || value >> 16 == 0xc0a8 || value >> 16 == 0xa9fe;
		return Tag(home ? "lan-ip" : "ip", address);
	};
	const auto tagged = [this](const char *kind) {
		return [this, kind](const QRegularExpressionMatch &match) { return Tag(kind, match.captured().toLower()); };
	};

	QString text = line;
	for(const Known &entry : known)
	{
		qsizetype at = 0;
		while((at = text.indexOf(entry.value, at, Qt::CaseInsensitive)) >= 0)
		{
			const qsizetype end = at + entry.value.size();
			if(entry.whole_word && ((at > 0 && text[at - 1].isLetterOrNumber()) || (end < text.size() && text[end].isLetterOrNumber())))
			{
				at++;
				continue;
			}
			text.replace(at, entry.value.size(), entry.replacement);
			at += entry.replacement.size();
		}
	}
	text.replace(p.home, QStringLiteral("\\1[user]"));
	ReplaceAll(text, p.dump, [](const auto &) { return QStringLiteral("[bytes]"); });
	text.replace(p.authorization, QStringLiteral("\\1 ") + secret);
	ReplaceAll(text, p.json_pair, [](const auto &m) {
		return IsSecretKey(m.captured(1)) ? QStringLiteral("\"%1\": \"%2\"").arg(m.captured(1), secret) : QString();
	});
	ReplaceAll(text, p.escaped_pair, [](const auto &m) {
		return IsSecretKey(m.captured(2)) ? QStringLiteral("%1%2%1: %1%3%1").arg(m.captured(1), m.captured(2), secret) : QString();
	});
	ReplaceAll(text, p.json_number, [](const auto &m) {
		return IsSecretKey(m.captured(1)) ? QStringLiteral("\"%1\": \"%2\"").arg(m.captured(1), secret) : QString();
	});
	ReplaceAll(text, p.assignment, [](const auto &m) {
		return IsSecretKey(m.captured(1)) ? m.captured(1) + '=' + secret : QString();
	});
	ReplaceAll(text, p.encoded_assignment, [](const auto &m) {
		return IsSecretKey(m.captured(1)) ? m.captured(1) + "%3D" + secret : QString();
	});
	ReplaceAll(text, p.spaced_assignment, [](const auto &m) {
		return IsSecretKey(m.captured(1)) ? m.captured(1) + secret : QString();
	});
	text.replace(p.pin, QStringLiteral("\\1") + secret);
	ReplaceAll(text, p.plain_mac, [this](const auto &m) { return m.captured(1) + Tag("hex", m.captured(2).toLower()); });
	ReplaceAll(text, p.labeled_name, [this](const auto &m) {
		QString name = m.captured(2).trimmed();
		const bool quoted = name.startsWith('"');
		if(quoted)
			name = name.mid(1, name.size() - 2);
		if(name.startsWith('['))
			return QString();
		const QString tag = Tag("name", name);
		return m.captured(1) + (quoted ? '"' + tag + '"' : tag);
	});
	for(const auto *pattern : {&p.audio_device, &p.unquoted_audio_device})
		ReplaceAll(text, *pattern, [this](const auto &m) { return m.captured(1) + DeviceKind(*this, m.captured(2)) + m.captured(3); });
	text.replace(p.jwt, QStringLiteral("[token]"));
	ReplaceAll(text, p.mac, tagged("mac"));
	ReplaceAll(text, p.uuid, tagged("uuid"));
	ReplaceAll(text, p.ipv6_with_ipv4, [&](const auto &m) {
		// The same computer gets the same tag either way it is written
		if(m.captured().toLower() == "::ffff:" + m.captured(1))
			return address4(m.captured(1));
		return Tag("ip6", m.captured().toLower());
	});
	ReplaceAll(text, p.ipv4, [&](const auto &m) { return address4(m.captured()); });
	ReplaceAll(text, p.ipv6, [this](const auto &m) -> QString {
		const QString address = m.captured();
		// A time with its milliseconds isn't one
		if((!address.contains("::") && address.count(':') != 7) || address == "::" || address == "::1")
			return {};
		return Tag("ip6", address.toLower());
	});
	ReplaceAll(text, p.console_name, [this](const auto &m) {
		return m.captured(1).startsWith("[console#") ? QString() : QStringLiteral("\"%1\" MAC").arg(Tag("console", m.captured(1)));
	});
	ReplaceAll(text, p.labeled, [](const auto &m) { return m.captured(1) + secret; });
	ReplaceAll(text, p.session_id, [](const auto &m) {
		// "session id mismatch"
		const QString id = m.captured(2);
		const bool word = id.size() <= 12 && std::ranges::all_of(id, [](QChar c) { return c.isLower(); });
		return word ? QString() : m.captured(1) + secret;
	});
	ReplaceAll(text, p.decimal_id, tagged("id"));
	ReplaceAll(text, p.hex_run, [this](const auto &m) {
		const QString run = m.captured().toLower();
		return std::ranges::any_of(run, [](QChar c) { return c.isLetter(); }) ? Tag("hex", run) : QString();
	});
	ReplaceAll(text, p.blob, [this](const auto &m) {
		const QString blob = m.captured();
		const bool digit = std::ranges::any_of(blob, [](QChar c) { return c.isDigit(); });
		const bool upper = std::ranges::any_of(blob, [](QChar c) { return c.isUpper(); });
		const bool lower = std::ranges::any_of(blob, [](QChar c) { return c.isLower(); });
		// Paths and names have more of these than encoded data does
		const bool encoded = blob.count('/') <= blob.size() / 20 && blob.count('-') <= blob.size() / 20;
		return digit && upper && lower && encoded ? Tag("blob", blob) : QString();
	});
	return text;
}
