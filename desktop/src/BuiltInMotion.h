// A handheld's own motion sensor under Linux's /sys/bus/iio, read on a thread of its own, and only while it's wanted.
#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "MotionSample.h"

namespace Frontend
{

// a sensor's place in the device, row by row
using MountMatrix = std::array<std::array<float, 3>, 3>;
// "1, 0, 0; 0, -1, 0; 0, 0, -1"; none for a text that isn't one
std::optional<MountMatrix> ParseMountMatrix(std::string_view text);
std::array<float, 3> Mounted(const MountMatrix& mount, const std::array<float, 3>& values);

// One sensor's three axes, whose files stay open.
class IioSensor
{
public:
    IioSensor() = default;
    // [kind] "accel" or "anglvel" in [device], a folder of /sys/bus/iio/devices; check IsOpen
    IioSensor(const std::filesystem::path& device, const std::string& kind);
    ~IioSensor();
    IioSensor(IioSensor&& other) noexcept { *this = std::move(other); }
    IioSensor& operator=(IioSensor&& other) noexcept;

    bool IsOpen() const { return Files[0] >= 0 && Files[1] >= 0 && Files[2] >= 0; }
    // in the device's axes; none when an axis can't be read (busy for another program, or gone)
    std::optional<std::array<float, 3>> Read() const;

private:
    std::array<int, 3> Files {-1, -1, -1};
    float Scale = 1, Offset = 0;
    MountMatrix Mount {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
};

// The accelerometer and the gyroscope to read, found by what they measure: a device with both, else the first of each.
struct IioMotion
{
    IioSensor Accelerometer, Gyroscope;
    static IioMotion Find(const std::filesystem::path& devices);
};

class BuiltInMotion
{
public:
    explicit BuiltInMotion(std::filesystem::path devices = "/sys/bus/iio/devices") : Devices(std::move(devices)) {}
    ~BuiltInMotion();
    BuiltInMotion(const BuiltInMotion&) = delete;
    BuiltInMotion& operator=(const BuiltInMotion&) = delete;

    // UI thread; the sensors are looked for and read from here on, or closed
    void SetWanted(bool isWanted);
    // the last reading, none before the first one or without an accelerometer
    std::optional<MotionSample> Latest();

private:
    void Run();

    std::filesystem::path Devices;
    std::thread Worker;
    bool WasWanted = false; // the UI thread's
    // guards the rest; not held while a sensor is read
    std::mutex Lock;
    std::condition_variable Changed;
    bool IsWanted = false, IsClosing = false;
    std::optional<MotionSample> Sample;
};

}
