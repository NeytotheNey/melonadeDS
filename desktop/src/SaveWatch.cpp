#include "SaveWatch.h"

#include <utility>

#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

struct Look { bool IsThere = false, HasData = false; };

Look LookAt(const fs::path& file, const std::string& place)
{
    Look look;
    fs::path folder = file.parent_path();
    look.IsThere = IsThere({folder, place});
    look.HasData = look.IsThere && SaveFiles::SizeOf(file).value_or(0) > 0;
    return look;
}

}

void SaveWatch::Begin(const fs::path& file, const std::string& place, bool hasData)
{
    File = file;
    Place = place;
    Lost = false;
    HasData = hasData;
    AskedAt = 0;
    Asked.reset();
}

SaveWatch::Event SaveWatch::Update(FolderProbe& probe, int64_t nowMs)
{
    if (File.empty())
        return Event::None;
    if (!Asked)
    {
        if (AskedAt && nowMs - AskedAt < INTERVAL_MS)
            return Event::None;
        AskedAt = nowMs;
        Asked = probe.Start({PathToUtf8(File.parent_path()), [file = File, place = Place]() -> std::any { return LookAt(file, place); }});
        // a start still has a thread in there: asked again in a second
        return Event::None;
    }
    if (!Asked->IsDone())
    {
        if (nowMs - AskedAt < LIMIT_MS || Lost)
            return Event::None;
        Lost = true;
        return Event::Lost;
    }
    std::any answer = Asked->Result();
    Asked.reset();
    const Look* look = std::any_cast<Look>(&answer);
    const bool isLost = !look || !look->IsThere;
    if (isLost != Lost)
    {
        Lost = isLost;
        return Lost ? Event::Lost : Event::Back;
    }
    if (look && look->HasData && !std::exchange(HasData, true))
        return Event::FirstData;
    return Event::None;
}

}
