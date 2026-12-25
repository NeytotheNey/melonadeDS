#include "SaveBackupNames.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <string_view>

#include "PosixCompat.h"

namespace Frontend
{

namespace
{

constexpr std::string_view EXTENSION = ".bak";
constexpr std::string_view TIME_PATTERN = "dddddddd-dddddd";

bool IsValid(const BackupTime& t)
{
    using namespace std::chrono;
    return year_month_day(year(t.Year), month((unsigned)t.Month), day((unsigned)t.Day)).ok() && t.Hour < 24 && t.Minute < 60 && t.Second < 60;
}

// by the calendar alone, without a time zone
std::chrono::sys_seconds SecondsOf(const BackupTime& t)
{
    using namespace std::chrono;
    return sys_days(year(t.Year) / month((unsigned)t.Month) / day((unsigned)t.Day)) + hours(t.Hour) + minutes(t.Minute) + seconds(t.Second);
}

// [name] to compare: capitals make no other file on Windows
std::string Folded(std::string name)
{
#ifdef _WIN32
    for (char& c : name)
        c = c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
#endif
    return name;
}

}

BackupTime LocalBackupTime()
{
    return LocalBackupTime(time(nullptr));
}

BackupTime LocalBackupTime(int64_t when)
{
    const time_t now = (time_t)when;
    tm local {};
    localtime_s(&local, &now);
    // a leap second would make a name that isn't read back
    return {local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, std::min(local.tm_sec, 59)};
}

BackupTime LaterBackupTime(const BackupTime& wanted, const BackupTime& newest)
{
    using namespace std::chrono;
    // (after the last second a name can have there's none)
    if (wanted > newest || newest >= BackupTime {9999, 12, 31, 23, 59, 59})
        return wanted;
    const sys_seconds next = SecondsOf(newest) + seconds(1);
    const sys_days date = floor<days>(next);
    const year_month_day day(date);
    const hh_mm_ss<seconds> time(next - date);
    return {(int)day.year(), (int)(unsigned)day.month(), (int)(unsigned)day.day(), (int)time.hours().count(), (int)time.minutes().count(), (int)time.seconds().count()};
}

BackupTime ShownBackupTime(const BackupTime& named, const BackupTime& written)
{
    // (a drive can keep a file's time to two seconds)
    return SecondsOf(named) - SecondsOf(written) > std::chrono::minutes(1) ? written : named;
}

std::string BackupTimeText(const BackupTime& t)
{
    static const char* const kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    char text[80];
    snprintf(text, sizeof(text), "%s %d, %d, %d:%02d:%02d %s", kMonths[std::clamp(t.Month, 1, 12) - 1], t.Day, t.Year,
        t.Hour % 12 ? t.Hour % 12 : 12, t.Minute, t.Second, t.Hour < 12 ? "AM" : "PM");
    return text;
}

std::string BackupSizeText(uint64_t bytes)
{
    return std::to_string((bytes + 1023) / 1024) + " KB";
}

std::string BackupName(const std::string& saveName, const BackupTime& t)
{
    char stamp[80];
    snprintf(stamp, sizeof(stamp), ".%04d%02d%02d-%02d%02d%02d", t.Year, t.Month, t.Day, t.Hour, t.Minute, t.Second);
    return saveName + stamp + std::string(EXTENSION);
}

std::optional<BackupTime> ParseBackupTime(const std::string& saveName, const std::string& fileName)
{
    std::string prefix = saveName + ".";
    if (fileName.size() != prefix.size() + TIME_PATTERN.size() + EXTENSION.size() || !Folded(fileName).starts_with(Folded(prefix))
        || !fileName.ends_with(EXTENSION))
        return std::nullopt;
    std::string_view stamp = std::string_view(fileName).substr(prefix.size(), TIME_PATTERN.size());
    for (size_t i = 0; i < stamp.size(); i++)
    {
        if (TIME_PATTERN[i] == 'd' ? stamp[i] < '0' || stamp[i] > '9' : stamp[i] != TIME_PATTERN[i])
            return std::nullopt;
    }
    auto number = [&](size_t from, size_t count)
    {
        int value = 0;
        for (char c : stamp.substr(from, count))
            value = value * 10 + (c - '0');
        return value;
    };
    BackupTime time {number(0, 4), number(4, 2), number(6, 2), number(9, 2), number(11, 2), number(13, 2)};
    return IsValid(time) ? std::optional(time) : std::nullopt;
}

std::optional<BackupTime> ParseBackupTime(const std::string& fileName)
{
    const size_t end = 1 + TIME_PATTERN.size() + EXTENSION.size();
    return fileName.size() > end ? ParseBackupTime(fileName.substr(0, fileName.size() - end), fileName) : std::nullopt;
}

std::string CutText(const std::string& text, size_t maxBytes)
{
    size_t end = std::min(text.size(), maxBytes);
    while (end > 0 && end < text.size() && ((unsigned char)text[end] & 0xC0) == 0x80)
        end--;
    return text.substr(0, end);
}

std::string ShortSaveName(const std::string& saveName)
{
    // FNV-1a
    uint32_t hash = 2166136261u;
    for (unsigned char c : Folded(saveName))
        hash = (hash ^ c) * 16777619u;
    char text[16];
    snprintf(text, sizeof(text), "~%08x.sav", (unsigned)hash);
    return CutText(saveName, 40) + text;
}

std::vector<std::string> BackupsToPrune(const std::vector<std::string>& newestFirst, int keep, const std::vector<std::string>& kept)
{
    std::vector<std::string> pruned;
    for (size_t i = (size_t)std::max(keep, MIN_SAVE_BACKUPS_KEPT); i < newestFirst.size(); i++)
    {
        if (std::find(kept.begin(), kept.end(), newestFirst[i]) == kept.end())
            pruned.push_back(newestFirst[i]);
    }
    return pruned;
}

}
