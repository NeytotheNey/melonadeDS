#include "LibraryCards.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>

#include "imgui_internal.h"
#include "Crest.h"
#include "Icons.h"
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
    if (!ArtImage(app, ImGui::GetWindowDrawList(), cover, min, max, 0, true))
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

bool GameArt(App& app, ImDrawList* draw, const Frontend::LibraryEntry& entry, ImVec2 min, ImVec2 max, float rounding, float fraction)
{
    const Palette& p = app.Colors();
    // the card takes some of the icon's color, more in the dark theme, where the surface is darker
    ImU32 card = entry.Tint ? Blend(p.SurfaceContainerHigh, entry.Tint | 0xFF000000u, p.Dark ? 0.30f : 0.38f) : p.SurfaceContainerHighest;
    draw->AddRectFilled(min, max, card, rounding);
    if (!entry.ArtFile.empty() && ArtImage(app, draw, entry.ArtFile, min, max, rounding, false))
        return true;
    float w = max.x - min.x, h = max.y - min.y;
    ImVec2 c(min.x + w / 2, min.y + h / 2);
    if (entry.Icon)
    {
        GLuint texture = app.IconTexture(entry.Id, entry.Icon);
        float scale = std::max(1.f, std::floor(std::min(w, h) * fraction / 32.f));
        // a window too small for one whole multiple still shows it, smaller
        float side = std::min(32.f * scale, std::min(w, h) - 4);
        ImVec2 i0(IM_ROUND(c.x - side / 2), IM_ROUND(c.y - side / 2));
        if (texture)
            draw->AddImage(ImTextureRef((ImTextureID)(intptr_t)texture), i0, ImVec2(i0.x + side, i0.y + side));
    }
    else
    {
        ImWchar icon = entry.State == Frontend::LibraryEntry::kNotRead ? Icon::Cloud : entry.State == Frontend::LibraryEntry::kFailed
            ? Icon::Info : Icon::SportsEsports;
        float size = std::clamp(std::min(w, h) * 0.32f / app.GetScale(), 18.f, 72.f);
        IconAt(app, icon, size, c, p.OnSurfaceVariant);
    }
    return false;
}

bool ArtImage(App& app, ImDrawList* draw, const Frontend::ArtRef& file, ImVec2 min, ImVec2 max, float rounding, bool cover)
{
    int tw = 0, th = 0;
    GLuint texture = app.ArtTexture(file.Path, file.Stamp, false, tw, th);
    if (!texture || tw <= 0 || th <= 0)
        return false;
    float bw = max.x - min.x, bh = max.y - min.y;
    if (bw <= 0 || bh <= 0)
        return true;
    float ta = (float)tw / th, ba = bw / bh;
    ImVec2 p0 = min, p1 = max, uv0(0, 0), uv1(1, 1);
    if (cover)
    {
        // the middle of the image, as much as has the box's shape
        if (ta > ba)
        {
            float f = ba / ta;
            uv0.x = (1 - f) / 2;
            uv1.x = 1 - uv0.x;
        }
        else
        {
            float f = ta / ba;
            uv0.y = (1 - f) / 2;
            uv1.y = 1 - uv0.y;
        }
    }
    else
    {
        // all of it, centered, on whole pixels
        float w = ta > ba ? bw : bh * ta, h = ta > ba ? bw / ta : bh;
        p0 = ImVec2(IM_ROUND(min.x + (bw - w) / 2), IM_ROUND(min.y + (bh - h) / 2));
        p1 = ImVec2(IM_ROUND(p0.x + w), IM_ROUND(p0.y + h));
    }
    // with the texture's own filter, which has smaller copies for a cover drawn small; ImGui's sampler would skip them
    draw->AddCallback(ImGui::GetPlatformIO().DrawCallback_SetSamplerFromTex, nullptr);
    draw->AddImageRounded(ImTextureRef((ImTextureID)(intptr_t)texture), p0, p1, uv0, uv1, IM_COL32_WHITE, rounding);
    draw->AddCallback(ImGui::GetPlatformIO().DrawCallback_ResetRenderState, nullptr);
    return true;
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

std::string ArtCredit(const Frontend::LibraryEntry& e, bool libretro)
{
    if (e.State != Frontend::LibraryEntry::kRead)
        return "";
    if (e.ArtSource == Frontend::kArtRetroAchievements)
        return "Art from RetroAchievements (retroachievements.org)";
    if (e.ArtSource == Frontend::kArtLibretro)
        return "Art from the libretro thumbnails (No-Intro: " + e.LibretroName + ")";
    if (!libretro)
        return "No art downloaded (libretro thumbnails are off)";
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
