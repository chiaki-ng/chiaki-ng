#pragma once

#include <QObject>
#include <QSemaphore>
#include <QThread>
#include <windows.h>

class WindowsWakeSleep : public QObject
{
	Q_OBJECT

public:
    WindowsWakeSleep(QObject *parent = nullptr);
    ~WindowsWakeSleep();
    void awake();
    void aboutToSleep();
    // The session has said goodbye, so the computer may suspend
    void readyToSleep();
    // Controller input, which Windows doesn't count as someone using the computer
    void simulateUserActivity();

signals:
    void wokeUp();
    void sleeping();

private:
    HPOWERNOTIFY hPowerNotify = {};
    QSemaphore ready;
};