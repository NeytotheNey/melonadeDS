#include "GameState.h"

#include <cstring>

#include "NDS.h"
#include "GPU_Shadow2D.h"
#include "pk_nds_field.h"

namespace MelonDSAndroid
{

// The field read's callbacks take no context, so the NDS being read is set around each read (emulator thread only, like PokeDaisy's ds)
static melonDS::NDS* readNds = nullptr;

// PokeDaisy's pk_nds.cpp mainRead32: main RAM only, through MainRAM like RetroAchievementsManager::PeekMemory, 0 elsewhere
static uint32_t mainRead32(uint32_t addr)
{
    if ((addr & 0xFF000000u) != 0x02000000u)
        return 0;

    const melonDS::u8* m = readNds->MainRAM;
    melonDS::u32 mask = readNds->MainRAMMask;
    return (uint32_t) m[addr & mask] | ((uint32_t) m[(addr + 1) & mask] << 8) | ((uint32_t) m[(addr + 2) & mask] << 16) |
        ((uint32_t) m[(addr + 3) & mask] << 24);
}

static const PkNdsFieldGame DIAMOND = {
    "Diamond (USA rev 5 / Europe rev 13)",
    0x021C5A08,   // the FieldSystem pointer (UNK_021C5A08)
    0x020F2D94,   // the battle's OverlayManagerTemplate (UNK_020F2D94)
    0x00, 0x10, 0x38, 0x64,
    0x18,
    0, 0, 0,      // no wild encounter rates; map these before passing a write32, as a 0 is not treated as unmapped
    0x1C,
    0x021D767D,   // the field map's main (ov05_021F64C8's)
    0, 0,         // no sound
    0,
    0,            // no pk_nds_call functions
    0x30,
    0x08,
};

// Diamond's field text box counts BG3 tiles only below the map name banner (kDiamondBannerRows rows).
static constexpr int kDiamondBannerRows = 3;

static int diamondTextBoxTiles(melonDS::NDS* nds)
{
    uint32_t disp = nds->GPU.GPU2D_A.DispCnt;
    if (!(disp & (1 << 11)) || (disp & 7) > 1)
        return 0;   // BG3 off, or not a text BG in this mode
    uint16_t cnt = nds->GPU.GPU2D_A.BGCnt[3];
    uint32_t base = 0x06000000u + ((disp >> 27) & 7) * 0x10000 + ((cnt >> 8) & 0x1F) * 0x800;
    int n = 0;
    for (uint32_t i = kDiamondBannerRows * 32; i < 32 * 24; i++)
        if (nds->ARM9Read16(base + i * 2) & 0x3FF)
            n++;
    return n;
}

// The cart's field read: ours first, then PokeDaisy's
static const PkNdsFieldGame* findGame(const melonDS::u8* rom, melonDS::u32 romLength)
{
    if (!rom)
        return nullptr;
    if (romLength >= 0x20)
    {
        int revision = rom[0x1E];
        if (std::memcmp(rom + 0xC, "ADAE", 4) == 0 && (revision == 5 || revision == 13))
            return &DIAMOND;
        if (std::memcmp(rom + 0xC, "CPUE", 4) == 0 && revision == 0)
            return pk_nds_field_game("CPUE", 1);
    }
    return pk_nds_field_game_rom(rom, romLength);
}

void GameState::setCart(const melonDS::u8* rom, melonDS::u32 romLength)
{
    game.store(findGame(rom, romLength), std::memory_order_relaxed);
    isScriptWanted = false;
    framesSincePoll.store(kPollFrames, std::memory_order_relaxed);
    reset();
}

void GameState::reset()
{
    scene.store(Unknown, std::memory_order_relaxed);
    fieldBits.store(0, std::memory_order_relaxed);
    isResetPending.store(true, std::memory_order_relaxed);
}

void GameState::update(melonDS::NDS* nds)
{
    const PkNdsFieldGame* currentGame = game.load(std::memory_order_relaxed);
    if (!currentGame) [[likely]]
        return;

    int sincePoll = framesSincePoll.load(std::memory_order_relaxed);
    bool isWanted = isScriptWanted || sincePoll < kPollFrames;
    if (sincePoll < kPollFrames)
        framesSincePoll.store(sincePoll + 1, std::memory_order_relaxed);
    if (isWanted)
    {
        scene.store(readScene(nds, currentGame), std::memory_order_relaxed);
    }
    else
    {
        scene.store(Unknown, std::memory_order_relaxed);
        fieldBits.store(0, std::memory_order_relaxed);
    }
}

int GameState::pollScene()
{
    framesSincePoll.store(0, std::memory_order_relaxed);
    return scene.load(std::memory_order_relaxed);
}

int GameState::getSceneForScript(melonDS::NDS* nds)
{
    const PkNdsFieldGame* currentGame = game.load(std::memory_order_relaxed);
    if (!currentGame)
        return Unknown;

    isScriptWanted = true;
    int current = scene.load(std::memory_order_relaxed);
    if (current == Unknown)
    {
        // The first call, or the first since a reset or a state load: read it from the RAM as it is now
        current = readScene(nds, currentGame);
        scene.store(current, std::memory_order_relaxed);
    }
    // Lets a script's 3D effects ease back in once the new map shows; the camera's scene stays the field read's.
    if ((current == Field || current == Text) && isTop3DCovered(nds))
        return Fade;
    return current;
}

bool GameState::isTop3DCovered(melonDS::NDS* nds)
{
    // Only engine A draws 3D; with B on top there's nothing to tell
    if (!nds->GPU.ScreenSwap)
        return false;
    const melonDS::GPU2D::Unit& unit = nds->GPU.GPU2D_A;
    melonDS::u32 disp = unit.DispCnt;
    bool isDisplayingLayers = ((disp >> 16) & 3) == 1;
    bool shows3D = (disp & (1 << 3)) && (disp & (1 << 8));
    if (!isDisplayingLayers || !shows3D)
        return true;
    // BG3 is an extended BG in modes 3 to 5, BG2 in mode 5; bits 7 and 2 of its BGCNT make it a direct-color bitmap
    int mode = disp & 7;
    for (int bg = 2; bg <= 3; bg++)
    {
        bool isExtended = bg == 3 ? mode >= 3 && mode <= 5 : mode == 5;
        if (isExtended && (disp & (1 << (8 + bg))) && (unit.BGCnt[bg] & 0x84) == 0x84)
            return true;
    }
    return false;
}

int GameState::readScene(melonDS::NDS* nds, const PkNdsFieldGame* currentGame)
{
    // Nothing writes RAM here (write32 is null), so the WILD ENCOUNTERS hold never starts; the reset only forgets the Gen 5 prompt.
    if (isResetPending.exchange(false, std::memory_order_relaxed))
        pk_nds_field_reset_wild();

    // PokeDaisy's pk_ndsm_field_bits, the parts the scene needs
    readNds = nds;
    int bits = pk_nds_field_state(currentGame, mainRead32, nullptr, 0);
    readNds = nullptr;
    // Diamond counts only the rows under the map name banner, which stays up after a door and would read as a text box.
    if ((bits & PK_NDS_FIELD_TEXT) && !(currentGame == &DIAMOND ? diamondTextBoxTiles(nds)
                                                                 : pk_nds_bg3_tiles(nds, currentGame->textBg ? currentGame->textBg : 3)))
        bits &= ~PK_NDS_FIELD_TEXT;
    // Kept for the field edge carry's overworld (updateWideField), which reads the bits, not the scene below
    fieldBits.store(bits, std::memory_order_relaxed);

    // PokeDaisy's pk_ndsm_wide_scene
    if (bits & PK_NDS_FIELD_BATTLE)
        return Battle;
    // Fade means the top screen is fully black or white; read whichever engine POWCNT1 bit 15 puts on top.
    const melonDS::GPU2D::Unit& topEngine = nds->GPU.ScreenSwap ? nds->GPU.GPU2D_A : nds->GPU.GPU2D_B;
    melonDS::u16 masterBrightness = topEngine.MasterBrightness;
    int brightnessMode = masterBrightness >> 14;
    if ((brightnessMode == 1 || brightnessMode == 2) && (masterBrightness & 0x1F) >= 16)
        return Fade;
    if (bits & PK_NDS_FIELD_MENU)
        return Menu;
    if (!(bits & PK_NDS_FIELD_SCREEN))
        return Off;
    return (bits & PK_NDS_FIELD_TEXT) ? Text : Field;
}

bool GameState::hasWideBattles() const
{
    const PkNdsFieldGame* currentGame = game.load(std::memory_order_relaxed);
    return currentGame && pk_nds_battle_margins(currentGame);
}

bool GameState::updateWideBattle(bool isWideView)
{
    // Read the scene after the last frame so the frame after a battle keeps its modes; that frame is black either way.
    isWideBattle = isWideView && hasWideBattles() && pollScene() == Battle;
    if (isWideBattle)
        wideBattleHold = kWideBattleHoldFrames;
    else if (wideBattleHold > 0)
        wideBattleHold--;
    return wideBattleHold > 0;
}

void GameState::applyWideBattle(melonDS::NDS* nds) const
{
    using namespace melonDS::Shadow2D;
    // Battle compose: BG3 background with scroll, blend and brightness, platform and trainer sprites, edge repeat and carried HP boxes.
    static constexpr melonDS::u32 kBattleModes = WideModes(Wide_Off, Wide_Repeat, Wide_Repeat, Wide_Draw, Wide_Behind3D) | Wide_CarryBoxes;
    static constexpr melonDS::u32 kBattleExtents = 0xFFu << 24;

    nds->GPU.SetShadow2DWide(isWideBattle ? kBattleModes : 0, isWideBattle ? kBattleExtents : 0, isWideBattle ? kBattleExtents : 0);
}

bool GameState::hasWideField() const
{
    return game.load(std::memory_order_relaxed) != nullptr;
}

bool GameState::updateWideField(bool isWideView)
{
    const PkNdsFieldGame* currentGame = game.load(std::memory_order_relaxed);
    if (!isWideView || !currentGame)
        return false;
    // The bits of the scene read after the last frame ran, as for the battles (updateWideBattle)
    pollScene();
    return isOverworld(fieldBits.load(std::memory_order_relaxed), pk_nds_battle_3d(currentGame) != 0);
}

bool GameState::hasWideWeather() const
{
    return game.load(std::memory_order_relaxed) == pk_nds_field_game("IRDO", 0);
}

int GameState::readWhite2Weather(melonDS::NDS* nds)
{
    // Check each pointer is in main RAM, since mainRead32 only checks the top byte and wraps, so a stray pointer reads other RAM.
    auto isInMainRam = [nds](uint32_t p) { return p >= 0x02000000u && p - 0x02000000u <= nds->MainRAMMask; };
    auto readField = [&](uint32_t p, uint32_t offset) { return isInMainRam(p) && isInMainRam(p + offset + 3) ? mainRead32(p + offset) : 0; };
    readNds = nds;
    uint32_t block = readField(readField(mainRead32(0x02141134), 0x14), 0x20);
    int weather = (int) (readField(block, 0x0C) & 0xFFFF);
    readNds = nullptr;
    return weather;
}

bool GameState::updateWideWeather(melonDS::NDS* nds, bool isWideView, bool checksWeather)
{
    if (!isWideView || !hasWideWeather())
        return false;
    // Field bits of the last frame's scene; Gen 5's all-3D battles count as overworld there, not here.
    pollScene();
    return isOverworld(fieldBits.load(std::memory_order_relaxed), false) && (!checksWeather || readWhite2Weather(nds) != 0);
}

const char* GameState::getSceneName(int scene)
{
    switch (scene)
    {
        case Field: return "field";
        case Text: return "text";
        case Battle: return "battle";
        case Off: return "off";
        case Fade: return "fade";
        case Menu: return "menu";
        default: return nullptr;
    }
}

}
