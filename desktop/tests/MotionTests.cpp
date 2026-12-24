// The Motion Pak's axes and a handheld's sensor under a made-up /sys/bus/iio/devices
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "BuiltInMotion.h"
#include "MotionSample.h"
#include "Test.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace
{

struct Devices
{
    fs::path Root = fs::temp_directory_path() / ("melonade-iio-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ~Devices()
    {
        std::error_code error;
        fs::remove_all(Root, error);
    }
    void Put(const std::string& device, const std::string& file, const std::string& text) const
    {
        fs::create_directories(Root / device);
        std::ofstream(Root / device / file) << text << "\n";
    }
    void PutSensor(const std::string& device, const std::string& kind, int x, int y, int z, const std::string& scale) const
    {
        Put(device, "in_" + kind + "_x_raw", std::to_string(x));
        Put(device, "in_" + kind + "_y_raw", std::to_string(y));
        Put(device, "in_" + kind + "_z_raw", std::to_string(z));
        Put(device, "in_" + kind + "_scale", scale);
    }
};

}

TEST(Motion, aControllersAxesTurnIntoTheDss)
{
    // flat on a table: the pad's y points up, and so does the DS's z
    CHECK(DsMotionFromController({{0, 9.80665f, 0}, {0, 0, 0}}) == MOTION_AT_REST);
    MotionSample ds = DsMotionFromController({{1, 2, 3}, {4, 5, 6}});
    CHECK(ds == (MotionSample {{1, -3, 2}, {4, -6, 5}}));
}

TEST(Motion, aMountMatrixIsNineNumbersOrNone)
{
    // the ROG Ally's
    MountMatrix ally = SOME(ParseMountMatrix("1, 0, 0; 0, -1, 0; 0, 0, -1"));
    CHECK(Mounted(ally, {1, 2, 3}) == (std::array<float, 3> {1, -2, -3}));
    MountMatrix turned = SOME(ParseMountMatrix("0,1,0;-1,0,0;0,0,1"));
    CHECK(Mounted(turned, {1, 2, 3}) == (std::array<float, 3> {2, -1, 3}));
    for (const char* text : {"", "1, 0, 0", "1, 0, 0; 0, 1, 0; 0, 0", "1 0 0 0 1 0 0 0 1", "9, 0, 0; 0, 1, 0; 0, 0, 1", "nan, 0, 0; 0, 1, 0; 0, 0, 1", "(null)"})
        CHECK(!ParseMountMatrix(text));
}

#ifdef __linux__

TEST(Motion, sensorsAreFoundByWhatTheyMeasure)
{
    Devices devices;
    // a light sensor, a lid's accelerometer and then the one with both
    devices.Put("iio:device0", "in_illuminance_raw", "7");
    devices.PutSensor("iio:device1", "accel", 1, 1, 1, "1");
    devices.PutSensor("iio:device2", "accel", -19, -4005, -476, "0.002394");
    devices.Put("iio:device2", "in_accel_mount_matrix", "1, 0, 0; 0, -1, 0; 0, 0, -1");
    devices.PutSensor("iio:device2", "anglvel", 100, 100, 100, "0.001065");
    devices.Put("iio:device2", "in_anglvel_mount_matrix", "1, 0, 0; 0, -1, 0; 0, 0, -1");
    IioMotion found = IioMotion::Find(devices.Root);
    std::array<float, 3> acceleration = SOME(found.Accelerometer.Read()), rotation = SOME(found.Gyroscope.Read());
    CHECK_NEAR(-0.0455f, acceleration[0], 0.001f);
    CHECK_NEAR(9.588f, acceleration[1], 0.001f);
    CHECK_NEAR(1.1395f, acceleration[2], 0.001f);
    CHECK_NEAR(0.1065f, rotation[0], 0.0001f);
    CHECK_NEAR(-0.1065f, rotation[2], 0.0001f);
    // read again, not kept
    devices.Put("iio:device2", "in_accel_x_raw", "1000");
    CHECK_NEAR(2.394f, SOME(found.Accelerometer.Read())[0], 0.001f);
}

TEST(Motion, twoDevicesMakeOneSensorAndNoneIsNone)
{
    Devices devices;
    CHECK(!IioMotion::Find(devices.Root).Accelerometer.IsOpen());
    devices.PutSensor("iio:device0", "anglvel", 10, 0, 0, "0.1");
    CHECK(!IioMotion::Find(devices.Root).Accelerometer.IsOpen());
    devices.PutSensor("iio:device3", "accel", 0, 0, 100, "0.1");
    devices.Put("iio:device3", "in_accel_offset", "-2");
    IioMotion found = IioMotion::Find(devices.Root);
    CHECK_NEAR(9.8f, SOME(found.Accelerometer.Read())[2], 0.001f);
    CHECK_NEAR(1.f, SOME(found.Gyroscope.Read())[0], 0.001f);
    // a file that has no number (a busy sensor's read fails the same way)
    devices.Put("iio:device3", "in_accel_y_raw", "busy");
    CHECK(!found.Accelerometer.Read());
}

TEST(Motion, theBuiltInSensorIsReadOnlyWhileWanted)
{
    Devices devices;
    devices.PutSensor("iio:device0", "accel", 0, 0, 100, "0.1");
    BuiltInMotion motion(devices.Root);
    auto comes = [&](float z)
    {
        for (int i = 0; i < 2000; i++)
        {
            std::optional<MotionSample> sample = motion.Latest();
            if (sample && sample->Acceleration[2] == z)
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    };
    CHECK(!motion.Latest());
    motion.SetWanted(true);
    CHECK(comes(100 * 0.1f));
    devices.Put("iio:device0", "in_accel_z_raw", "50");
    CHECK(comes(50 * 0.1f));
    motion.SetWanted(false);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    devices.Put("iio:device0", "in_accel_z_raw", "20");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK_NEAR(5.f, SOME(motion.Latest()).Acceleration[2], 0.001f);
    motion.SetWanted(true);
    CHECK(comes(20 * 0.1f));
}

#endif
