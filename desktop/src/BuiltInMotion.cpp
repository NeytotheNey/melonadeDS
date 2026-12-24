#include "BuiltInMotion.h"

#ifdef __linux__
#include <fcntl.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <utility>

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

constexpr auto READ_EVERY = std::chrono::milliseconds(10);
// the readings that may fail in a row before the last one is given up, 1 s
constexpr int MAX_FAILURES = 100;

}

std::optional<MountMatrix> ParseMountMatrix(std::string_view text)
{
    MountMatrix mount {};
    std::string copy(text);
    const char* at = copy.c_str();
    for (int i = 0; i < 9; i++)
    {
        char* end = nullptr;
        float value = strtof(at, &end);
        // a rotation has no part past 1
        if (end == at || !std::isfinite(value) || std::fabs(value) > 1.001f)
            return std::nullopt;
        mount[i / 3][i % 3] = value;
        at = end + strspn(end, " ");
        if (i < 8 && *at++ != (i % 3 == 2 ? ';' : ','))
            return std::nullopt;
    }
    return mount;
}

std::array<float, 3> Mounted(const MountMatrix& mount, const std::array<float, 3>& values)
{
    std::array<float, 3> result {};
    for (int row = 0; row < 3; row++)
    {
        for (int column = 0; column < 3; column++)
            result[row] += mount[row][column] * values[column];
    }
    return result;
}

IioSensor& IioSensor::operator=(IioSensor&& other) noexcept
{
    std::swap(Files, other.Files);
    std::swap(Scale, other.Scale);
    std::swap(Offset, other.Offset);
    std::swap(Mount, other.Mount);
    return *this;
}

#ifdef __linux__

namespace
{

std::string FirstLine(const fs::path& file)
{
    std::ifstream in(file);
    std::string line;
    std::getline(in, line);
    return line;
}

float NumberIn(const fs::path& file, float fallback)
{
    std::string text = FirstLine(file);
    char* end = nullptr;
    float value = strtof(text.c_str(), &end);
    return end != text.c_str() && std::isfinite(value) ? value : fallback;
}

}

IioSensor::IioSensor(const fs::path& device, const std::string& kind)
{
    std::string prefix = "in_" + kind + "_";
    for (int axis = 0; axis < 3; axis++)
        Files[axis] = open((device / (prefix + "xyz"[axis] + "_raw")).c_str(), O_RDONLY | O_CLOEXEC);
    if (!IsOpen())
        return;
    Scale = NumberIn(device / (prefix + "scale"), 1);
    Offset = NumberIn(device / (prefix + "offset"), 0);
    for (const std::string& name : {prefix + "mount_matrix", std::string("in_mount_matrix"), std::string("mount_matrix")})
    {
        if (std::optional<MountMatrix> mount = ParseMountMatrix(FirstLine(device / name)))
        {
            Mount = *mount;
            break;
        }
    }
}

IioSensor::~IioSensor()
{
    for (int file : Files)
    {
        if (file >= 0)
            close(file);
    }
}

std::optional<std::array<float, 3>> IioSensor::Read() const
{
    std::array<float, 3> values {};
    for (int axis = 0; axis < 3; axis++)
    {
        char text[32];
        ssize_t length = Files[axis] >= 0 ? pread(Files[axis], text, sizeof(text) - 1, 0) : -1;
        if (length <= 0)
            return std::nullopt;
        text[length] = 0;
        char* end = nullptr;
        long raw = strtol(text, &end, 10);
        if (end == text)
            return std::nullopt;
        values[axis] = ((float)raw + Offset) * Scale;
    }
    return Mounted(Mount, values);
}

#else

IioSensor::IioSensor(const fs::path&, const std::string&) {}
IioSensor::~IioSensor() = default;
std::optional<std::array<float, 3>> IioSensor::Read() const { return std::nullopt; }

#endif

IioMotion IioMotion::Find(const fs::path& devices)
{
    std::vector<fs::path> folders;
    std::error_code error;
    for (fs::directory_iterator it(devices, error), end; !error && it != end; it.increment(error))
        folders.push_back(it->path());
    std::sort(folders.begin(), folders.end());
    IioMotion found;
    for (const fs::path& folder : folders)
    {
        IioSensor accelerometer(folder, "accel"), gyroscope(folder, "anglvel");
        bool hasBoth = accelerometer.IsOpen() && gyroscope.IsOpen();
        if (accelerometer.IsOpen() && (hasBoth || !found.Accelerometer.IsOpen()))
            found.Accelerometer = std::move(accelerometer);
        if (gyroscope.IsOpen() && (hasBoth || !found.Gyroscope.IsOpen()))
            found.Gyroscope = std::move(gyroscope);
        if (hasBoth)
            break;
    }
    return found;
}

BuiltInMotion::~BuiltInMotion()
{
    if (!Worker.joinable())
        return;
    {
        std::lock_guard guard(Lock);
        IsClosing = true;
    }
    Changed.notify_all();
    Worker.join();
}

void BuiltInMotion::SetWanted(bool isWanted)
{
    if (isWanted == WasWanted)
        return;
    WasWanted = isWanted;
    {
        std::lock_guard guard(Lock);
        IsWanted = isWanted;
    }
    Changed.notify_all();
    if (isWanted && !Worker.joinable())
        Worker = std::thread([this] { Run(); });
}

std::optional<MotionSample> BuiltInMotion::Latest()
{
    std::lock_guard guard(Lock);
    return Sample;
}

void BuiltInMotion::Run()
{
    std::unique_lock lock(Lock);
    while (!IsClosing)
    {
        if (!IsWanted)
        {
            Changed.wait(lock);
            continue;
        }
        lock.unlock();
        IioMotion sensors = IioMotion::Find(Devices);
        lock.lock();
        if (!sensors.Accelerometer.IsOpen())
        {
            Sample.reset();
            // looked for again when a game with a Motion Pak starts or goes on
            Changed.wait(lock, [this] { return IsClosing || !IsWanted; });
            continue;
        }
        MotionSample sample = MOTION_AT_REST;
        for (int failures = 0; IsWanted && !IsClosing; Changed.wait_for(lock, READ_EVERY))
        {
            lock.unlock();
            std::optional<std::array<float, 3>> acceleration = sensors.Accelerometer.Read(), rotation = sensors.Gyroscope.Read();
            lock.lock();
            failures = acceleration ? 0 : failures + 1;
            sample.Acceleration = acceleration.value_or(sample.Acceleration);
            sample.Rotation = rotation.value_or(std::array<float, 3> {});
            if (acceleration)
                Sample = sample;
            else if (failures == MAX_FAILURES)
                Sample.reset();
        }
    }
}

}
