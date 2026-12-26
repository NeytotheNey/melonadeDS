#include "LibraryCards.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>

#include "imgui_internal.h"
#include "Crest.h"
#include "LibraryText.h"
#include "PosixCompat.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

constexpr const char* ICON_FILE = "/icon.png"; // MetadataSync's ArtKindName
// how much of its box a title's letters fill
constexpr float LETTERS_SHARE = 0.9f;

// an icon in its own sharp pixels, each a whole number of the device's, in the middle of [min, max]
void PixelPictureAt(App& app, GLuint texture, ImVec2 min, ImVec2 max)
{
    constexpr float ICON = 32;
    float room = std::min(max.x - min.x, max.y - min.y) * app.PixelsPerPoint();
    float side = (room >= ICON ? std::floor(room / ICON) * ICON : room) / app.PixelsPerPoint();
    ImVec2 at = Snap(app, ImVec2((min.x + max.x - side) / 2, (min.y + max.y - side) / 2));
    // ImGui's sampler smooths every texture unless told otherwise
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddCallback(ImGui::GetPlatformIO().DrawCallback_SetSamplerNearest, nullptr);
    draw->AddImage(ImTextureRef((ImTextureID)(intptr_t)texture), at, ImVec2(at.x + side, at.y + side));
    draw->AddCallback(ImGui::GetPlatformIO().DrawCallback_SetSamplerLinear, nullptr);
}

// [file]'s picture over [min, max], cut to fill it; false if it's not loaded yet
bool ArtImage(App& app, const Frontend::ArtRef& file, ImVec2 min, ImVec2 max)
{
    int width = 0, height = 0;
    GLuint texture = app.ArtTexture(file.Path, file.Stamp, false, width, height);
    if (!texture || width <= 0 || height <= 0)
        return false;
    if (max.x <= min.x || max.y <= min.y)
        return true;
    // the middle of the image, as much as has the box's shape
    float shape = (float)width / height, box = (max.x - min.x) / (max.y - min.y);
    ImVec2 cut(std::max(1 - box / shape, 0.f) / 2, std::max(1 - shape / box, 0.f) / 2);
    // with the texture's own filter, which has smaller copies for a cover drawn small; ImGui's sampler would skip them
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddCallback(ImGui::GetPlatformIO().DrawCallback_SetSamplerFromTex, nullptr);
    draw->AddImage(ImTextureRef((ImTextureID)(intptr_t)texture), min, max, cut, ImVec2(1 - cut.x, 1 - cut.y));
    draw->AddCallback(ImGui::GetPlatformIO().DrawCallback_ResetRenderState, nullptr);
    return true;
}

}

const CrestPattern& CrestCache::Of(const Frontend::LibraryEntry& entry)
{
    const std::string& seed = CrestSeed(entry);
    auto found = Patterns.find(seed);
    return found != Patterns.end() ? found->second : Patterns.emplace(seed, MakeCrest(seed)).first->second;
}

const Frontend::ArtRef* CoverOf(const Frontend::LibraryEntry& entry)
{
    return entry.ArtFile.empty() || entry.ArtFile.Path.ends_with(ICON_FILE) ? nullptr : &entry.ArtFile;
}

ImU32 GameTintOf(App& app, const Frontend::LibraryEntry& entry)
{
    return entry.GameTint ? entry.GameTint : app.Terminal().Dim;
}

ImU32 GameInk(App& app, const Frontend::LibraryEntry& entry)
{
    return app.Terminal().Dark ? GameTintOf(app, entry) : app.Terminal().Ink;
}

bool FramedCover(App& app, const Frontend::ArtRef& cover, ImVec2 min, ImVec2 max, ImU32 ink, float border)
{
    min = Snap(app, min);
    max = Snap(app, max);
    if (!ArtImage(app, cover, min, max))
        return false;
    BoxAt(app, min, max, {0, ink, border});
    return true;
}

void GameEmblem(App& app, CrestCache& crests, const Frontend::LibraryEntry& entry, ImVec2 min, ImVec2 max, ImU32 ink)
{
    if (app.Style().Crests)
    {
        DrawCrest(ImGui::GetWindowDrawList(), crests.Of(entry), min, max, ink);
        return;
    }
    if (GLuint icon = app.IconTexture(entry.Id, entry.Icon))
    {
        PixelPictureAt(app, icon, min, max);
        return;
    }
    float room = std::min(max.x - min.x, max.y - min.y);
    BigLine letters = FitBig(app, UpperCase(TitleInitials(entry.Name())), room * LETTERS_SHARE / app.GetScale(), room, room);
    BigAt(app, letters, ImVec2((min.x + max.x - letters.Size.x) / 2, (min.y + max.y - letters.Size.y) / 2), ink);
}

void GameThumbnail(App& app, CrestCache& crests, const Frontend::LibraryEntry& entry, ImVec2 min, ImVec2 max, float inset)
{
    ImU32 ink = GameInk(app, entry);
    const Frontend::ArtRef* cover = CoverOf(entry);
    if (cover && FramedCover(app, *cover, min, max, ink, 1))
        return;
    if (!app.Terminal().Dark && entry.GameTint)
        FillAt(ImGui::GetWindowDrawList(), Snap(app, min), Snap(app, max), entry.GameTint);
    float d = app.Px(inset);
    GameEmblem(app, crests, entry, ImVec2(min.x + d, min.y + d), ImVec2(max.x - d, max.y - d), ink);
}

std::vector<BigLine> FitTitle(App& app, const std::string& title, const std::vector<TitleSize>& sizes, float width)
{
    std::vector<BigLine> lines;
    for (size_t i = 0; i < sizes.size(); i++)
    {
        float size = sizes[i].Size;
        WrappedTitle wrapped = WrapTitle(title, sizes[i].Lines, [&](const std::string& line) { return FitBig(app, line, size).Size.x <= width; });
        if (!wrapped.IsWhole && i + 1 < sizes.size())
            continue;
        for (const std::string& line : wrapped.Lines)
            lines.push_back(FitBig(app, line, size));
        break;
    }
    return lines;
}

float SaveClashAt(App& app, const Frontend::LibraryEntry& entry, ImVec2 pos, float width, float height)
{
    if (entry.SaveClash.empty())
        return 0;
    float line = FontPx(app, app.Mono, MONO_12);
    int most = std::clamp((int)(height / line), 1, 4);
    std::vector<std::string> lines = WrapLines(app, app.Mono, MONO_12, SaveClashText(entry.SaveClash) + ". Rename one of the two games.", width, most);
    for (size_t i = 0; i < lines.size(); i++)
        TextAt(app, app.Mono, MONO_12, ImVec2(pos.x, pos.y + i * line), app.Terminal().Danger, lines[i].c_str());
    return lines.size() * line;
}

std::string PlayedDate(int64_t lastPlayedMs)
{
    if (lastPlayedMs <= 0)
        return "Never";
    time_t t = (time_t)(lastPlayedMs / 1000);
    tm local {};
    localtime_s(&local, &t);
    char text[64];
    strftime(text, sizeof(text), "%b %d, %Y, %I:%M %p", &local);
    return text;
}

std::string DaysAgo(int64_t ms)
{
    int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    int64_t days = std::max<int64_t>(0, (now - ms) / (24ll * 60 * 60 * 1000));
    return days == 0 ? "today" : days == 1 ? "yesterday" : std::to_string(days) + " days ago";
}

std::string MetadataCredit(const Frontend::LibraryEntry& e, bool hasKey)
{
    using Frontend::RaGameRow;
    if (e.State != Frontend::LibraryEntry::kRead)
        return "";
    const char* dot = "  \xc2\xb7  ";
    if (const RaGameRow* g = e.RaGame.get())
    {
        // an image that failed for good clears the fetch time, so the next manual refresh fetches the game again
        std::string ago = g->FetchedAt > 0 ? DaysAgo(g->FetchedAt) : "";
        switch (g->FetchStatus)
        {
        case RaGameRow::kOk:
            return std::string("Metadata from RetroAchievements") + (ago.empty() ? "" : dot + std::string("cached ") + ago);
        case RaGameRow::kNotFound:
            return std::string("Not found on RetroAchievements") + (ago.empty() ? "" : dot + std::string("checked ") + ago);
        default:
            // both a failed fetch and a refresh asked for leave a row this way
            if (g->HasData())
                return hasKey ? std::string("Metadata from RetroAchievements") + dot + "due for a refresh" : "Metadata from RetroAchievements";
            if (hasKey)
                return std::string("No metadata from RetroAchievements yet") + (ago.empty() ? "" : dot + std::string("last tried ") + ago);
            return "No RetroAchievements Web API key set";
        }
    }
    if (e.RaHashState == Frontend::kRaHashMissing)
        return "Can't be looked up on RetroAchievements";
    if (e.RaHashState == Frontend::kRaHashUnmatched)
        return "Hash not found on RetroAchievements";
    return hasKey ? "RetroAchievements metadata not downloaded yet" : "No RetroAchievements Web API key set";
}

std::string ArtCredit(const Frontend::LibraryEntry& e, bool covers)
{
    if (e.State != Frontend::LibraryEntry::kRead)
        return "";
    if (e.ArtSource == Frontend::kArtRetroAchievements)
        return "Art from RetroAchievements (retroachievements.org)";
    if (e.ArtSource == Frontend::kArtLibretro)
        return "Art from the libretro thumbnails (No-Intro: " + e.LibretroName + ")";
    if (!covers)
        return "No art: \"Download game covers\" is off in the settings";
    if (!e.LibretroName.empty())
        return "No art downloaded yet (No-Intro: " + e.LibretroName + ")";
    return "No art downloaded";
}

std::string SizeText(uint64_t bytes)
{
    char text[32];
    if (bytes >= 1024ull * 1024 * 1024)
        snprintf(text, sizeof(text), "%.1f GB", bytes / (1024.0 * 1024 * 1024));
    else if (bytes >= 1024 * 1024)
        snprintf(text, sizeof(text), "%.0f MB", bytes / (1024.0 * 1024));
    else
        snprintf(text, sizeof(text), "%.0f KB", std::max<uint64_t>(bytes, 1) / 1024.0 + 0.5);
    return text;
}

}
