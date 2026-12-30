#include "GbaWideView.h"

#include <algorithm>

#include <mgba/core/core.h>
#include <mgba/internal/gba/gba.h>

#include "BattleNetworkWide.h"
#include "MelonLog.h"

extern "C"
{
#include "gbawide/pk_wide.h"
}

using namespace melonDS;

namespace MelonDSAndroid
{

static_assert(GbaWideView::MAX_WIDTH + 2 * GbaWideView::MAX_BORDER == PK_WIDE_MAX_VIEW_W && GbaWideView::MAX_HEIGHT + 2 * GbaWideView::MAX_BORDER == PK_WIDE_MAX_VIEW_H,
    "GbaCore.cmake sizes gbawide's buffers");
// The scenes' numbers go to the camera as they are; the plus makes them ints, as two enums don't compare
static_assert(+PK_WIDE_SCENE_FIELD == +GameState::Field && +PK_WIDE_SCENE_TEXT == +GameState::Text && +PK_WIDE_SCENE_BATTLE_START == +GameState::Battle);
static_assert(+PK_WIDE_SCENE_OFF == +GameState::Off && +PK_WIDE_SCENE_FADE == +GameState::Fade && +PK_WIDE_SCENE_MENU == +GameState::Menu);

static constexpr int MAX_SIDE_MARGIN = (PK_WIDE_MAX_VIEW_W - PK_WIDE_W) / 2;
static constexpr int MAX_ROW_MARGIN = (PK_WIDE_MAX_VIEW_H - PK_WIDE_H) / 2;

/** Pokemon Wishes of Tomorrow v1.3.1, which PokeDaisy's table lacks: v1.3.2's row with this version's gMapGroups. There is room for one game added this way. */
static bool addWishesOfTomorrow()
{
    constexpr u32 V131_CRC32 = 0x54687F3B;
    constexpr u32 V132_CRC32 = 0x0E1F6FBC;
    s32 row[PK_WIDE_ADDRS];
    if (!pk_wide_row(V132_CRC32, row, PK_WIDE_ADDRS))
        return false;

    row[PK_WIDE_MAP_GROUPS] = 0x090871D0;
    return pk_wide_add_derived(V131_CRC32, V132_CRC32, row, PK_WIDE_ADDRS) != 0;
}

bool GbaWideView::isKnown(u32 romCrc32)
{
    // Once, before the first lookup; attach() comes through here before a game is configured
    [[maybe_unused]] static const bool isAdded = addWishesOfTomorrow();
    return pk_wide_knows(romCrc32) != 0 || BattleNetworkWide::isKnown(romCrc32);
}

void GbaWideView::request(bool enabled, int newSideMargin, int newRowMargin, int newOffsetX, int newOffsetY)
{
    static_assert(OVERLAY_SCENE == PK_WIDE_SCENE_OVERLAY);
    u64 side = (u64) std::clamp(newSideMargin, 0, MAX_SIDE_MARGIN);
    u64 rows = (u64) std::clamp(newRowMargin, 0, MAX_ROW_MARGIN);
    // One whole view each way is as far as a camera goes
    u64 x = (u64) (std::clamp(newOffsetX, -MAX_WIDTH, MAX_WIDTH) + MAX_WIDTH);
    u64 y = (u64) (std::clamp(newOffsetY, -MAX_HEIGHT, MAX_HEIGHT) + MAX_HEIGHT);
    requested.store((enabled ? ENABLED_BIT : 0) | y << OFFSET_Y_SHIFT | x << OFFSET_X_SHIFT | rows << ROW_MARGIN_SHIFT | side, std::memory_order_relaxed);
}

void GbaWideView::attach(struct mCore* gbaCore, u32 crc32)
{
    core = gbaCore;
    romCrc32 = crc32;
    isAvailable = isKnown(crc32);
    isBattleNetwork = BattleNetworkWide::isKnown(crc32);
}

void GbaWideView::applyRequest(const u32* frame)
{
    u64 wanted = requested.load(std::memory_order_relaxed);
    sideMargin = (int) (wanted & FIELD_MASK);
    rowMargin = (int) (wanted >> ROW_MARGIN_SHIFT & FIELD_MASK);
    offsetX = (int) (wanted >> OFFSET_X_SHIFT & FIELD_MASK) - MAX_WIDTH;
    offsetY = (int) (wanted >> OFFSET_Y_SHIFT & FIELD_MASK) - MAX_HEIGHT;

    bool shouldBeOn = (wanted & ENABLED_BIT) != 0 && isAvailable;
    if (shouldBeOn && !isOn)
        turnOn(frame);
    else if (!shouldBeOn)
        turnOff();
}

u32* GbaWideView::draw(const u32* frame)
{
    if (!isOn) [[likely]]
        return nullptr;
    if (isBattleNetwork)
        return drawBattleNetwork(frame);

    struct PkWideView view = { offsetX - sideMargin, offsetY - rowMargin, getWidth(), getHeight() };
    pk_wide_view(core, frame, pixels.data(), view, nullptr);
    if (int fault = pk_wide_fault()) [[unlikely]]
    {
        LOG_ERROR(LOG_TAG_CORE, "GBA: EXPAND is off for this session after a bad memory access (signal %d)", fault);
        isAvailable = false;
        turnOff();
        return nullptr;
    }
    scene.store(toGameScene(pk_wide_scene()), std::memory_order_relaxed);
    return pixels.data();
}

GbaVideoMemory GbaWideView::getVideoMemory() const
{
    const struct GBA& gba = *static_cast<struct GBA*>(core->board);
    return { gba.memory.io, gba.video.palette, gba.video.vram, gba.video.oam.raw, reinterpret_cast<const u8*>(gba.memory.wram) };
}

u32* GbaWideView::drawBattleNetwork(const u32* frame)
{
    BattleNetworkWide wide(romCrc32, getVideoMemory());
    wide.draw(frame, pixels.data(), offsetX - sideMargin, offsetY - rowMargin, getWidth(), getHeight());
    scene.store(wide.getScene(), std::memory_order_relaxed);
    return pixels.data();
}

void GbaWideView::jump(const u32* frame)
{
    if (isOn && !isBattleNetwork)
        pk_wide_jump(core, frame);
}

void GbaWideView::reset()
{
    if (isOn && !isBattleNetwork)
        pk_wide_reset();
}

int GbaWideView::getWidth() const
{
    return PK_WIDE_W + 2 * sideMargin;
}

int GbaWideView::getHeight() const
{
    return PK_WIDE_H + 2 * rowMargin;
}

struct GBAVideoRenderer& GbaWideView::getRenderer() const
{
    return *static_cast<struct GBA*>(core->board)->video.renderer;
}

void GbaWideView::turnOn(const u32* frame)
{
    pixels.resize((size_t) PK_WIDE_MAX_VIEW_W * PK_WIDE_MAX_VIEW_H);
    isOn = true;
    if (isBattleNetwork)
        return;

    pk_wide_configure(romCrc32);
    struct GBAVideoRenderer& renderer = getRenderer();
    drawScanline = renderer.drawScanline;
    writeVRAM = renderer.writeVRAM;
    writeOAM = renderer.writeOAM;
    writePalette = renderer.writePalette;
    jump(frame);
}

void GbaWideView::turnOff()
{
    if (!isOn)
        return;

    isOn = false;
    scene.store(GameState::Unknown, std::memory_order_relaxed);
    if (isBattleNetwork)
        return;

    pk_wide_configure(0);
    struct GBAVideoRenderer& renderer = getRenderer();
    renderer.drawScanline = drawScanline;
    renderer.writeVRAM = writeVRAM;
    renderer.writeOAM = writeOAM;
    renderer.writePalette = writePalette;
}

}
