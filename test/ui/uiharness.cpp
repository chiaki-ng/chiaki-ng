// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Opens the app's real screens without a window, a console or the user's settings, sends the keys a
// controller sends and says where the focus went.

#include "mockbackend.h"
#include "qmlqrprovider.h"
#include "qmlsvgprovider.h"

#include <QAccessible>
#include <QApplication>
#include <QCommandLineParser>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QKeyEvent>
#include <QMetaProperty>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QQuickGraphicsDevice>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSet>
#include "loghistory.h"
#include <QSettings>
#include <QTemporaryDir>
#include <QTranslator>
#include <QTextStream>
#include <rhi/qrhi.h>

#include <functional>

static QStringList qml_problems;
// What ctest takes as skipped
static constexpr int no_graphics = 77;
static QTextStream out(stdout);

static void Message(QtMsgType type, const QMessageLogContext &, const QString &text)
{
	// What a screen gets wrong shows up only as a warning
	static const QStringList bad = {"TypeError", "ReferenceError", "Cannot assign", "is not defined", "is not a function",
		"is not a type", "Unable to assign", "Binding loop", "no signal of the target matches", "Cannot open", "non-existent property", "Syntax error"};
	for(const QString &mark : bad)
		if(text.contains(mark))
		{
			if(!qml_problems.contains(text))
				qml_problems.append(text);
			return;
		}
	if(type >= QtCriticalMsg || qEnvironmentVariableIsSet("CHIAKI_UI_VERBOSE"))
		QTextStream(stderr) << text << "\n";
}

struct KeyName
{
	const char *name;
	Qt::Key key;
	Qt::KeyboardModifiers modifiers = Qt::NoModifier;
};

// As QmlController sends them
static constexpr KeyName key_names[] = {
	{"up", Qt::Key_Up}, {"down", Qt::Key_Down}, {"left", Qt::Key_Left}, {"right", Qt::Key_Right},
	{"cross", Qt::Key_Return}, {"circle", Qt::Key_Escape}, {"square", Qt::Key_No}, {"triangle", Qt::Key_Yes},
	{"l1", Qt::Key_PageUp}, {"r1", Qt::Key_PageDown}, {"options", Qt::Key_Menu}, {"l3", Qt::Key_F1}, {"r3", Qt::Key_F2},
	{"streammenu", Qt::Key_O, Qt::ControlModifier}};

class Harness
{
	public:
		Harness(QSize size) : size(size), window(&control)
		{
			window.setColor(QColor("#0e1621"));
			window.setGeometry(0, 0, size.width(), size.height());
			window.contentItem()->setSize(size);
		}

		~Harness()
		{
			delete root;
			window.setRenderTarget({});
			target.reset();
			pass.reset();
			depth.reset();
			texture.reset();
			control.invalidate();
		}

		bool broken = false;

		bool Load(QQmlEngine &engine)
		{
			if(!control.initialize())
			{
				out << "SKIPPED no graphics device here\n";
				return false;
			}
			QRhi *rhi = window.rhi();
			texture.reset(rhi->newTexture(QRhiTexture::RGBA8, size, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
			depth.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size, 1));
			if(!texture->create() || !depth->create())
				return false;
			QRhiTextureRenderTargetDescription description{QRhiColorAttachment(texture.get())};
			description.setDepthStencilBuffer(depth.get());
			target.reset(rhi->newTextureRenderTarget(description));
			pass.reset(target->newCompatibleRenderPassDescriptor());
			target->setRenderPassDescriptor(pass.get());
			if(!target->create())
				return false;
			window.setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(target.get()));
			QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/Main.qml")));
			root = qobject_cast<QQuickItem *>(component.createWithInitialProperties({{"parent", QVariant::fromValue(window.contentItem())}}));
			if(!root)
			{
				// A screen that doesn't load is a failure and never a reason to skip
				out << "FAIL " << component.errorString() << "\n";
				broken = true;
				return false;
			}
			root->setSize(size);
			// The app gives its offscreen window the focus the same way
			QFocusEvent focus(QEvent::FocusIn);
			QCoreApplication::sendEvent(&window, &focus);
			Settle(600);
			return true;
		}

		void Settle(int ms)
		{
			QElapsedTimer timer;
			timer.start();
			do
			{
				QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
				control.polishItems();
				control.beginFrame();
				control.sync();
				control.render();
				control.endFrame();
			} while(timer.elapsed() < ms);
			QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		}

		bool Send(const QString &name, int settle = 350)
		{
			for(const KeyName &key : key_names)
				if(name == QLatin1String(key.name))
				{
					Press(key.key, key.modifiers);
					Settle(settle);
					return true;
				}
			return false;
		}

		void Press(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier, quint32 scan_code = 0x7fff0000)
		{
			QKeyEvent press(QEvent::KeyPress, key, modifiers, scan_code, 0, 0);
			QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier, scan_code, 0, 0);
			QCoreApplication::sendEvent(&window, &press);
			QCoreApplication::sendEvent(&window, &release);
		}

		void Click(QPointF at)
		{
			for(const auto type : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease})
			{
				QMouseEvent event(type, at, at, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
					type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
				QCoreApplication::sendEvent(&window, &event);
			}
			Settle(350);
		}

		QImage Grab()
		{
			Settle(50);
			QRhiReadbackResult result;
			control.beginFrame();
			control.sync();
			control.render();
			QRhiResourceUpdateBatch *batch = window.rhi()->nextResourceUpdateBatch();
			batch->readBackTexture({texture.get()}, &result);
			control.commandBuffer()->resourceUpdate(batch);
			control.endFrame();
			window.rhi()->finish();
			QImage image(reinterpret_cast<const uchar *>(result.data.constData()), result.pixelSize.width(), result.pixelSize.height(), QImage::Format_RGBA8888_Premultiplied);
			return window.rhi()->isYUpInFramebuffer() ? image.flipped() : image.copy();
		}

		static bool IsStop(const QQuickItem *item)
		{
			return item->isVisible() && item->isEnabled() && item->activeFocusOnTab() && item->width() > 0 && item->height() > 0 && Opacity(item) > 0.05;
		}

		static double Opacity(const QQuickItem *item)
		{
			double opacity = 1;
			for(; item; item = item->parentItem())
				opacity *= item->opacity();
			return opacity;
		}

		// The dialog or list that has the focus, since nothing behind it can be reached, or else everything
		QQuickItem *Front() const
		{
			for(QQuickItem *item = window.activeFocusItem(); item; item = item->parentItem())
				if(item->inherits("QQuickPopupItem"))
					return item;
			return window.contentItem();
		}

		QList<QQuickItem *> Stops() const
		{
			QList<QQuickItem *> stops;
			std::function<void(QQuickItem *)> walk = [&](QQuickItem *item) {
				if(!item->isVisible() || !item->isEnabled())
					return;
				if(IsStop(item))
					stops.append(item);
				for(QQuickItem *child : item->childItems())
					walk(child);
			};
			walk(Front());
			return stops;
		}

		QRectF Area(const QQuickItem *item) const { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }

		QString Describe(const QQuickItem *item) const
		{
			if(!item)
				return "NOTHING";
			QString type = QString::fromLatin1(item->metaObject()->className()).section("_QML", 0, 0);
			QString label;
			for(const char *property : {"text", "displayText", "title", "placeholderText", "name"})
				if(label.isEmpty())
					label = item->property(property).toString().simplified().left(50);
			if(label.isEmpty())
				if(QAccessibleInterface *accessible = QAccessible::queryAccessibleInterface(const_cast<QQuickItem *>(item)))
					label = accessible->text(QAccessible::Name);
			const QRectF area = Area(item);
			return QStringLiteral("%1 \"%2\"%3 @%4,%5 %6x%7").arg(type, label, item->objectName().isEmpty() ? "" : " #" + item->objectName())
				.arg(qRound(area.x())).arg(qRound(area.y())).arg(qRound(area.width())).arg(qRound(area.height()));
		}

		// A focused control the player can't see is as bad as none
		QString FocusProblem() const
		{
			const QQuickItem *item = window.activeFocusItem();
			if(!item || item == window.contentItem())
				return "focus is lost";
			if(!IsStop(item))
				return "focus is on something that isn't a control";
			const QRectF area = Area(item);
			const QRectF seen = area.intersected(QRectF(QPointF(), QSizeF(size)));
			if(seen.height() < std::min(area.height(), double(size.height())) * 0.6 || seen.width() < std::min(area.width(), double(size.width())) * 0.6)
				return "the focused control is off the screen";
			return {};
		}

		// Walks every direction from every control that can be reached, and returns how many problems there are
		int Audit()
		{
			static const std::pair<const char *, Qt::Key> directions[] = {{"up", Qt::Key_Up}, {"down", Qt::Key_Down}, {"left", Qt::Key_Left}, {"right", Qt::Key_Right}};
			int problems = 0;
			const auto report = [&](const QString &text) { out << "PROBLEM " << text << "\n"; problems++; };
			if(const QString problem = FocusProblem(); !problem.isEmpty())
			{
				report("on opening: " + problem + ": " + Describe(window.activeFocusItem()));
				const QList<QQuickItem *> stops = Stops();
				if(stops.isEmpty())
					return problems;
				stops.first()->forceActiveFocus(Qt::TabFocusReason);
				Settle(350);
			}
			QList<QPointer<QQuickItem>> queue{window.activeFocusItem()};
			QSet<QQuickItem *> reached{window.activeFocusItem()};
			out << "START " << Describe(queue.first()) << "\n";
			for(int i = 0; i < queue.size() && i < 400; i++)
			{
				const QPointer<QQuickItem> from = queue[i];
				for(const auto &[name, key] : directions)
				{
					// Reached once, it counts: one choice of a row is only a tab stop while it has the focus
					if(!from || !from->isVisible() || !from->isEnabled())
						break;
					from->forceActiveFocus(Qt::TabFocusReason);
					Settle(20);
					const QString before = Describe(from);
					Press(key);
					Settle(20);
					QQuickItem *to = window.activeFocusItem();
					if(to == from)
						continue;
					out << "  " << before << " --" << name << "--> " << Describe(to) << "\n";
					if(to && reached.contains(to))
						continue;
					// Scrolling may still be bringing it into view
					Settle(350);
					to = window.activeFocusItem();
					if(const QString problem = FocusProblem(); !problem.isEmpty())
					{
						report(name + QString(" from ") + before + ": " + problem + ": " + Describe(to));
						continue;
					}
					if(!reached.contains(to))
					{
						reached.insert(to);
						queue.append(to);
					}
				}
			}
			for(QQuickItem *stop : Stops())
			{
				// A control's own parts, such as a combo box's text, come with it
				bool part = false;
				for(QQuickItem *parent = stop; parent; parent = parent->parentItem())
					part = part || reached.contains(parent);
				if(!part)
					report("can't be reached: " + Describe(stop));
			}
			out << "REACHED " << reached.size() << " controls, " << problems << " problems\n";
			return problems;
		}

		QQuickItem *root = nullptr;
		QSize size;
		QQuickRenderControl control;
		QQuickWindow window;

	private:
		std::unique_ptr<QRhiTexture> texture;
		std::unique_ptr<QRhiRenderBuffer> depth;
		std::unique_ptr<QRhiTextureRenderTarget> target;
		std::unique_ptr<QRhiRenderPassDescriptor> pass;
};

int main(int argc, char **argv)
{
	// Before anything can read the user's own settings
	QTemporaryDir folder;
	if(!folder.isValid())
		return 2;
	QSettings::setDefaultFormat(QSettings::IniFormat);
	for(const auto format : {QSettings::IniFormat, QSettings::NativeFormat})
		for(const auto scope : {QSettings::UserScope, QSettings::SystemScope})
			QSettings::setPath(format, scope, folder.path());
	if(!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
		qputenv("QT_QPA_PLATFORM", "offscreen");
	// Without this the offscreen platform draws in software, which leaves the effects out
	if(!qEnvironmentVariableIsSet("QT_QUICK_BACKEND"))
		qputenv("QT_QUICK_BACKEND", "rhi");
	QCoreApplication::setOrganizationName("ChiakiUiHarness");
	QCoreApplication::setApplicationName("ChiakiUiHarness");
	qInstallMessageHandler(Message);
	QApplication app(argc, argv);
#ifdef Q_OS_MACOS
	// The offscreen platform would ask for OpenGL, which it can't make here
	QQuickWindow::setGraphicsApi(QSGRendererInterface::Metal);
#endif

	QCommandLineParser parser;
	parser.setApplicationDescription("Drives the app's screens with controller keys. Steps run in order:\n"
		"  <key>            up down left right cross circle square triangle l1 r1 options l3 r3 streammenu\n"
		"  <key>*<n>        the key n times\n"
		"  open:<function>  calls a function of Main.qml, such as open:showSettingsDialog\n"
		"  emit:<signal>    calls a signal or function of the backend that takes no arguments\n"
		"  set:<name>=<v>   changes one of the app's settings\n"
		"  pad:<id>,<name>  maps this controller instead, such as pad:0x045e:0x02fd,Xbox\n"
		"  key:<key>        presses a key on a keyboard, such as key:G or key:Escape\n"
		"  press:<input>    presses a button of it by its number, such as press:b4, and lets go\n"
		"  hold:<input>     presses it and keeps it down\n"
		"  click:<x>,<y>    clicks there with the mouse\n"
		"  wait:<ms>        lets time pass\n"
		"  shot:<file>      saves a picture\n"
		"  audit            walks every direction from every control and lists what can't be reached\n"
		"  focus:<text>     fails unless the focused control's description contains the text\n"
		"  type:<text>      types into the focused field, once Cross has opened it\n"
		"  called:<name>    fails unless a screen called this function of the backend\n"
		"  quick:<key>*<n>  the key held down, as fast as a controller repeats it\n"
		"  is:<expression>  fails unless this is true in Main.qml, such as is:!confirmDialog.visible\n"
		"  js:<expression>  runs this in Main.qml and says what comes of it\n"
		"  where            says where the focus is\n"
		"  calls            says what was called since it was last asked");
	parser.addHelpOption();
	QCommandLineOption size_option("size", "The window's size", "WxH", "1280x800");
	QCommandLineOption empty_option("empty", "Without consoles, controllers and invitations");
	QCommandLineOption session_option("session", "While a stream runs");
	QCommandLineOption first_option("first-run", "With the questions a new user is asked");
	QCommandLineOption quiet_option("quiet", "Says only what is wrong");
	QCommandLineOption catalogue_option("catalogue", "With the texts of this .qm file", "file");
	parser.addOptions({catalogue_option, size_option, empty_option, session_option, first_option, quiet_option});
	parser.addPositionalArgument("steps", "What to do", "[steps...]");
	parser.process(app);

	QTranslator translator;
	if(parser.isSet(catalogue_option))
	{
		if(!translator.load(parser.value(catalogue_option)))
			return 2;
		QCoreApplication::installTranslator(&translator);
	}

	Settings settings{QString()};
	if(!parser.isSet(first_option))
	{
		settings.SetRemotePlayAsk(false);
		settings.SetAddSteamShortcutAsk(false);
	}
	if(!parser.isSet(empty_option))
		MockBackend::AddConsoles(settings);
	MockSettings qml_settings(&settings);
	qml_settings.logs()->SetReportFolder(folder.filePath("reports"));
	LogHistory::Shared().Add("[2026-12-18 10:11:12:000123] [I] Console at 192.168.1.20");
	MockBackend backend(&qml_settings, &settings);
	qml_settings.calls = &backend.calls;
	for(const char *scheme : {"file", "http", "https"})
		QDesktopServices::setUrlHandler(scheme, &backend, "openUrl");
	const QStringList size = parser.value(size_option).split('x');

	const char *uri = "org.streetpea.chiaking";
	qmlRegisterSingletonInstance(uri, 1, 0, "Chiaki", &backend);
	qmlRegisterUncreatableType<MockWindow>(uri, 1, 0, "ChiakiWindow", {});
	qmlRegisterUncreatableType<QmlSettings>(uri, 1, 0, "ChiakiSettings", {});
	qmlRegisterUncreatableType<MockSession>(uri, 1, 0, "ChiakiSession", {});
	qmlRegisterUncreatableType<MockQrSignIn>(uri, 1, 0, "ChiakiQrSignIn", {});
	qmlRegisterSingletonType(QUrl(QStringLiteral("qrc:/Theme.qml")), uri, 1, 0, "Theme");

	int failures = 0;
	{
		QQmlEngine engine;
		engine.addImageProvider(QStringLiteral("svg"), new QmlSvgProvider);
		engine.addImageProvider(QStringLiteral("qr"), new QmlQrProvider);
		if(!parser.isSet(empty_option))
			backend.Populate();
		if(parser.isSet(session_option))
			backend.StartSession();
		Harness harness(QSize(size.value(0).toInt(), size.value(1).toInt()));
		if(!harness.Load(engine))
			return harness.broken ? 1 : no_graphics;
		const auto fail = [&](const QString &text) { out << "FAIL " << text << "\n"; failures++; };
		const bool quiet = parser.isSet(quiet_option);
		for(const QString &step : parser.positionalArguments())
		{
			const QString name = step.section(':', 0, 0);
			const QString value = step.section(':', 1);
			if(name == "open")
			{
				if(!QMetaObject::invokeMethod(harness.root, value.toLatin1().constData()))
					fail("no function " + value);
				harness.Settle(700);
			}
			else if(name == "emit")
			{
				if(!QMetaObject::invokeMethod(&backend, value.toLatin1().constData()))
					fail("no signal " + value);
				harness.Settle(500);
			}
			else if(name == "set")
			{
				if(!qml_settings.setProperty(value.section('=', 0, 0).toLatin1().constData(), value.section('=', 1)))
					fail("no setting " + value);
				harness.Settle(50);
			}
			else if(name == "type")
			{
				for(const QChar character : value)
				{
					QKeyEvent press(QEvent::KeyPress, 0, Qt::NoModifier, character);
					QCoreApplication::sendEvent(&harness.window, &press);
				}
				harness.Settle(50);
			}
			else if(name == "key")
			{
				harness.Press(QKeySequence(value)[0].key(), Qt::NoModifier, 0);
				harness.Settle(350);
			}
			else if(name == "pad")
				backend.ChooseController(value.section(',', 0, 0), value.section(',', 1));
			else if(name == "press" || name == "hold")
			{
				QStringList held;
				const ControllerInputs &inputs = backend.Mapper()->Inputs();
				for(auto it = inputs.cbegin(); it != inputs.cend(); ++it)
					if(it.value().contains(value))
						held.append(it.key());
				backend.Mapper()->SetHeld(held.isEmpty() ? QStringList{"none"} : held);
				backend.Mapper()->InputPressed(value);
				harness.Settle(150);
				if(name == "press")
				{
					backend.Mapper()->SetHeld({});
					harness.Settle(400);
				}
			}
			else if(name == "click")
				harness.Click({value.section(',', 0, 0).toDouble(), value.section(',', 1).toDouble()});
			else if(name == "wait")
				harness.Settle(value.toInt());
			else if(name == "shot")
			{
				if(!harness.Grab().save(value))
					fail("couldn't save " + value);
			}
			else if(name == "audit")
				failures += harness.Audit();
			else if(name == "focus")
			{
				if(!harness.Describe(harness.window.activeFocusItem()).contains(value))
					fail("the focus is on " + harness.Describe(harness.window.activeFocusItem()) + ", not " + value);
			}
			else if(name == "called")
			{
				if(!backend.calls.contains(value))
					fail("nothing called " + value + ", only " + backend.calls.join(' '));
			}
			else if(name == "quick")
			{
				const int times = std::max(1, value.section('*', 1).toInt());
				for(int i = 0; i < times; i++)
					harness.Send(value.section('*', 0, 0), i == 0 ? 250 : 80);
			}
			else if(name == "js" || name == "is")
			{
				QQmlExpression expression(qmlContext(harness.root), harness.root, value);
				bool undefined = false;
				const QVariant result = expression.evaluate(&undefined);
				if(expression.hasError())
					fail(expression.error().toString());
				else if(name == "js" && !undefined)
					out << value << " = " << result.toString() << "\n";
				else if(name == "is" && !result.toBool())
					fail("not so: " + value);
				harness.Settle(350);
			}
			else if(name == "where")
				out << "AT " << harness.Describe(harness.window.activeFocusItem()) << " " << harness.FocusProblem() << "\n";
			else if(name == "calls")
				out << "CALLS " << std::exchange(backend.calls, {}).join(' ') << "\n";
			else
			{
				const int times = std::max(1, step.section('*', 1).toInt());
				for(int i = 0; i < times; i++)
				{
					if(!harness.Send(step.section('*', 0, 0)))
					{
						fail("no step " + step);
						break;
					}
					if(!quiet)
						out << step.section('*', 0, 0) << " -> " << harness.Describe(harness.window.activeFocusItem()) << "\n";
					if(const QString problem = harness.FocusProblem(); !problem.isEmpty() && !quiet)
						out << "  note: " << problem << "\n";
				}
			}
			out.flush();
		}
	}
	for(const QString &problem : std::as_const(qml_problems))
		out << "QML " << problem << "\n";
	failures += qml_problems.size();
	out << (failures ? QStringLiteral("%1 failures\n").arg(failures) : QStringLiteral("ok\n"));
	out.flush();
	return failures ? 1 : 0;
}
