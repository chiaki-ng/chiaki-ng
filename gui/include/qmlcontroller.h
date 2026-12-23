#pragma once

#include "controllermanager.h"

class QTimer;

// Marks the keys a controller sends, as a key capture has to tell them from a keyboard's
static constexpr quint32 controller_scan_code = 0x7fff0000;

class QmlController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool dualSense READ isDualSense CONSTANT)
    Q_PROPERTY(bool handheld READ isHandheld CONSTANT)
    Q_PROPERTY(bool steamVirtual READ isSteamVirtual CONSTANT)
    Q_PROPERTY(bool dualSenseEdge READ isDualSenseEdge CONSTANT)
    Q_PROPERTY(bool playStation READ isPS CONSTANT)
    Q_PROPERTY(QString vidpid READ GetVIDPID CONSTANT)
    Q_PROPERTY(QString name READ name CONSTANT)

public:
    QmlController(Controller *controller, uint32_t shortcut, QObject *target, QObject *parent = nullptr);
    ~QmlController();

    bool isDualSense() const;
    bool isHandheld() const;
    bool isSteamVirtual() const;
    bool isDualSenseEdge() const;
    bool isPS() const;
    QString name() const;
    Q_INVOKABLE void testRumble(int percent);
    void setEscapeShortcut(uint32_t shortcut) { escape_shortcut = shortcut; };
    // While its buttons are being mapped they aren't for the screen
    void setMuted(bool m) { muted = m; }
    // Another player's in a stream, so the menus and their shortcut aren't for it
    void setNavigates(bool n) { navigates = n; }
    QString GetGUID() const;
    QString GetVIDPID() const;
    Controller *GetController() const { return controller; }

private:
    void sendKey(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier);

    QObject *target = {};
    uint32_t escape_shortcut = 0;
    uint32_t old_buttons = 0;
    Controller *controller = {};
    QTimer *repeat_timer = {};
    int repeat_running = 0;
    bool muted = false;
    bool navigates = true;
    Qt::Key pressed_key = Qt::Key_unknown;
};
