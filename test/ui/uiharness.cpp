// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Opens the app's real screens without a window, a console or the user's settings, sends the keys a
// controller sends and says where the focus went.

#include "uiscale.h"
#include "keyrepeat.h"
#include "mockbackend.h"
#include "qmlqrprovider.h"
#include "qmlsvgprovider.h"

#include <algorithm>
#include <QAccessible>
#include <QApplication>
#include <QCommandLineParser>
#include <QDesktopServices>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QKeyEvent>
#include <QMetaProperty>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlNetworkAccessManagerFactory>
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
#include <QWheelEvent>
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

// Nothing on the network is asked for: every picture from there is the app's own
class LocalPictures : public QNetworkAccessManager
{
	public:
		using QNetworkAccessManager::QNetworkAccessManager;

	protected:
		QNetworkReply *createRequest(Operation, const QNetworkRequest &, QIODevice *) override
		{
			return QNetworkAccessManager::createRequest(GetOperation, QNetworkRequest(QUrl(QStringLiteral("qrc:/icons/chiaking.svg"))));
		}
};

class LocalPicturesFactory : public QQmlNetworkAccessManagerFactory
{
	public:
		QNetworkAccessManager *create(QObject *parent) override { return new LocalPictures(parent); }
};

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

// Windows that hang from the screens wait for this one to show
class RenderControl : public QQuickRenderControl
{
	public:
		QWindow *shown = nullptr;
		QWindow *renderWindow(QPoint *) override { return shown; }
};

// Stands in for the languages whose texts are longer than the English ones
class LongTexts : public QTranslator
{
	public:
		bool isEmpty() const override { return false; }
		QString translate(const char *, const char *source, const char *, int) const override
		{
			const QString text = QString::fromUtf8(source);
			return text.isEmpty() ? QString() : text + " " + QString("weiterhin ").repeated(text.size() / 30 + 1).left(std::max<qsizetype>(2, text.size() * 35 / 100)).trimmed();
		}
};

class Harness
{
	public:
		Harness(QSize size) : size(size), window(&control)
		{
			window.setColor(QColor("#0e1621"));
			window.setObjectName("main");
			// As the app does on a large screen
			inner = ScaleUi(&window, size);
			window.contentItem()->setSize(inner);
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
			root->setSize(inner);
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
			QQuickWindow *receiver = modifiers == Qt::NoModifier ? Front() : &window;
			QCoreApplication::sendEvent(receiver, &press);
			QCoreApplication::sendEvent(receiver, &release);
		}

		// The window keys go to, as QmlController picks it: one of its own with the OpenGL renderer
		QQuickWindow *Front() const
		{
			auto *front = qobject_cast<QQuickWindow *>(QGuiApplication::focusWindow());
			return front && front->isVisible() ? front : const_cast<QQuickWindow *>(&window);
		}

		QQuickItem *Focus() const { return Front()->activeFocusItem(); }

		void Click(QPointF at)
		{
			for(const auto type : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease})
			{
				QMouseEvent event(type, at, at, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
					type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
				QCoreApplication::sendEvent(Front(), &event);
			}
			Settle(350);
		}

		quint64 wheel_time = 1000;
		void Wheel(QPointF at, int steps)
		{
			for(int step = 0; step < std::abs(steps); step++)
			{
				QWheelEvent event(at, at, {}, {0, steps > 0 ? -120 : 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
				// A view takes steps of the same moment for one
				wheel_time += 50;
				event.setTimestamp(wheel_time);
				QCoreApplication::sendEvent(Front(), &event);
				Settle(50);
			}
			Settle(600);
		}

		QImage Grab()
		{
			Settle(50);
			// Qt can't draw a window of its own without a screen
			if(Front() != &window)
				return {};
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
		QQuickItem *Scope() const
		{
			for(QQuickItem *item = Focus(); item; item = item->parentItem())
				if(item->inherits("QQuickPopupItem"))
					return item;
			return Front()->contentItem();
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
			walk(Scope());
			return stops;
		}

		QList<QQuickItem *> AllItems() const
		{
			QList<QQuickItem *> items;
			std::function<void(QQuickItem *)> walk = [&](QQuickItem *item) {
				items.append(item);
				for(QQuickItem *child : item->childItems())
					walk(child);
			};
			walk(Front()->contentItem());
			return items;
		}

		// Whether all of it is inside the window and what scrolls it
		bool Sees(const QQuickItem *item) const
		{
			const QRectF area = Area(item);
			bool inside = QRectF(QPointF(), QSizeF(Front() == &window ? size : Front()->size())).contains(area);
			for(const QQuickItem *parent = item->parentItem(); parent && inside; parent = parent->parentItem())
				inside = !parent->clip() || Area(parent).adjusted(-1, -1, 1, 1).contains(area);
			return inside;
		}

		// What a text is written on
		QRectF Panel(const QQuickItem *text) const
		{
			for(const QQuickItem *parent = text->parentItem(); parent; parent = parent->parentItem())
				// A popup's background is beside what it says
				if(parent->inherits("QQuickRectangle") || parent->inherits("QQuickPopupItem"))
					return Area(parent);
			return Area(text);
		}

		QStringList TooWide() const
		{
			QStringList wide;
			for(const QQuickItem *item : AllItems())
			{
				// The backdrop's shapes are single characters
				if(!item->isVisible() || Opacity(item) < 0.05 || !item->inherits("QQuickText") || item->property("text").toString().size() < 2)
					continue;
				QRectF place(QPointF(), QSizeF(Front() == &window ? size : Front()->size()));
				bool scrolls = false;
				for(const QQuickItem *parent = item->parentItem(); parent && !scrolls; parent = parent->parentItem())
				{
					// What slides sideways may go on past its side
					scrolls = parent->inherits("QQuickFlickable") && parent->property("contentWidth").toDouble() > parent->width() + 1;
					if(QByteArray(parent->metaObject()->className()).startsWith("GlassPanel"))
					{
						place = Area(parent);
						break;
					}
				}
				const QRectF area = Area(item);
				if(!scrolls && (area.left() < place.left() - 1 || area.right() > place.right() + 1))
					wide << Describe(item);
			}
			return wide;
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
			const QQuickItem *item = Focus();
			if(!item || item == Front()->contentItem())
				return "focus is lost";
			if(!IsStop(item))
				return "focus is on something that isn't a control";
			const QRectF area = Area(item);
			const QRectF seen = area.intersected(QRectF(QPointF(), QSizeF(Front() == &window ? size : Front()->size())));
			if(seen.height() < std::min(area.height(), double(size.height())) * 0.6 || seen.width() < std::min(area.width(), double(size.width())) * 0.6)
				return "the focused control is off the screen";
			return {};
		}

		// What is drawn last at a point, as Qt orders it
		static QQuickItem *DrawnAt(QQuickItem *item, QPointF scene)
		{
			// A button's shadow is made in an item beside it
			if(!item->isVisible() || item->opacity() < 0.05 || item->inherits("QQuickShaderEffectSource"))
				return nullptr;
			const bool inside = item->contains(item->mapFromScene(scene));
			if(item->clip() && !inside)
				return nullptr;
			QList<QQuickItem *> children = item->childItems();
			std::stable_sort(children.begin(), children.end(), [](const QQuickItem *a, const QQuickItem *b) { return a->z() < b->z(); });
			qsizetype i = children.size() - 1;
			for(; i >= 0 && children[i]->z() >= 0; i--)
				if(QQuickItem *drawn = DrawnAt(children[i], scene))
					return drawn;
			if(inside && item->flags().testFlag(QQuickItem::ItemHasContents))
				return item;
			for(; i >= 0; i--)
				if(QQuickItem *drawn = DrawnAt(children[i], scene))
					return drawn;
			return nullptr;
		}

		// What lies over the focused control, if anything does
		QQuickItem *Covering() const
		{
			QQuickItem *focus = Focus();
			// Its own open list may
			const QObject *list = focus ? focus->property("popup").value<QObject *>() : nullptr;
			if(!focus || (list && list->property("visible").toBool()))
				return nullptr;
			QQuickItem *drawn = DrawnAt(Front()->contentItem(), Area(focus).center());
			return !drawn || drawn == focus || focus->isAncestorOf(drawn) || drawn->isAncestorOf(focus) ? nullptr : drawn;
		}

		// Walks every direction from every control that can be reached, and returns how many problems there are
		int Audit()
		{
			static const std::pair<const char *, Qt::Key> directions[] = {{"up", Qt::Key_Up}, {"down", Qt::Key_Down}, {"left", Qt::Key_Left}, {"right", Qt::Key_Right}};
			int problems = 0;
			const auto report = [&](const QString &text) { out << "PROBLEM " << text << "\n"; problems++; };
			if(const QString problem = FocusProblem(); !problem.isEmpty())
			{
				report("on opening: " + problem + ": " + Describe(Focus()));
				const QList<QQuickItem *> stops = Stops();
				if(stops.isEmpty())
					return problems;
				stops.first()->forceActiveFocus(Qt::TabFocusReason);
				Settle(350);
			}
			QList<QPointer<QQuickItem>> queue{Focus()};
			// A list deletes the rows that scroll away, and others can come to their addresses
			struct Known
			{
				QHash<QQuickItem *, QPointer<QQuickItem>> items;
				void insert(QQuickItem *item) { items[item] = item; }
				bool contains(QQuickItem *item) const { return item && items.value(item) == item; }
			};
			Known reached, seen;
			reached.insert(Focus());
			int reached_count = 1;
			// How each control was reached, to get back to one that a tab change has hidden since
			QList<std::pair<int, Qt::Key>> routes{{-1, Qt::Key_unknown}};
			const auto bring = [&](int at) {
				if(queue[at] && IsStop(queue[at]) && Focus() == queue[at])
					return true;
				if(queue[at] && queue[at]->isVisible() && queue[at]->isEnabled())
				{
					queue[at]->forceActiveFocus(Qt::TabFocusReason);
					Settle(20);
					if(queue[at] && Focus() == queue[at])
						return true;
				}
				QList<Qt::Key> keys;
				for(int i = at; routes[i].first >= 0; i = routes[i].first)
					keys.prepend(routes[i].second);
				for(const int pause : {20, 200})
				{
					if(!queue[0] || !queue[at])
						return false;
					queue[0]->forceActiveFocus(Qt::TabFocusReason);
					Settle(pause);
					for(const Qt::Key key : std::as_const(keys))
					{
						Press(key);
						Settle(pause);
					}
					if(queue[at] && Focus() == queue[at])
						return true;
				}
				return false;
			};
			out << "START " << Describe(queue.first()) << "\n";
			const auto sweep = [&] {
				for(int i = 0; i < queue.size() && i < 400; i++)
				{
					const QPointer<QQuickItem> from = queue[i];
					for(const auto &[name, key] : directions)
					{
						if(!bring(i))
							break;
						for(QQuickItem *stop : Stops())
							seen.insert(stop);
						const QString before = Describe(from);
						Press(key);
						Settle(20);
						QQuickItem *to = Focus();
						if(to == from)
							continue;
						out << "  " << before << " --" << name << "--> " << Describe(to) << "\n";
						if(to && reached.contains(to))
							continue;
						// Scrolling may still be bringing it into view
						Settle(350);
						to = Focus();
						if(const QString problem = FocusProblem(); !problem.isEmpty())
						{
							report(name + QString(" from ") + before + ": " + problem + ": " + Describe(to));
							continue;
						}
						if(!reached.contains(to))
						{
							reached.insert(to);
							reached_count++;
							queue.append(to);
							routes.append({i, key});
						}
					}
				}
			};
			sweep();
			// Walking changes choices, which can show controls where it has already been
			if(std::any_of(seen.items.begin(), seen.items.end(), [&](const QPointer<QQuickItem> &stop) { return stop && !reached.contains(stop); }))
				sweep();
			// Only those that still exist can be looked at
			for(QQuickItem *stop : AllItems())
			{
				if(!seen.contains(stop))
					continue;
				// A control's own parts, such as a combo box's text, come with it
				bool part = false;
				for(QQuickItem *parent = stop; parent; parent = parent->parentItem())
					part = part || reached.contains(parent);
				if(!part)
					report("can't be reached: " + Describe(stop));
			}
			bring(0);
			out << "REACHED " << reached_count << " controls, " << problems << " problems\n";
			return problems;
		}

		QQuickItem *root = nullptr;
		QSize size;
		// What the screens are laid out in
		QSize inner;
		RenderControl control;
		QQuickWindow window;

	private:
		std::unique_ptr<QRhiTexture> texture;
		std::unique_ptr<QRhiRenderBuffer> depth;
		std::unique_ptr<QRhiTextureRenderTarget> target;
		std::unique_ptr<QRhiRenderPassDescriptor> pass;
};

int main(int argc, char **argv)
{
	// Qt keeps --session and what follows it for itself, so read them before it does
	QStringList arguments;
	for(int i = 0; i < argc; i++)
		arguments << QString::fromLocal8Bit(argv[i]);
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
	QSGRendererInterface::GraphicsApi graphics = QSGRendererInterface::Metal;
#if QT_VERSION < QT_VERSION_CHECK(6, 10, 0)
	// This Qt's Metal crashes on a window of the offscreen platform. Only OpenGL's menu and dialogs have
	// one, so these are driven without being drawn
	if(arguments.contains("--opengl"))
		graphics = QSGRendererInterface::Null;
#endif
	QQuickWindow::setGraphicsApi(graphics);
#endif

	QCommandLineParser parser;
	parser.setApplicationDescription("Drives the app's screens with controller keys. Steps run in order:\n"
		"  <key>            up down left right cross circle square triangle l1 r1 options l3 r3 streammenu\n"
		"  <key>*<n>        the key n times\n"
		"  hold:<key>       holds the key for a second, which repeats directions, l1 and r1\n"
		"  open:<function>  calls a function of Main.qml, such as open:showSettingsDialog\n"
		"  emit:<signal>    emits a signal of the backend; texts it takes follow as emit:<signal>|<text>|<text>\n"
		"  set:<name>=<v>   changes one of the app's settings\n"
		"  pad:<id>,<name>  maps this controller instead, such as pad:0x045e:0x02fd,Xbox\n"
		"  key:<key>        presses a key on a keyboard, such as key:G or key:Escape\n"
		"  press:<input>    presses a button of it by its number, such as press:b4, and lets go\n"
		"  hold:<input>     presses it and keeps it down, when it isn't one of the keys above\n"
		"  click:<x>,<y>    clicks there with the mouse\n"
		"  wheel:<x>,<y>,<n> turns the mouse wheel there n steps down, or up when n is negative\n"
		"  wait:<ms>        lets time pass\n"
		"  pace:<ms>        how long each key after this is given, to press one while something still moves; 350 at first\n"
		"  state            says who holds the input, where the focus is and what was called\n"
		"  bg:<colour>      puts a colour where the stream's picture is, such as bg:white\n"
		"  shot:<file>      saves a picture\n"
		"  audit            walks every direction from every control and lists what can't be reached\n"
		"  focus:<text>     fails unless the focused control's description contains the text and nothing is drawn over it\n"
		"  shows:<text>     fails unless this text is somewhere on the screen\n"
		"  hides:<text>     fails if it is\n"
		"  sees:<text>      fails unless this text is on the screen and not cut off by what scrolls it\n"
		"  apart:<t>|<t>    fails unless these texts are on the screen and what they are written on doesn't overlap\n"
		"  fits             fails if a text goes past the side of the window or of its card\n"
		"  unfocused        fails unless no control has the focus, as while the game has the input\n"
		"  grabs:<n>        fails unless the app holds the input n times; 0 gives it to the game\n"
		"  session:<n>=<v>  changes a value of the stream\n"
		"  end[:<t>|<x>]    ends the stream, with a title and text as a failure\n"
		"  setting:<n>=<v>  fails unless the setting is saved as this\n"
		"  started:<n>=<v>  fails unless the last stream that was started again used this setting\n"
		"  keyboard:<text>  opens the console's keyboard during a stream\n"
		"  window:<n>=<v>   changes a value of the window, such as window:videoMode=2\n"
		"  called:<name>    fails unless a screen called this function of the backend\n"
		"  uncalled:<call> fails if it was\n"
		"  type:<text>      types into the focused field, once Cross has opened it\n"
		"  release:<key>    a key of the keyboard is only let go, as one pressed before a dialog opened\n"
		"  quick:<key>*<n>  the key held down, as fast as a controller repeats it\n"
		"  is:<expression>  fails unless this is true in Main.qml, such as is:!confirmDialog.visible\n"
		"  js:<expression>  runs this in Main.qml and says what comes of it\n"
		"  where            says where the focus is\n"
		"  calls            says what was called since it was last asked");
	parser.addHelpOption();
	QCommandLineOption size_option("size", "The window's size", "WxH", "1280x800");
	QCommandLineOption empty_option("empty", "Without consoles, controllers and invitations");
	QCommandLineOption session_option("session", "While a stream runs");
	QCommandLineOption connecting_option("connecting", "While a stream starts and has no picture yet");
	QCommandLineOption opengl_option("opengl", "With the OpenGL renderer, which draws the stream's menu and dialogs in windows of their own");
	QCommandLineOption first_option("first-run", "With the questions a new user is asked");
	QCommandLineOption load_option("load-all", "Loads every screen and control on its own, without showing it, and does no steps");
	QCommandLineOption quiet_option("quiet", "Says only what is wrong");
	QCommandLineOption catalogue_option("catalogue", "With the texts of this .qm file", "file");
	QCommandLineOption long_option("long-texts", "With every text a third longer, as other languages have them");
	parser.addOptions({load_option, long_option, catalogue_option, size_option, empty_option, session_option, connecting_option, opengl_option, first_option, quiet_option});
	parser.addPositionalArgument("steps", "What to do", "[steps...]");
	parser.process(arguments);

	QTranslator translator;
	if(parser.isSet(catalogue_option))
	{
		if(!translator.load(parser.value(catalogue_option)))
			return 2;
		QCoreApplication::installTranslator(&translator);
	}

	LongTexts long_texts;
	if(parser.isSet(long_option))
		QCoreApplication::installTranslator(&long_texts);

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
	qmlRegisterUncreatableType<MockPlayers>(uri, 1, 0, "ChiakiPlayers", {});
	qmlRegisterUncreatableType<MockQrSignIn>(uri, 1, 0, "ChiakiQrSignIn", {});
	qmlRegisterSingletonType(QUrl(QStringLiteral("qrc:/Theme.qml")), uri, 1, 0, "Theme");

	int failures = 0;
	// Needs no graphics. Finds what one version of Qt accepts and another doesn't, also where no path leads
	if(parser.isSet(load_option))
	{
		int files = 0;
		for(QDirIterator it(":/", {"*.qml"}, QDir::Files, QDirIterator::Subdirectories); it.hasNext();)
		{
			const QString path = it.next();
			if(path.startsWith(":/qt-project.org/"))
				continue;
			// A new engine each time, as what has been loaded before can hide that two files need each other
			LocalPicturesFactory pictures;
			QQmlEngine engine;
			engine.setNetworkAccessManagerFactory(&pictures);
			QQmlComponent component(&engine, QUrl("qrc" + path));
			files++;
			if(!component.isReady())
			{
				out << "FAIL " << path << " " << component.errorString() << "\n";
				failures++;
			}
		}
		for(const QString &problem : std::as_const(qml_problems))
			out << "FAIL " << problem << "\n";
		out << files << " files loaded, " << failures << " failed\n";
		return files == 0 || failures || !qml_problems.isEmpty();
	}
	{
		LocalPicturesFactory pictures;
		QQmlEngine engine;
		engine.setNetworkAccessManagerFactory(&pictures);
		engine.addImageProvider(QStringLiteral("svg"), new QmlSvgProvider);
		engine.addImageProvider(QStringLiteral("qr"), new QmlQrProvider);
		if(!parser.isSet(empty_option))
			backend.Populate();
		if(parser.isSet(opengl_option))
			backend.window.renderer = 1;
		Harness harness(QSize(size.value(0).toInt(), size.value(1).toInt()));
		if(parser.isSet(opengl_option))
		{
			backend.window.setGeometry(0, 0, harness.size.width(), harness.size.height());
			backend.window.show();
			harness.control.shown = &backend.window;
		}
		if(!harness.Load(engine))
			return harness.broken ? 1 : no_graphics;
		if(parser.isSet(connecting_option))
			backend.window.loading_done = false;
		if(parser.isSet(session_option))
		{
			// The app's screens are up before a stream starts
			backend.StartSession(!parser.isSet(connecting_option));
			harness.Settle(600);
		}
		const auto fail = [&](const QString &text) { out << "FAIL " << text << "\n"; failures++; };
		// An option that does nothing would let every step after it pass for the wrong reason
		const auto shows = [&](const char *type) {
			for(const QQuickItem *item : harness.AllItems())
				if(item->isVisible() && QByteArray(item->metaObject()->className()).startsWith(type))
					return true;
			return false;
		};
		if(parser.isSet(session_option) && !shows("StreamView"))
			fail("--session shows no stream");
		if(parser.isSet(connecting_option) && (!parser.isSet(session_option) || !backend.session || backend.session->property("connected").toBool()))
			fail("--connecting changes nothing without --session");
		if(parser.isSet(opengl_option) && !parser.isSet(session_option))
			fail("--opengl changes nothing without --session");
		if(parser.isSet(first_option) && !shows("QQuickOverlay"))
			fail("--first-run asks nothing");
		const bool quiet = parser.isSet(quiet_option);
		// How long a key is given, in ms
		int pace = 350;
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
				const QStringList parts = value.split('|');
				const QByteArray signal = parts[0].toLatin1();
				const bool sent = parts.size() == 3 ? QMetaObject::invokeMethod(&backend, signal.constData(), Q_ARG(QString, parts[1]), Q_ARG(QString, parts[2]))
					: parts.size() == 2 ? QMetaObject::invokeMethod(&backend, signal.constData(), Q_ARG(QString, parts[1]))
					: QMetaObject::invokeMethod(&backend, signal.constData());
				if(!sent)
					fail("no signal " + value);
				harness.Settle(500);
			}
			else if(name == "set")
			{
				if(!qml_settings.setProperty(value.section('=', 0, 0).toLatin1().constData(), value.section('=', 1)))
					fail("no setting " + value);
				harness.Settle(50);
			}
			else if(name == "pace")
				pace = value.toInt();
			else if(name == "state")
				out << "state grabs=" << backend.window.input_grabs << " focus=" << harness.Describe(harness.Focus()) << " calls=" << backend.calls.join(' ') << "\n";
			else if(name == "bg")
			{
				QQmlComponent component(&engine);
				component.setData("import QtQuick\nRectangle { z: -100 }", {});
				auto *background = qobject_cast<QQuickItem *>(component.create());
				background->setProperty("color", QColor(value));
				background->setParentItem(harness.window.contentItem());
				background->setSize(harness.size);
				harness.Settle(50);
			}
			else if(name == "hold" && std::any_of(std::begin(key_names), std::end(key_names), [&](const KeyName &k) { return value == QLatin1String(k.name); }))
			{
				// As QmlController does in the second a button is down
				const KeyName *key = std::find_if(std::begin(key_names), std::end(key_names), [&](const KeyName &k) { return value == QLatin1String(k.name); });
				harness.Send(value, 250);
				for(int i = 0; i < 10 && KeyRepeats(key->key); i++)
					harness.Send(value, 80);
			}
			else if(name == "type")
			{
				for(const QChar character : value)
				{
					QKeyEvent press(QEvent::KeyPress, 0, Qt::NoModifier, character);
					QCoreApplication::sendEvent(harness.Front(), &press);
				}
				harness.Settle(50);
			}
			else if(name == "key")
			{
				harness.Press(QKeySequence(value)[0].key(), Qt::NoModifier, 0);
				harness.Settle(350);
			}
			else if(name == "release")
			{
				// A key of a real keyboard that was pressed before what now has the focus
				QKeyEvent release(QEvent::KeyRelease, QKeySequence(value)[0].key(), Qt::NoModifier, 0, 0, 0);
				QCoreApplication::sendEvent(harness.Front(), &release);
				harness.Settle(200);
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
			else if(name == "wheel")
				harness.Wheel({value.section(',', 0, 0).toDouble(), value.section(',', 1, 1).toDouble()}, value.section(',', 2).toInt());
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
				if(!harness.Describe(harness.Focus()).contains(value))
					fail("the focus is on " + harness.Describe(harness.Focus()) + ", not " + value);
				else if(const QQuickItem *over = harness.Covering())
					fail("something covers " + harness.Describe(harness.Focus()) + ": " + harness.Describe(over));
			}
			else if(name == "apart")
			{
				QList<std::pair<QString, QRectF>> places;
				for(const QString &text : value.split('|'))
				{
					const auto items = harness.AllItems();
					const auto item = std::find_if(items.cbegin(), items.cend(), [&](const QQuickItem *item) {
						return item->isVisible() && Harness::Opacity(item) >= 0.05 && item->inherits("QQuickText") && item->property("text").toString().contains(text);
					});
					if(item == items.cend())
					{
						fail(text + " isn't on the screen");
						continue;
					}
					const QRectF place = harness.Panel(*item);
					for(const auto &[other, there] : places)
						if(place.intersects(there))
							fail(text + " and " + other + " lie over each other");
					places.append({text, place});
				}
			}
			else if(name == "shows" || name == "hides" || name == "sees")
			{
				QString found;
				for(const QQuickItem *item : harness.AllItems())
				{
					if(!item->isVisible() || Harness::Opacity(item) < 0.05 || (name == "sees" && !harness.Sees(item)))
						continue;
					// A password field shows only dots
					const bool secret = item->property("echoMode").toInt() != 0;
					for(const char *property : {"text", "displayText"})
						if(const QString text = item->property(property).toString(); (!secret || qstrcmp(property, "text") != 0) && text.contains(value))
							found = text;
				}
				if(name != "hides" && found.isEmpty())
					fail("nothing " + name + " " + value);
				else if(name == "hides" && !found.isEmpty())
					fail("this shows " + value + ": " + found);
			}
			else if(name == "fits")
				for(const QString &wide : harness.TooWide())
					fail("this is wider than its place: " + wide);
			else if(name == "unfocused")
			{
				if(harness.FocusProblem().isEmpty())
					fail("the focus is still on " + harness.Describe(harness.Focus()));
			}
			else if(name == "grabs")
			{
				// While nothing holds the input it goes to the game
				if(backend.window.input_grabs != value.toInt())
					fail("the input is held " + QString::number(backend.window.input_grabs) + " times, not " + value);
			}
			else if(name == "session")
			{
				QObject *session = backend.session;
				if(!session || !session->setProperty(value.section('=', 0, 0).toLatin1().constData(), value.section('=', 1)))
					fail("no session value " + value);
				harness.Settle(400);
			}
			else if(name == "end")
			{
				// The stream ends by itself; with end:<title>|<text> it failed
				backend.EndSession(value.section('|', 0, 0), value.section('|', 1));
				harness.Settle(500);
			}
			else if(name == "setting")
			{
				const QString now = qml_settings.property(value.section('=', 0, 0).toLatin1().constData()).toString();
				if(now != value.section('=', 1))
					fail("the setting is " + now + ", not " + value);
			}
			else if(name == "started")
			{
				const QString with = backend.started_with.value(value.section('=', 0, 0)).toString();
				if(with != value.section('=', 1))
					fail("the stream started with " + with + ", not " + value);
			}
			else if(name == "keyboard")
			{
				// The console asks for text
				if(backend.session)
					emit backend.session->consoleKeyboardOpened(value);
				harness.Settle(400);
			}
			else if(name == "window")
			{
				if(!backend.window.setProperty(value.section('=', 0, 0).toLatin1().constData(), value.section('=', 1)))
					fail("no window value " + value);
				harness.Settle(400);
			}
			else if(name == "called")
			{
				if(!backend.calls.contains(value))
					fail("nothing called " + value + ", only " + backend.calls.join(' '));
			}
			else if(name == "uncalled")
			{
				if(backend.calls.contains(value))
					fail("this was called: " + value);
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
				out << "AT " << harness.Describe(harness.Focus()) << " " << harness.FocusProblem() << "\n";
			else if(name == "calls")
				out << "CALLS " << std::exchange(backend.calls, {}).join(' ') << "\n";
			else
			{
				const int times = std::max(1, step.section('*', 1).toInt());
				for(int i = 0; i < times; i++)
				{
					// The app's window takes this key before any screen sees it
					if(step.section('*', 0, 0) == "streammenu")
						emit backend.window.menuRequested();
					if(!harness.Send(step.section('*', 0, 0), pace))
					{
						fail("no step " + step);
						break;
					}
					if(!quiet)
						out << step.section('*', 0, 0) << " -> " << harness.Describe(harness.Focus()) << "\n";
					if(const QString problem = harness.FocusProblem(); !problem.isEmpty() && !quiet && !(backend.session && !backend.window.input_grabs))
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
