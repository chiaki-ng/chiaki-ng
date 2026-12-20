#ifndef MAC_WAKE_SLEEP_H
#define MAC_WAKE_SLEEP_H

#include "qmlbackend.h"
#include <QObject>
#include <QTimer>
#include <IOKit/pwr_mgt/IOPMLib.h>

class MacWakeSleep : public QObject
{
	Q_OBJECT

public:
    MacWakeSleep(QmlBackend *backend);
    ~MacWakeSleep();
    void simulateUserActivity();
    void awake();
    // Ends the stream and lets the Mac sleep once that is done
    void aboutToSleep(long notification);
    QmlBackend *getBackend();
    io_connect_t getRootPort();

signals:
    void wokeUp();

private:
    void allowSleep();

    // The sleep the system waits for our answer to, or 0
    long                   pending_sleep = 0;
    QTimer                 sleep_timeout;
    IONotificationPortRef  notifyPortRef = {};
    io_object_t            notifierObject = {};
    io_connect_t           root_port = {};
    QmlBackend             *backend = {};
};

#endif