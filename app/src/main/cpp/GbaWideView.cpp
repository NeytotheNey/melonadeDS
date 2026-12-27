#include "GbaWideView.h"

#include <algorithm>

#include <mgba/core/core.h>
#include <mgba/internal/gba/gba.h>

#include "MelonLog.h"

extern "C"
{
#include "gbawide/pk_wide.h"
}

using namespace melonDS;

namespace MelonDSAndroid
{

static_assert(GbaWideView::MAX_WIDTH == PK_WIDE_MAX_VIEW_W && GbaWideView::MAX_HEIGHT == PK_WIDE_MAX_VIEW_H, "GbaCore.cmake sizes gbawide's buffers");
// The scenes' numbers go to the camera as they are; the plus makes them ints, as two enums don't compare
static_assert(+PK_WIDE_SCENE_FIELD == +GameState::Field && +PK_WIDE_SCENE_TEXT == +GameState::Text && +PK_WIDE_SCENE_BATTLE_START == +GameState::Battle);
static_assert(+PK_WIDE_SCENE_OFF == +GameState::Off && +PK_WIDE_SCENE_FADE == +GameState::Fade && +PK_WIDE_SCENE_MENU == +GameState::Menu);

static constexpr int MAX_SIDE_MARGIN = (GbaWideView::MAX_WIDTH - PK_WIDE_W) / 2;
static constexpr int MAX_ROW_MARGIN = (GbaWideView::MAX_HEIGHT - PK_WIDE_H) / 2;

bool GbaWideView::isKnown(u32 romCrc32)
{
    return pk_wide_knows(romCrc32) != 0;
}

void GbaWideView::request(bool enabled, int newSideMargin, int newRowMargin)
{
    static_assert(OVERLAY_SCENE == PK_WIDE_SCENE_OVERLAY);
    u32 side = (u32) std::clamp(newSideMargin, 0, MAX_SIDE_MARGIN);
    u32 rows = (u32) std::clamp(newRowMargin, 0, MAX_ROW_MARGIN);
    requested.store((enabled ? ENABLED_BIT : 0) | rows << ROW_MARGIN_SHIFT | side, std::memory_order_relaxed);
}

void GbaWideView::attach(struct mCore* gbaCore, u32 crc32)
{
    core = gbaCore;
    romCrc32 = crc32;
    isAvailable = isKnown(crc32);
}

void GbaWideView::applyRequest(const u32* frame)
{
    u32 wanted = requested.load(std::memory_order_relaxed);
    sideMargin = (int) (wanted & MARGIN_MASK);
    rowMargin = (int) (wanted >> ROW_MARGIN_SHIFT & MARGIN_MASK);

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

    struct PkWideView view = { -sideMargin, -rowMargin, getWidth(), getHeight() };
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

void GbaWideView::jump(const u32* frame)
{
    if (isOn)
        pk_wide_jump(core, frame);
}

void GbaWideView::reset()
{
    if (isOn)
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
    pk_wide_configure(romCrc32);
    struct GBAVideoRenderer& renderer = getRenderer();
    drawScanline = renderer.drawScanline;
    writeVRAM = renderer.writeVRAM;
    writeOAM = renderer.writeOAM;
    writePalette = renderer.writePalette;
    pixels.resize((size_t) MAX_WIDTH * MAX_HEIGHT);
    isOn = true;
    jump(frame);
}

void GbaWideView::turnOff()
{
    if (!isOn)
        return;

    isOn = false;
    pk_wide_configure(0);
    struct GBAVideoRenderer& renderer = getRenderer();
    renderer.drawScanline = drawScanline;
    renderer.writeVRAM = writeVRAM;
    renderer.writeOAM = writeOAM;
    renderer.writePalette = writePalette;
    scene.store(GameState::Unknown, std::memory_order_relaxed);
}

}
