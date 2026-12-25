#include "windowsWakeSleep.h"
#include "qmlmainwindow.h"
extern "C" {
#include <powrprof.h>
}
#pragma comment(lib, "powrprof.lib")

static ULONG MySleepCallBack(PVOID windowsWakeSleep, ULONG messageType, PVOID Setting)
{
    
    WindowsWakeSleep *windows_wake_sleep = reinterpret_cast<WindowsWakeSleep *>(windowsWakeSleep);
    switch (messageType)
    {
        case PBT_APMSUSPEND:
            /* System is suspending
                Perform needed actions before system goes to sleep
            */
            windows_wake_sleep->aboutToSleep();
            break;

        case PBT_APMRESUMESUSPEND:

            /* System is resuming from suspend
                Perform needed action after waking up
            */
            windows_wake_sleep->awake();
            break;

        case PBT_APMRESUMEAUTOMATIC:

            /* System is resuming automatically (i.e., scheduled wake-up)
                Perform needed action after waking up
            */
            windows_wake_sleep->awake();
            break; 

        default:

            break;
    }
    return 0;
}

WindowsWakeSleep::WindowsWakeSleep(QObject *parent)
    : QObject(parent)
{
#ifndef DEVICE_NOTIFY_CALLBACK
#define DEVICE_NOTIFY_CALLBACK 2
#endif
#ifndef DEVICE_NOTIFY_CALLBACK_ROUTINE
    typedef
    ULONG
    CALLBACK
    DEVICE_NOTIFY_CALLBACK_ROUTINE (
        _In_opt_ PVOID Context,
        _In_ ULONG Type,
        _In_ PVOID Setting
        );
    typedef DEVICE_NOTIFY_CALLBACK_ROUTINE* PDEVICE_NOTIFY_CALLBACK_ROUTINE;
#endif
#ifndef _DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS
    typedef struct _DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS {
        PDEVICE_NOTIFY_CALLBACK_ROUTINE Callback;
        PVOID Context;
    } DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS, *PDEVICE_NOTIFY_SUBSCRIBE_PARAMETERS;
#endif
    static DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS sleepCallback = {
        MySleepCallBack,
        NULL
    };
    // Every time, as only the first one would get into what is static
    sleepCallback.Context = this;
    // register to receive system sleep notifications
    hPowerNotify = RegisterSuspendResumeNotification(&sleepCallback, DEVICE_NOTIFY_CALLBACK);
    if (hPowerNotify == NULL)
    {
        qCCritical(chiakiGui) << "Failed to register for system sleep notifications with error:" << GetLastError();
    }
}

WindowsWakeSleep::~WindowsWakeSleep()
{
    // unregister for system sleep notifications
    if (hPowerNotify != NULL)
        UnregisterSuspendResumeNotification(hPowerNotify);
}

void WindowsWakeSleep::readyToSleep()
{
    ready.release();
}

void WindowsWakeSleep::simulateUserActivity()
{
    // Without ES_CONTINUOUS this only starts the display and sleep timers again, so the computer still sleeps once
    // nobody has used the controller, keyboard or mouse for as long as its settings say
    if(SetThreadExecutionState(ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED) == 0)
        qCWarning(chiakiGui) << "Failed telling Windows about controller input";
}

void WindowsWakeSleep::awake()
{
    emit wokeUp();
}

void WindowsWakeSleep::aboutToSleep()
{
    while(ready.tryAcquire()) {}
    emit sleeping();
    // Windows suspends once this returns, and waits about two seconds at most. The session ends on
    // the main thread, so only another one may wait for it.
    if(QThread::currentThread() != thread())
        ready.tryAcquire(1, 1500);
}