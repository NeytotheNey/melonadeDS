#include "SystemSources.h"

#include <algorithm>
#include <cmath>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include <ctime>
#include <fcntl.h>
#include <map>
#include <unistd.h>
#endif

#include "SysfsText.h"

namespace fs = std::filesystem;

namespace Frontend
{

SystemSources::TemperatureFrom SystemSources::TemperatureSource() const
{
    return !CpuSensors.empty() ? TemperatureFrom::Cpu : !BatterySensor.empty() ? TemperatureFrom::Battery
        : GpuCelsius() ? TemperatureFrom::Gpu : TemperatureFrom::None;
}

std::optional<int> SystemSources::Celsius() const
{
    return !CpuSensors.empty() ? CpuCelsius() : !BatterySensor.empty() ? BatteryCelsius() : GpuCelsius();
}

#ifdef _WIN32

void SystemSources::Probe() { Gpu.Probe(); }
bool SystemSources::HasGpuLoad() const { return Gpu.HasCard(); }
bool SystemSources::HasGpuMemory() const { return Gpu.MemoryKb().has_value(); }
std::optional<int> SystemSources::GpuPercent() const { return Gpu.Percent(); }
std::optional<int> SystemSources::GpuClockMhz() const { return Gpu.ClockMhz(); }
std::optional<int64_t> SystemSources::GpuMemoryKb() const { return Gpu.MemoryKb(); }
std::optional<int> SystemSources::GpuCelsius() const { return Gpu.Celsius(); }
// Windows gives these to a driver or an administrator only
std::optional<int> SystemSources::CpuClockMhz() const { return std::nullopt; }
std::optional<int> SystemSources::CpuCelsius() const { return std::nullopt; }
std::optional<int> SystemSources::BatteryCelsius() const { return std::nullopt; }

std::optional<double> SystemSources::CpuSeconds()
{
    FILETIME created, exited, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        return std::nullopt;
    auto seconds = [](const FILETIME& time) { return (((uint64_t)time.dwHighDateTime << 32) | time.dwLowDateTime) / 1e7; };
    return seconds(kernel) + seconds(user);
}

std::optional<int64_t> SystemSources::ResidentKb() const
{
    PROCESS_MEMORY_COUNTERS counters {};
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        return std::nullopt;
    return (int64_t)(counters.WorkingSetSize / 1024);
}

std::optional<SystemSources::Memory> SystemSources::SystemMemory() const
{
    MEMORYSTATUSEX status {};
    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx(&status))
        return std::nullopt;
    return Memory {(int64_t)((status.ullTotalPhys - status.ullAvailPhys) / 1024), (int64_t)(status.ullTotalPhys / 1024)};
}

#else

namespace
{

// a file of /proc or /sys, whole up to 8 KB; "" when it can't be read, as a sensor of a sleeping device can't
std::string ReadText(const std::string& path)
{
    int file = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0)
        return "";
    char buffer[8192];
    ssize_t length = read(file, buffer, sizeof(buffer));
    close(file);
    return length > 0 ? std::string(buffer, (size_t)length) : "";
}

std::optional<int64_t> ReadNumber(const std::string& path)
{
    return path.empty() ? std::nullopt : LeadingNumber(ReadText(path));
}

std::optional<int> ReadCelsius(const std::string& path, std::optional<double> (*convert)(int64_t) = SensorCelsius)
{
    std::optional<int64_t> value = ReadNumber(path);
    std::optional<double> celsius = value ? convert(*value) : std::nullopt;
    return celsius ? std::optional((int)std::lround(*celsius)) : std::nullopt;
}

// the entries of [folder] whose name starts with [prefix], sorted
std::vector<fs::path> Entries(const fs::path& folder, const std::string& prefix)
{
    std::vector<fs::path> found;
    std::error_code error;
    for (fs::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error))
    {
        if (entry->path().filename().string().starts_with(prefix))
            found.push_back(entry->path());
    }
    std::sort(found.begin(), found.end());
    return found;
}

std::vector<std::string> CpuSensorsOf(const fs::path& root)
{
    std::vector<std::string> sensors;
    auto add = [&](const fs::path& sensor)
    {
        if (ReadCelsius(sensor.string()))
            sensors.push_back(sensor.string());
    };
    for (const fs::path& chip : Entries(root / "sys/class/hwmon", "hwmon"))
    {
        if (!IsCpuChip(ReadText((chip / "name").string())))
            continue;
        for (const fs::path& sensor : Entries(chip, "temp"))
        {
            if (sensor.string().ends_with("_input"))
                add(sensor);
        }
    }
    if (!sensors.empty())
        return sensors;
    for (const fs::path& zone : Entries(root / "sys/class/thermal", "thermal_zone"))
    {
        if (IsCpuZone(ReadText((zone / "type").string())))
            add(zone / "temp");
    }
    return sensors;
}

// The PCI address of the graphics card this process has used the most, "" without one: each open device says how much.
std::string CardInUse(const fs::path& root)
{
    std::map<std::string, int64_t> usedNs;
    for (const fs::path& link : Entries(root / "proc/self/fd", ""))
    {
        std::error_code error;
        if (!fs::read_symlink(link, error).string().starts_with("/dev/dri/"))
            continue;
        std::string info = ReadText((root / "proc/self/fdinfo" / link.filename()).string());
        std::string address = LabeledText(info, "drm-pdev:");
        if (!address.empty())
            usedNs[address] += DrmEngineNs(info);
    }
    auto most = std::max_element(usedNs.begin(), usedNs.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    return most == usedNs.end() ? "" : most->first;
}

}

void SystemSources::Probe()
{
    CpuClocks.clear();
    for (const fs::path& policy : Entries(Root / "sys/devices/system/cpu/cpufreq", "policy"))
    {
        std::string clock = (policy / "scaling_cur_freq").string();
        if (ReadNumber(clock).value_or(0) > 0)
            CpuClocks.push_back(clock);
    }
    CpuSensors = CpuSensorsOf(Root);
    BatterySensor.clear();
    for (const fs::path& supply : Entries(Root / "sys/class/power_supply", ""))
    {
        std::string sensor = (supply / "temp").string();
        if (BatterySensor.empty() && ReadText((supply / "type").string()).starts_with("Battery") && ReadCelsius(sensor, Frontend::BatteryCelsius))
            BatterySensor = sensor;
    }

    GpuLoad = GpuMemory = GpuClock = GpuSensor = "";
    std::string card = CardInUse(Root);
    if (card.empty())
        return;
    fs::path device = Root / "sys/bus/pci/devices" / card;
    auto take = [](std::string& into, const fs::path& file)
    {
        if (into.empty() && ReadNumber(file.string()))
            into = file.string();
    };
    take(GpuLoad, device / "gpu_busy_percent");
    take(GpuMemory, device / "mem_info_vram_used");
    for (const fs::path& chip : Entries(device / "hwmon", "hwmon"))
    {
        take(GpuClock, chip / "freq1_input");
        take(GpuSensor, chip / "temp1_input");
    }
}

bool SystemSources::HasGpuLoad() const { return !GpuLoad.empty(); }
bool SystemSources::HasGpuMemory() const { return !GpuMemory.empty(); }

std::optional<double> SystemSources::CpuSeconds()
{
    timespec time {};
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &time) != 0)
        return std::nullopt;
    return time.tv_sec + time.tv_nsec / 1e9;
}

std::optional<int64_t> SystemSources::ResidentKb() const
{
    std::optional<int64_t> pages = ResidentPages(ReadText((Root / "proc/self/statm").string()));
    return pages ? std::optional(*pages * (sysconf(_SC_PAGESIZE) / 1024)) : std::nullopt;
}

std::optional<SystemSources::Memory> SystemSources::SystemMemory() const
{
    std::string info = ReadText((Root / "proc/meminfo").string());
    std::optional<int64_t> total = LabeledNumber(info, "MemTotal:"), available = LabeledNumber(info, "MemAvailable:");
    return total && available ? std::optional(Memory {*total - *available, *total}) : std::nullopt;
}

std::optional<int> SystemSources::CpuClockMhz() const
{
    int64_t fastestKhz = 0;
    for (const std::string& clock : CpuClocks)
        fastestKhz = std::max(fastestKhz, ReadNumber(clock).value_or(0));
    return fastestKhz > 0 ? std::optional((int)(fastestKhz / 1000)) : std::nullopt;
}

std::optional<int> SystemSources::GpuPercent() const
{
    std::optional<int64_t> percent = ReadNumber(GpuLoad);
    return percent ? std::optional((int)std::clamp<int64_t>(*percent, 0, 100)) : std::nullopt;
}

std::optional<int> SystemSources::GpuClockMhz() const
{
    int64_t hertz = ReadNumber(GpuClock).value_or(0);
    return hertz > 0 ? std::optional((int)(hertz / 1000000)) : std::nullopt;
}

std::optional<int64_t> SystemSources::GpuMemoryKb() const
{
    std::optional<int64_t> bytes = ReadNumber(GpuMemory);
    return bytes ? std::optional(*bytes / 1024) : std::nullopt;
}

std::optional<int> SystemSources::CpuCelsius() const
{
    std::optional<int> hottest;
    for (const std::string& sensor : CpuSensors)
        hottest = std::max(hottest, ReadCelsius(sensor));
    return hottest;
}

std::optional<int> SystemSources::GpuCelsius() const
{
    return ReadCelsius(GpuSensor);
}

std::optional<int> SystemSources::BatteryCelsius() const
{
    return ReadCelsius(BatterySensor, Frontend::BatteryCelsius);
}

#endif

}
