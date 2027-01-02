
// Use the native entry point instead of SDL's WinMain wrapper.
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif
#endif
#ifdef main
#undef main
#endif

// ugly workaround because Windows does weird things and ENOTIME
int real_main(int argc, char *argv[]);
int main(int argc, char *argv[]) { return real_main(argc, argv); }

#include <streamsession.h>
#include <settings.h>
#include <host.h>
#include <controllermanager.h>
#include <discoverymanager.h>
#include <qmlmainwindow.h>
#include "language.h"
#include "loghistory.h"
#include <QApplication>
#include <QtTypes>
#include <SDL3/SDL_main.h>

#include <clicommands.h>
#include <consolelist.h>
#include <launchrequest.h>
#include <linkserver.h>
#include <qmlbackend.h>


#define REGIST_KEY_SIZE 16
#define MORNING_SIZE 16

#include <stdio.h>
#include <string.h>

#ifdef CHIAKI_HAVE_WEBENGINE
#include <QtWebEngineQuick>
#endif

#include <QCommandLineParser>
#include <QMap>
#include <QSurfaceFormat>
#include <QTimer>

Q_DECLARE_METATYPE(ChiakiLogLevel)

#if defined(CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE) && defined(Q_OS_LINUX)
#include <QtPlugin>
Q_IMPORT_PLUGIN(SDInputContextPlugin)
#endif

int RunStream(QGuiApplication &app, const StreamSessionConnectInfo &connect_info);
int RunMain(QGuiApplication &app, Settings *settings, bool exit_app_on_stream_exit, LinkOpener &links, const std::optional<RegisteredHost> &console = std::nullopt, const LaunchOptions &options = {});

int real_main(int argc, char *argv[])
{
	qRegisterMetaType<DiscoveryHost>();
	qRegisterMetaType<PsnFailure>();
	qRegisterMetaType<RegisteredHost>();
	qRegisterMetaType<HostMAC>();
	qRegisterMetaType<ChiakiQuitReason>();
	qRegisterMetaType<ChiakiLogLevel>();

	QGuiApplication::setOrganizationName("Chiaki");
	QGuiApplication::setApplicationName("Chiaki");
	QGuiApplication::setApplicationVersion(CHIAKI_VERSION);
	QGuiApplication::setApplicationDisplayName("chiaki-ng");
#if defined(Q_OS_MACOS)
	// Use a plain CAMetalLayer for Vulkan windows. Qt's own layer presents in step with each
	// live resize, but our swapchain presents from the render thread, so every resize step
	// stalled and resizing the window became very slow.
	qputenv("QT_MTL_NO_TRANSACTION", "1");
	// The Vulkan loader also reads Homebrew's driver folder, so with Homebrew's molten-vk installed
	// the app loaded a second MoltenVK beside its own and listed every GPU twice. Use only the
	// bundled one. Setting any of these variables yourself keeps your choice.
	const QString moltenvk_icd = QFileInfo(QString::fromLocal8Bit(argv[0])).canonicalPath()
		+ "/../Resources/vulkan/icd.d/MoltenVK_icd.json";
	if(QFileInfo::exists(moltenvk_icd) && !qEnvironmentVariableIsSet("VK_DRIVER_FILES")
		&& !qEnvironmentVariableIsSet("VK_ICD_FILENAMES") && !qEnvironmentVariableIsSet("VK_LOADER_DRIVERS_SELECT")
		&& !qEnvironmentVariableIsSet("VK_LOADER_DRIVERS_DISABLE"))
		qputenv("VK_DRIVER_FILES", QFileInfo(moltenvk_icd).canonicalFilePath().toUtf8());
#endif
#if defined(Q_OS_LINUX)
	if(qEnvironmentVariableIsSet("FLATPAK_ID"))
		QGuiApplication::setDesktopFileName(qEnvironmentVariable("FLATPAK_ID"));
	else
#endif
		// The name of the desktop file it is installed with, so a taskbar can match the window to its icon
		QGuiApplication::setDesktopFileName("chiaking");

	qputenv("QTWEBENGINE_CHROMIUM_FLAGS", "--disable-gpu");
#if defined(Q_OS_WIN)
	const size_t cSize = strlen(argv[0])+1;
	wchar_t wc[cSize];
	mbstowcs (wc, argv[0], cSize);
	QString import_path = QFileInfo(QString::fromWCharArray(wc)).dir().absolutePath() + "/qml";
	qputenv("QML_IMPORT_PATH", import_path.toUtf8());
	// Microsoft's OpenCL, OpenGL and Vulkan Compatibility Pack adds the Dozen driver (Vulkan on
	// D3D12) beside the GPU's own, and loading it can crash the app even when it isn't used. Where
	// Dozen is the only Vulkan driver, Vulkan then finds no device and chiaki-ng uses OpenGL,
	// which the pack also provides. Setting either variable yourself keeps your choice.
	if(!qEnvironmentVariableIsSet("VK_LOADER_DRIVERS_DISABLE") && !qEnvironmentVariableIsSet("VK_LOADER_DRIVERS_SELECT"))
		qputenv("VK_LOADER_DRIVERS_DISABLE", "*dzn*");
#endif
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
	qputenv("ANV_VIDEO_DECODE", "1");
	qputenv("RADV_PERFTEST", "video_decode");
#endif
#ifdef CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	if (qEnvironmentVariableIsSet("SteamDeck"))
		qputenv("QT_IM_MODULE", "sdinput");
#endif

    SDL_SetHint(SDL_HINT_APP_NAME, "chiaki-ng");

	SDL_SetMainReady();
	if(!SDL_Init(SDL_INIT_AUDIO))
	{
		fprintf(stderr, "SDL Audio init failed: %s\n", SDL_GetError());
		return 1;
	}

	QGuiApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
#ifdef CHIAKI_HAVE_WEBENGINE
	QtWebEngineQuick::initialize();
#endif
	QApplication app(argc, argv);

	// macOS shows the bundle's own icon
#ifndef Q_OS_MACOS
#ifdef CHIAKI_BETA_ICON
	QGuiApplication::setWindowIcon(QIcon(":/icons/chiaking-beta.svg"));
#else
	QGuiApplication::setWindowIcon(QIcon(":/icons/chiaking.svg"));
#endif
#endif

	LogHistory::CaptureMessages();
	// macOS hands links over as events, which can come before anything else does
	LinkOpener links;
	app.installEventFilter(&links);

	QCommandLineParser parser;
	parser.setOptionsAfterPositionalArgumentsMode(QCommandLineParser::ParseAsPositionalArguments);
	parser.addHelpOption();
	
	QStringList cmds;
	cmds.append("stream");
	cmds.append("list");
	cmds.append(CliCommandNames());

	parser.addPositionalArgument("command", cmds.join(", "));
	parser.addPositionalArgument("nickname", "Needed for stream command to get credentials for connecting. "
			"Use 'list' to get the nickname.");
	parser.addPositionalArgument("host", "Address to connect to (when using the stream command). Leave it out to have chiaki-ng find the console on your network or over the internet.");

	QCommandLineOption profile_option("profile", "", "profile", "Configuration profile");
	parser.addOption(profile_option);

	QCommandLineOption stream_exit_option("exit-app-on-stream-exit", "Exit the GUI application when the stream session ends.");
	parser.addOption(stream_exit_option);

	QCommandLineOption regist_key_option("registkey", "", "registkey");
	parser.addOption(regist_key_option);

	QCommandLineOption morning_option("morning", "", "morning");
	parser.addOption(morning_option);

	QCommandLineOption fullscreen_option("fullscreen", "Start window in fullscreen mode [maintains aspect ratio, adds black bars to fill unsused parts of screen if applicable] (only for use with stream command).");
	parser.addOption(fullscreen_option);

	QCommandLineOption dualsense_option("dualsense", "Enable DualSense haptics and adaptive triggers (PS5 and DualSense connected via USB only).");
	// Does nothing any more, but shortcuts made for older versions have it
	dualsense_option.setFlags(QCommandLineOption::HiddenFromHelp);
	parser.addOption(dualsense_option);

	QCommandLineOption zoom_option("zoom", "Start window in fullscreen zoomed in to fit screen [maintains aspect ratio, cutting off edges of image to fill screen] (only for use with stream command)");
	parser.addOption(zoom_option);

	QCommandLineOption stretch_option("stretch", "Start window in fullscreen stretched to fit screen [distorts aspect ratio to fill screen] (only for use with stream command).");
	parser.addOption(stretch_option);

	QCommandLineOption passcode_option("passcode", "Automatically send your PlayStation login passcode (only affects users with a login passcode set on their PlayStation console).", "passcode");
	parser.addOption(passcode_option);

	QCommandLineOption opengl_option("opengl", "Switch the renderer to OpenGL from now on, for systems where Vulkan shows a blank window or crashes (switch back under Settings > Video > Renderer).");
	parser.addOption(opengl_option);

	parser.process(app);
	QStringList args = parser.positionalArguments();

	Settings settings(parser.isSet(profile_option) ? parser.value(profile_option) : QString());
	bool exit_app_on_stream_exit = parser.isSet(stream_exit_option);
	if(parser.isSet(profile_option))
		settings.SetCurrentProfile(parser.value(profile_option));
	Settings alt_settings(parser.isSet(profile_option) ? "" : settings.GetCurrentProfile());
	if(!settings.GetCurrentProfile().isEmpty())
		QGuiApplication::setApplicationDisplayName(QString("chiaki-ng:%1").arg(settings.GetCurrentProfile()));
	bool use_alt_settings = false;
	if(!parser.isSet(profile_option))
		use_alt_settings = true;

	// What is set and registered, the same for every way of starting a stream
	Settings *active_settings = use_alt_settings ? &alt_settings : &settings;
	if(parser.isSet(opengl_option))
	{
		active_settings->SetRenderBackend(RenderBackend::OpenGL);
		active_settings->SetVulkanStartupPending(false);
		active_settings->Sync();
	}

	Language::Load(active_settings->GetLanguage());

	if(args.length() == 1 && IsAppLink(args[0]))
	{
#ifndef Q_OS_MACOS
		// The copy that is already open asks about it
		if(!parser.isSet(profile_option) && LinkServer::HandOver(args[0]))
			return 0;
#endif
		links.Open(args[0]);
		args.clear();
	}
	if(args.length() == 0)
		return RunMain(app, active_settings, exit_app_on_stream_exit, links);

	if(args[0] == "list")
	{
		for(const auto &host : active_settings->GetConsoles())
		{
			printf("Host: %s \n", host.GetServerNickname().toLocal8Bit().constData());
			printf("    Hardware ID: %s (%s)\n", host.GetServerMAC().ToString().toLocal8Bit().constData(), chiaki_target_is_ps5(host.GetTarget()) ? "PS5" : "PS4");
		}
		return 0;
	}
	if(args[0] == "stream")
	{
		if(args.length() < 2)
			parser.showHelp(1);

		QString problem;
		const auto options = ParseLaunchOptions(parser.isSet(fullscreen_option), parser.isSet(zoom_option), parser.isSet(stretch_option), parser.value(passcode_option), &problem);
		if(!options)
		{
			printf("%s\n", problem.toLocal8Bit().constData());
			return 1;
		}
		// Without an address the app finds the console itself, at home or over the internet
		if(args.length() == 2 && parser.value(regist_key_option).isEmpty() && parser.value(morning_option).isEmpty())
		{
			const auto console = ConsoleToLaunch(active_settings->GetConsoles(), args[1], &problem);
			if(!console)
			{
				printf("%s\n", problem.toLocal8Bit().constData());
				return 1;
			}
			return RunMain(app, active_settings, exit_app_on_stream_exit, links, console, *options);
		}

		//QString host = args[sizeof(args) -1]; //the ip is always the last param for stream
		QString host = args[args.size()-1];
		QByteArray morning;
		QByteArray regist_key;
		ChiakiTarget target = CHIAKI_TARGET_PS4_10;

		if(parser.value(regist_key_option).isEmpty() && parser.value(morning_option).isEmpty())
		{
			if(args.length() < 3)
				parser.showHelp(1);

			QList<HostMAC> at_address;
			for(const auto &known : active_settings->GetConsoles())
				if(known.GetLastAddress() == host)
					at_address.append(known.GetServerMAC());
			for(const auto &manual : active_settings->GetManualHosts())
				if(manual.GetRegistered() && manual.GetHost() == host)
					at_address.append(manual.GetMAC());
			const auto console = ConsoleToLaunch(active_settings->GetConsoles(), args[1], &problem, at_address);
			if(!console)
			{
				printf("%s\n", problem.toLocal8Bit().constData());
				return 1;
			}
			morning = console->GetRPKey();
			regist_key = console->GetRPRegistKey();
			target = console->GetTarget();
		}
		else
		{
			// TODO: explicit option for target
			regist_key = parser.value(regist_key_option).toUtf8();
			if(regist_key.length() > REGIST_KEY_SIZE)
			{
				printf("Given regist key is too long (expected size <=%llu, got %" PRIdQSIZETYPE")\n",
					(unsigned long long)REGIST_KEY_SIZE,
					regist_key.length());
				return 1;
			}
			regist_key += QByteArray(REGIST_KEY_SIZE - regist_key.length(), 0);
			morning = QByteArray::fromBase64(parser.value(morning_option).toUtf8());
			if(morning.length() != MORNING_SIZE)
			{
				printf("Given morning has invalid size (expected %llu, got %" PRIdQSIZETYPE")\n",
					(unsigned long long)MORNING_SIZE,
					morning.length());
				printf("Given morning has invalid size (expected %llu)", (unsigned long long)MORNING_SIZE);
				return 1;
			}
		}
		active_settings->UseAccountOfKey(regist_key);
		StreamSessionConnectInfo connect_info(
				active_settings,
				target,
				std::move(host),
				QString(),
				std::move(regist_key),
				std::move(morning),
				QString(options->passcode),
				QString(),
				false,
				parser.isSet(fullscreen_option),
				parser.isSet(zoom_option),
				parser.isSet(stretch_option));

		return RunStream(app, connect_info);
	}
	else if(CliCommandNames().contains(args[0]))
	{
		return RunCliCommand(active_settings, args);
	}
	else
	{
		parser.showHelp(1);
	}
}

int RunMain(QGuiApplication &app, Settings *settings, bool exit_app_on_stream_exit, LinkOpener &links, const std::optional<RegisteredHost> &console, const LaunchOptions &options)
{
	QmlMainWindow main_window(settings, exit_app_on_stream_exit);
	main_window.show();
	QObject::connect(&links, &LinkOpener::opened, main_window.getBackend(), [&main_window](const QString &link) {
		main_window.raise();
		main_window.requestActivate();
		main_window.getBackend()->openLink(link);
	});
	// Before anything can be found for a console set to connect at launch, which this one goes before
	if(console)
		main_window.getBackend()->launchConsole(console->GetServerMAC(), options);
	else if(!links.HasWaiting())
		main_window.getBackend()->useAccountOfSetConsole();
	QTimer::singleShot(0, main_window.getBackend(), [&links] { links.Start(); });
#ifndef Q_OS_MACOS
	LinkServer link_server;
	QObject::connect(&link_server, &LinkServer::received, &links, &LinkOpener::Open);
	link_server.Listen();
#endif
	return app.exec();
}

int RunStream(QGuiApplication &app, const StreamSessionConnectInfo &connect_info)
{
	QmlMainWindow main_window(connect_info);
	main_window.show();
	return app.exec();
}
