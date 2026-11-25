// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <legiongo.h>
#include <legiongo_protocol.h>

#include <windows.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <setupapi.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace
{
constexpr USHORT LenovoVendorId = 0x17ef;
constexpr DWORD ReadTimeoutMs = 1000;
constexpr DWORD WriteTimeoutMs = 250;
constexpr DWORD ReconnectDelayMs = 1000;
constexpr auto MissingMotionTimeout = std::chrono::seconds(3);

class UniqueHandle
{
    HANDLE handle_;

public:
    explicit UniqueHandle(HANDLE handle = INVALID_HANDLE_VALUE) : handle_(handle) {}
    UniqueHandle(UniqueHandle &&other) noexcept : handle_(other.handle_)
    {
        other.handle_ = INVALID_HANDLE_VALUE;
    }

    ~UniqueHandle()
    {
        if(handle_ && handle_ != INVALID_HANDLE_VALUE)
            CloseHandle(handle_);
    }

    UniqueHandle(const UniqueHandle &) = delete;
    UniqueHandle &operator=(const UniqueHandle &) = delete;

    HANDLE get() const { return handle_; }
    bool valid() const { return handle_ && handle_ != INVALID_HANDLE_VALUE; }
};

struct HidDevice
{
    UniqueHandle handle;
    UniqueHandle read_event;
    USHORT input_report_length;
    USHORT output_report_length;

    HidDevice(UniqueHandle &&device, USHORT input_length, USHORT output_length)
        : handle(std::move(device)),
          read_event(CreateEventW(nullptr, TRUE, FALSE, nullptr)),
          input_report_length(input_length),
          output_report_length(output_length)
    {}

    bool valid() const { return handle.valid() && read_event.valid(); }
};

enum class ReadResult
{
    Success,
    Timeout,
    Stopped,
    Error
};

bool is_supported_product(USHORT product_id)
{
    switch(product_id)
    {
        case 0x6182:
        case 0x6183:
        case 0x6184:
        case 0x6185:
        case 0x61eb:
        case 0x61ec:
        case 0x61ed:
        case 0x61ee:
            return true;
        default:
            return false;
    }
}

bool has_legion_usage(HANDLE device, const HIDD_ATTRIBUTES &attributes,
                      USHORT &input_length, USHORT &output_length)
{
    PHIDP_PREPARSED_DATA preparsed_data = nullptr;
    if(!HidD_GetPreparsedData(device, &preparsed_data))
        return false;

    HIDP_CAPS caps = {};
    NTSTATUS status = HidP_GetCaps(preparsed_data, &caps);
    HidD_FreePreparsedData(preparsed_data);

    if(status != HIDP_STATUS_SUCCESS ||
       attributes.VendorID != LenovoVendorId ||
       !is_supported_product(attributes.ProductID) ||
       caps.UsagePage != 0xffa0 ||
       caps.Usage != 0x0001 ||
       caps.InputReportByteLength < 60 ||
       caps.OutputReportByteLength < 7)
        return false;

    input_length = caps.InputReportByteLength;
    output_length = caps.OutputReportByteLength;
    return true;
}

std::unique_ptr<HidDevice> open_legion_device()
{
    GUID hid_guid;
    HidD_GetHidGuid(&hid_guid);

    HDEVINFO device_info = SetupDiGetClassDevsW(
        &hid_guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if(device_info == INVALID_HANDLE_VALUE)
        return nullptr;

    std::unique_ptr<HidDevice> result;
    for(DWORD index = 0; !result; ++index)
    {
        SP_DEVICE_INTERFACE_DATA interface_data = {};
        interface_data.cbSize = sizeof(interface_data);
        if(!SetupDiEnumDeviceInterfaces(device_info, nullptr, &hid_guid, index,
                                        &interface_data))
            break;

        DWORD required_size = 0;
        SetupDiGetDeviceInterfaceDetailW(device_info, &interface_data, nullptr, 0,
                                         &required_size, nullptr);
        if(required_size < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))
            continue;

        std::vector<BYTE> detail_storage(required_size);
        auto *detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(
            detail_storage.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if(!SetupDiGetDeviceInterfaceDetailW(device_info, &interface_data, detail,
                                             required_size, nullptr, nullptr))
            continue;

        HANDLE raw_handle = CreateFileW(
            detail->DevicePath, GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
            FILE_FLAG_OVERLAPPED, nullptr);
        if(raw_handle == INVALID_HANDLE_VALUE)
            continue;
        UniqueHandle handle(raw_handle);

        HIDD_ATTRIBUTES attributes = {};
        attributes.Size = sizeof(attributes);
        USHORT input_length = 0;
        USHORT output_length = 0;
        bool matches = HidD_GetAttributes(handle.get(), &attributes) &&
                       has_legion_usage(handle.get(), attributes, input_length, output_length);
        if(matches)
        {
            std::unique_ptr<HidDevice> candidate(new HidDevice(
                std::move(handle), input_length, output_length));
            if(candidate->valid())
            {
                result = std::move(candidate);
            }
            continue;
        }
    }

    SetupDiDestroyDeviceInfoList(device_info);
    return result;
}

bool write_report(HANDLE device, HANDLE stop_event,
                  const std::vector<BYTE> &report)
{
    UniqueHandle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if(!event.valid())
        return false;

    OVERLAPPED overlapped = {};
    overlapped.hEvent = event.get();
    DWORD written = 0;
    BOOL completed = WriteFile(device, report.data(),
                               static_cast<DWORD>(report.size()), &written,
                               &overlapped);
    if(!completed && GetLastError() != ERROR_IO_PENDING)
        return false;

    if(!completed)
    {
        DWORD wait_result;
        if(stop_event)
        {
            HANDLE waits[] = {stop_event, event.get()};
            wait_result = WaitForMultipleObjects(2, waits, FALSE, WriteTimeoutMs);
            if(wait_result != WAIT_OBJECT_0 + 1)
            {
                CancelIoEx(device, &overlapped);
                WaitForSingleObject(event.get(), INFINITE);
                return false;
            }
        }
        else
        {
            wait_result = WaitForSingleObject(event.get(), WriteTimeoutMs);
            if(wait_result != WAIT_OBJECT_0)
            {
                CancelIoEx(device, &overlapped);
                WaitForSingleObject(event.get(), INFINITE);
                return false;
            }
        }
        if(!GetOverlappedResult(device, &overlapped, &written, FALSE))
            return false;
    }

    return written == report.size();
}

bool send_command(HidDevice &device, HANDLE stop_event,
                  const BYTE *command, std::size_t command_size)
{
    if(command_size > device.output_report_length)
        return false;

    std::vector<BYTE> report(device.output_report_length, 0);
    std::memcpy(report.data(), command, command_size);
    return write_report(device.handle.get(), stop_event, report);
}

bool enable_motion(HidDevice &device, HANDLE stop_event)
{
    constexpr BYTE left_enable[] = {0x05, 0x06, 0x6a, 0x02, 0x03, 0x01, 0x01};
    constexpr BYTE left_high_quality[] = {0x05, 0x06, 0x6a, 0x07, 0x03, 0x02, 0x01};
    constexpr BYTE right_enable[] = {0x05, 0x06, 0x6a, 0x02, 0x04, 0x01, 0x01};
    constexpr BYTE right_high_quality[] = {0x05, 0x06, 0x6a, 0x07, 0x04, 0x02, 0x01};

    return send_command(device, stop_event, left_enable, sizeof(left_enable)) &&
           send_command(device, stop_event, left_high_quality, sizeof(left_high_quality)) &&
           send_command(device, stop_event, right_enable, sizeof(right_enable)) &&
           send_command(device, stop_event, right_high_quality, sizeof(right_high_quality));
}

void disable_high_quality(HidDevice &device)
{
    constexpr BYTE left_disable[] = {0x05, 0x06, 0x6a, 0x07, 0x03, 0x01, 0x01};
    constexpr BYTE right_disable[] = {0x05, 0x06, 0x6a, 0x07, 0x04, 0x01, 0x01};
    bool left_disabled = send_command(
        device, nullptr, left_disable, sizeof(left_disable));
    bool right_disabled = send_command(
        device, nullptr, right_disable, sizeof(right_disable));
    if(!left_disabled || !right_disabled)
        std::fprintf(stderr, "legiongo: failed to disable high-quality IMU reports\n");
}

ReadResult read_report(HidDevice &device, HANDLE stop_event,
                       std::vector<BYTE> &report, DWORD &bytes_read)
{
    ResetEvent(device.read_event.get());
    OVERLAPPED overlapped = {};
    overlapped.hEvent = device.read_event.get();
    bytes_read = 0;

    BOOL completed = ReadFile(device.handle.get(), report.data(),
                              device.input_report_length, &bytes_read,
                              &overlapped);
    if(!completed && GetLastError() != ERROR_IO_PENDING)
        return ReadResult::Error;
    if(completed)
        return ReadResult::Success;

    HANDLE waits[] = {stop_event, device.read_event.get()};
    DWORD wait_result = WaitForMultipleObjects(2, waits, FALSE, ReadTimeoutMs);
    if(wait_result == WAIT_OBJECT_0)
    {
        CancelIoEx(device.handle.get(), &overlapped);
        WaitForSingleObject(device.read_event.get(), INFINITE);
        return ReadResult::Stopped;
    }
    if(wait_result == WAIT_TIMEOUT)
    {
        CancelIoEx(device.handle.get(), &overlapped);
        WaitForSingleObject(device.read_event.get(), INFINITE);
        return ReadResult::Timeout;
    }
    if(wait_result != WAIT_OBJECT_0 + 1)
        return ReadResult::Error;

    if(!GetOverlappedResult(device.handle.get(), &overlapped, &bytes_read, FALSE))
        return ReadResult::Error;
    return ReadResult::Success;
}

uint64_t get_monotonic_timestamp_us()
{
    LARGE_INTEGER frequency = {}, counter = {};
    if(!QueryPerformanceFrequency(&frequency) ||
       !QueryPerformanceCounter(&counter) || frequency.QuadPart <= 0)
        return GetTickCount64() * 1000;
    return static_cast<uint64_t>(
        static_cast<double>(counter.QuadPart) * 1000000.0 /
        static_cast<double>(frequency.QuadPart));
}
} // namespace

struct legiongo_t
{
    std::thread worker;
    std::atomic<bool> stop_requested;
    UniqueHandle stop_event;
    std::mutex event_mutex;
    LegionGoEvent latest_event;
    bool event_pending;

    legiongo_t()
        : stop_requested(false),
          stop_event(CreateEventW(nullptr, TRUE, FALSE, nullptr)),
          event_pending(false)
    {}
};

static void publish_event(LegionGo *legiongo, const LegionGoEvent &event)
{
    std::lock_guard<std::mutex> lock(legiongo->event_mutex);
    legiongo->latest_event = event;
    legiongo->event_pending = true;
}

static void publish_connection(LegionGo *legiongo, bool connected)
{
    LegionGoEvent event = {};
    event.type = LEGIONGO_EVENT_CONNECTION;
    event.connected = connected;
    publish_event(legiongo, event);
}

static void legiongo_worker(LegionGo *legiongo)
{
    try
    {
        bool connected = false;
        bool connection_status_published = false;
        bool warned_no_reports = false;
        while(!legiongo->stop_requested.load())
        {
            auto device = open_legion_device();
            if(!device)
            {
                if(!connection_status_published)
                {
                    publish_connection(legiongo, false);
                    connection_status_published = true;
                }
                WaitForSingleObject(legiongo->stop_event.get(), ReconnectDelayMs);
                continue;
            }

            if(!enable_motion(*device, legiongo->stop_event.get()))
            {
                disable_high_quality(*device);
                if(!warned_no_reports)
                {
                    std::fprintf(stderr, "legiongo: failed to enable controller IMU reports\n");
                    warned_no_reports = true;
                }
                if(connected || !connection_status_published)
                    publish_connection(legiongo, false);
                connected = false;
                connection_status_published = true;
                WaitForSingleObject(legiongo->stop_event.get(), ReconnectDelayMs);
                continue;
            }

            std::vector<BYTE> report(device->input_report_length, 0);
            auto last_motion = std::chrono::steady_clock::now();
            bool reported_motion = false;
            while(!legiongo->stop_requested.load())
            {
                DWORD bytes_read = 0;
                ReadResult result = read_report(*device, legiongo->stop_event.get(),
                                                report, bytes_read);
                if(result == ReadResult::Stopped)
                    break;
                if(result == ReadResult::Timeout)
                {
                    if(std::chrono::steady_clock::now() - last_motion >
                       MissingMotionTimeout)
                        break;
                    continue;
                }
                if(result != ReadResult::Success)
                    break;
                if(bytes_read < report.size())
                    continue;

                LegionGoProtocolMotion motion = {};
                if(!legiongo_protocol_decode(report.data(), report.size(), &motion))
                {
                    if(std::chrono::steady_clock::now() - last_motion >
                       MissingMotionTimeout)
                        break;
                    continue;
                }

                last_motion = std::chrono::steady_clock::now();
                if(!connected)
                {
                    publish_connection(legiongo, true);
                    connected = true;
                    connection_status_published = true;
                    warned_no_reports = false;
                }
                reported_motion = true;

                LegionGoEvent event = {};
                event.type = LEGIONGO_EVENT_MOTION;
                event.motion.accel_x = motion.accel_x;
                event.motion.accel_y = motion.accel_y;
                event.motion.accel_z = motion.accel_z;
                event.motion.gyro_x = motion.gyro_x;
                event.motion.gyro_y = motion.gyro_y;
                event.motion.gyro_z = motion.gyro_z;
                event.motion.timestamp_us = get_monotonic_timestamp_us();
                publish_event(legiongo, event);
            }

            disable_high_quality(*device);
            if(legiongo->stop_requested.load())
                break;
            if(reported_motion)
                std::fprintf(stderr, "legiongo: controller IMU HID stream disconnected\n");
            else if(!warned_no_reports)
            {
                std::fprintf(stderr, "legiongo: no supported high-quality IMU reports received\n");
                warned_no_reports = true;
            }
            if(connected || !connection_status_published)
                publish_connection(legiongo, false);
            connected = false;
            connection_status_published = true;
            WaitForSingleObject(legiongo->stop_event.get(), ReconnectDelayMs);
        }
    }
    catch(const std::bad_alloc &)
    {
        std::fprintf(stderr, "legiongo: out of memory while reading controller IMU\n");
        LegionGoEvent event = {};
        event.type = LEGIONGO_EVENT_ERROR;
        publish_event(legiongo, event);
    }
}

LegionGo *legiongo_new(void)
{
    legiongo_t *legiongo = nullptr;
    try
    {
        legiongo = new legiongo_t();
        if(!legiongo->stop_event.valid())
        {
            delete legiongo;
            return nullptr;
        }
        legiongo->worker = std::thread(legiongo_worker, legiongo);
    }
    catch(const std::bad_alloc &)
    {
        std::fprintf(stderr, "legiongo: failed to allocate sensor worker\n");
        delete legiongo;
        return nullptr;
    }
    catch(const std::system_error &error)
    {
        std::fprintf(stderr, "legiongo: failed to start sensor worker: %s\n",
                     error.what());
        delete legiongo;
        return nullptr;
    }
    return legiongo;
}

void legiongo_free(LegionGo *legiongo)
{
    if(!legiongo)
        return;
    legiongo->stop_requested.store(true);
    SetEvent(legiongo->stop_event.get());
    if(legiongo->worker.joinable())
        legiongo->worker.join();
    delete legiongo;
}

void legiongo_read(LegionGo *legiongo, LegionGoEventCb cb, void *user)
{
    if(!legiongo || !cb)
        return;

    LegionGoEvent event = {};
    {
        std::lock_guard<std::mutex> lock(legiongo->event_mutex);
        if(!legiongo->event_pending)
            return;
        event = legiongo->latest_event;
        legiongo->event_pending = false;
    }
    cb(&event, user);
}
