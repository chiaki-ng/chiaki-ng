// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <clicommands.h>
#include <consoleaddresses.h>
#include <corelibrary.h>
#include <discoverymanager.h>
#include <settings.h>

#include <QHostAddress>
#include <QHostInfo>
#include <QThread>

#include <cstdio>
#include <optional>

using namespace libchiaking;
using consoles::Console;
using consoles::Presence;

#define DISCOVER_DEFAULT_TIMEOUT_SEC 2.0

namespace
{
	std::optional<QString> OptionValue(const QStringList &args, const QStringList &names)
	{
		for(qsizetype i = 1; i + 1 < args.size(); i++)
		{
			if(names.contains(args[i]))
				return args[i + 1];
		}
		return std::nullopt;
	}

	void PrintConsole(const Console &console, Presence presence)
	{
		printf("--\nDiscovered Host:\n");
		printf("State:                             %s\n", presence == Presence::ready ? "ready" : "standby");
		printf("Host Name:                         %s\n", console.name().c_str());
		printf("Host Type:                         %s\n", console.generation() == consoles::Generation::ps5 ? "PS5" : "PS4");
		printf("Host ID:                           %s\n", qPrintable(CoreLibrary::MacOf(console).ToString().toUpper()));
		if(const auto title = console.running_title())
		{
			printf("Running App Title ID:              %s\n", title->title_id.c_str());
			printf("Running App Name:                  %s\n", title->name.c_str());
		}
		printf("--\n");
		fflush(stdout);
	}

	bool Answering(Presence presence)
	{
		return presence == Presence::ready || presence == Presence::rest_mode;
	}

	class FindOne final : public consoles::NetworkWatcher
	{
		public:
			FindOne(const QString &address, platform::StopSource &stop) : address(address), stop(stop) {}

			void on_view(const consoles::NetworkView &view) override
			{
				for(const auto &console : view.nearby)
				{
					const auto seen = console->last_address();
					if(!seen || !Answering(console->presence()))
						continue;
					// For a console saved by name the core gives the name
					if(seen->is_name() && !addresses)
						addresses = FindConsoleAddresses(stop.token());
					const QString at = seen->is_name() ? addresses->value(CoreLibrary::MacOf(*console).ToString()) : QString::fromStdString(seen->text());
					if(at != address)
						continue;
					found = console;
					stop.request_stop();
					return;
				}
			}

			std::shared_ptr<Console> found;

		private:
			QString address;
			std::optional<QHash<QString, QString>> addresses;
			platform::StopSource &stop;
	};

	int Discover(CoreLibrary &core, Settings *settings, const QStringList &args)
	{
		const auto host = OptionValue(args, {"-h", "--host"});
		if(!host)
		{
			fprintf(stderr, "No host specified, see --help.\n");
			return 1;
		}
		bool timeout_ok = false;
		double timeout_sec = OptionValue(args, {"-t", "--timeout"}).value_or(QString()).toDouble(&timeout_ok);
		if(!timeout_ok || timeout_sec <= 0)
			timeout_sec = DISCOVER_DEFAULT_TIMEOUT_SEC;

		platform::StopSource stop;
		QThread *timeout = QThread::create([&stop, timeout_sec] {
			constexpr int step_ms = 50;
			for(int waited = 0; waited < timeout_sec * 1000 && !stop.stop_requested(); waited += step_ms)
				QThread::msleep(step_ms);
			stop.request_stop();
		});
		timeout->start();
		const auto finish = [&](int result) {
			stop.request_stop();
			timeout->wait();
			delete timeout;
			return result;
		};

		// A console this app knows can be asked directly, even at a hostname or an IPv6 address
		for(const RegisteredHost &registered : settings->GetRegisteredHosts())
		{
			const auto console = core.FindConsole(registered.GetServerMAC());
			const auto seen = console ? console->last_address() : std::nullopt;
			if(!seen || QString::fromStdString(seen->text()) != *host)
				continue;
			const auto checked = console->check(stop.token());
			if(checked && Answering(checked.value()))
				PrintConsole(*console, checked.value());
			return finish(checked ? 0 : 1);
		}

		QString address = *host;
		if(QHostAddress(address).isNull())
		{
			for(const QHostAddress &resolved : QHostInfo::fromName(address).addresses())
			{
				if(resolved.protocol() == QAbstractSocket::IPv4Protocol)
				{
					address = resolved.toString();
					break;
				}
			}
		}
		auto ranges = consoles::SearchRanges::parse(std::vector<std::string>{(address + "/32").toStdString()}, true);
		if(!ranges)
		{
			fprintf(stderr, "Can't search for %s: unregistered consoles are found by IPv4 address.\n", qPrintable(*host));
			return finish(1);
		}
		FindOne find(address, stop);
		const auto searched = core.Chiaki().consoles().find_on_my_network(ranges.value(), find, stop.token());
		if(find.found)
			PrintConsole(*find.found, find.found->presence());
		return finish(searched ? 0 : 1);
	}

	int Wakeup(CoreLibrary &core, const QStringList &args)
	{
		const auto host = OptionValue(args, {"-h", "--host"});
		const auto regist_key = OptionValue(args, {"-r", "--registkey"});
		if(!host)
		{
			fprintf(stderr, "No host specified, see --help.\n");
			return 1;
		}
		if(!regist_key)
		{
			fprintf(stderr, "No registration key specified, see --help.\n");
			return 1;
		}
		if(regist_key->size() > 8)
		{
			fprintf(stderr, "Given registkey is too long.\n");
			return 1;
		}

		const ChiakiTarget target = args.contains("-4") || args.contains("--ps4") ? CHIAKI_TARGET_PS4_10 : CHIAKI_TARGET_PS5_1;
		QByteArray key = regist_key->toUtf8();
		key.append(consoles::PairingKeys::registration_key_size - key.size(), '\0');
		// Waking takes only the registration key, but the core refuses a pairing whose remote play
		// key is all zero, so it is given one that is never used
		const QByteArray unused_morning(consoles::PairingKeys::remote_play_key_size, '\x01');
		const auto console = core.ConsoleWithKeys(key, unused_morning, target, QString(), *host);
		const QString refusal = console ? core.Wake(*console, *host) : QStringLiteral("The console could not be set up");
		if(refusal.isEmpty())
			return 0;
		fprintf(stderr, "%s\n", qPrintable(refusal));
		return 1;
	}
}

const QStringList &CliCommandNames()
{
	static const QStringList names = {"discover", "wakeup"};
	return names;
}

int RunCliCommand(Settings *settings, const QStringList &args)
{
	CoreLibrary core(settings);
	if(!core.IsOpen())
	{
		fprintf(stderr, "The core could not be opened.\n");
		return 1;
	}
	// There is no event loop to show the core's log as it goes, so it is printed at the end
	ChiakiLog log;
	chiaki_log_init(&log, CHIAKI_LOG_ALL & ~CHIAKI_LOG_VERBOSE, [](ChiakiLogLevel level, const char *msg, void *) {
		fprintf(stderr, "[%c] %s\n", chiaki_log_level_char(level), msg);
	}, nullptr);
	core.SetSessionLog(&log);
	const int result = args[0] == "discover" ? Discover(core, settings, args) : Wakeup(core, args);
	core.SetSessionLog(nullptr);
	return result;
}
