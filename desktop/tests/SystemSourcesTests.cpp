// What the performance overlay reads from /proc and /sys, and on Linux from a folder made like them
#include "Test.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "overlay/SysfsText.h"
#include "overlay/SystemSources.h"

using namespace Frontend;
namespace fs = std::filesystem;

TEST(SysfsText, numbersStandAtTheStart)
{
    CHECK(LeadingNumber("42\n") == 42);
    CHECK(LeadingNumber("  -5 C") == -5);
    CHECK_NONE(LeadingNumber(""));
    CHECK_NONE(LeadingNumber("N/A"));
    CHECK_NONE(LeadingNumber("99999999999999999999999"));
}

TEST(SysfsText, labeledLinesAreFound)
{
    std::string memory = "MemTotal:       16034540 kB\nMemFree:         7244800 kB\nMemAvailable:   11215992 kB";
    CHECK(LabeledNumber(memory, "MemTotal:") == 16034540);
    CHECK(LabeledNumber(memory, "MemAvailable:") == 11215992);
    CHECK_NONE(LabeledNumber(memory, "Total:"));
    CHECK(LabeledText("drm-driver:\tamdgpu\ndrm-pdev:\t0000:64:00.0\n", "drm-pdev:") == "0000:64:00.0");
    CHECK(ResidentPages("2749950 51101 26640 3150 0 91200 0") == 51101);
    CHECK_NONE(ResidentPages("12"));
}

TEST(SysfsText, aCardsWorkIsTheSumOfItsEngines)
{
    CHECK(DrmEngineNs("drm-engine-gfx:\t59003993 ns\ndrm-engine-compute:\t397911 ns\ndrm-memory-vram:\t131308 KiB\n") == 59401904);
    CHECK(DrmEngineNs("drm-engine-render:\t10 ns\ndrm-engine-capacity-video:\t2\n") == 10);
    CHECK(DrmEngineNs("") == 0);
}

TEST(SysfsText, sensorsAreToldApart)
{
    CHECK(IsCpuChip("k10temp\n") && IsCpuChip("coretemp\n") && !IsCpuChip("amdgpu\n") && !IsCpuChip("nvme\n"));
    CHECK(IsCpuZone("x86_pkg_temp\n") && IsCpuZone("cpu-0-0\n") && !IsCpuZone("cpu-hw-trip-0\n") && !IsCpuZone("acpitz\n"));
    CHECK_NEAR(41.875f, (float)SOME(SensorCelsius(41875)), 0.001f);
    CHECK_NEAR(31.5f, (float)SOME(SensorCelsius(315)), 0.001f);
    CHECK_NEAR(45, (float)SOME(SensorCelsius(45)), 0.001f);
    CHECK_NEAR(14, (float)SOME(BatteryCelsius(140)), 0.001f);
    CHECK_NEAR(31.5f, (float)SOME(BatteryCelsius(315)), 0.001f);
    CHECK_NONE(BatteryCelsius(0));
    CHECK_NONE(SensorCelsius(0));
    CHECK_NONE(SensorCelsius(-20000));
    CHECK_NONE(SensorCelsius(255000));
}

#ifndef _WIN32

namespace
{

struct FakeSystem
{
    fs::path Root = fs::temp_directory_path() / "melonade-tests-system";

    FakeSystem() { fs::remove_all(Root); }
    ~FakeSystem() { fs::remove_all(Root); }
    void Write(const std::string& path, const std::string& text) const
    {
        fs::create_directories((Root / path).parent_path());
        std::ofstream(Root / path) << text;
    }
    // an open device of the process, the card at [address] with [workNs] done
    void Open(const std::string& number, const std::string& address, const std::string& workNs) const
    {
        fs::create_directories(Root / "proc/self/fd");
        fs::create_symlink("/dev/dri/renderD12" + number, Root / "proc/self/fd" / number);
        Write("proc/self/fdinfo/" + number, "drm-pdev:\t" + address + "\ndrm-engine-gfx:\t" + workNs + " ns\n");
    }
};

}

TEST(SystemSources, theCardIsTheOneThatDraws)
{
    FakeSystem system;
    system.Open("8", "0000:00:02.0", "1000");
    system.Open("9", "0000:03:00.0", "500000");
    system.Write("sys/bus/pci/devices/0000:00:02.0/gpu_busy_percent", "3\n");
    std::string card = "sys/bus/pci/devices/0000:03:00.0/";
    system.Write(card + "gpu_busy_percent", "61\n");
    system.Write(card + "mem_info_vram_used", "937484288\n");
    system.Write(card + "hwmon/hwmon4/freq1_input", "800000000\n");
    system.Write(card + "hwmon/hwmon4/temp1_input", "39000\n");
    SystemSources sources(system.Root);
    CHECK(!sources.HasGpuLoad());
    sources.Probe();
    CHECK(sources.HasGpuLoad() && sources.HasGpuMemory());
    CHECK(sources.GpuPercent() == 61);
    CHECK(sources.GpuMemoryKb() == 915512);
    CHECK(sources.GpuClockMhz() == 800);
    CHECK(sources.GpuCelsius() == 39);
}

TEST(SystemSources, theHottestCpuSensorCounts)
{
    FakeSystem system;
    system.Write("sys/class/hwmon/hwmon0/name", "nvme\n");
    system.Write("sys/class/hwmon/hwmon0/temp1_input", "70000\n");
    system.Write("sys/class/hwmon/hwmon1/name", "coretemp\n");
    system.Write("sys/class/hwmon/hwmon1/temp1_input", "52000\n");
    system.Write("sys/class/hwmon/hwmon1/temp2_input", "55600\n");
    system.Write("sys/class/hwmon/hwmon1/temp2_max", "100000\n");
    system.Write("sys/devices/system/cpu/cpufreq/policy0/scaling_cur_freq", "400000\n");
    system.Write("sys/devices/system/cpu/cpufreq/policy1/scaling_cur_freq", "3187000\n");
    SystemSources sources(system.Root);
    sources.Probe();
    CHECK(sources.CpuCelsius() == 56);
    CHECK(sources.Celsius() == 56);
    CHECK(sources.CpuClockMhz() == 3187);
}

TEST(SystemSources, theBatteryStandsInForTheCpu)
{
    FakeSystem system;
    system.Write("sys/class/power_supply/AC0/type", "Mains\n");
    system.Write("sys/class/power_supply/BAT0/type", "Battery\n");
    system.Write("sys/class/power_supply/BAT0/temp", "315\n");
    SystemSources sources(system.Root);
    sources.Probe();
    CHECK(sources.TemperatureSource() == SystemSources::TemperatureFrom::Battery);
    CHECK_NONE(sources.CpuCelsius());
    CHECK(sources.Celsius() == 32);
    system.Write("sys/class/power_supply/BAT0/temp", "140\n");
    CHECK(sources.Celsius() == 14);
}

TEST(SystemSources, nothingIsZeroWhereThereIsNothing)
{
    FakeSystem system;
    SystemSources sources(system.Root);
    sources.Probe();
    CHECK(sources.TemperatureSource() == SystemSources::TemperatureFrom::None);
    CHECK(!sources.GpuPercent() && !sources.GpuClockMhz() && !sources.GpuMemoryKb() && !sources.GpuCelsius());
    CHECK(!sources.CpuClockMhz() && !sources.CpuCelsius() && !sources.BatteryCelsius() && !sources.Celsius());
    CHECK(!sources.ResidentKb() && !sources.SystemMemory());
}

TEST(SystemSources, theProcessReadsItself)
{
    SystemSources sources;
    CHECK(SOME(SystemSources::CpuSeconds()) > 0);
    CHECK(SOME(sources.ResidentKb()) > 1000);
    SystemSources::Memory memory = sources.SystemMemory().value_or(SystemSources::Memory());
    CHECK(memory.UsedKb > 0 && memory.UsedKb < memory.TotalKb);
}

#endif
