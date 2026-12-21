// Copied from PokeDaisy's app/src/main/cpp/nds/pk_nds_field.cpp (https://gitlab.com/pokedaisy/pokedaisy, commit 69f5b1ea), GNU GPL 3.0.
// PokeDaisy, Copyright (C) 2026 Lidor Itzhari. Unchanged below this header.
// Kept as close to verbatim as possible so fixes can be diffed both ways; melonadeDS adapts it in GameState.cpp.

// Addresses from the decomp .xMAP files and headless captures; RAM only through callbacks, see pk_nds_field.h.

#include "pk_nds_field.h"
#include "pk_nds_ports_gen.h"

#include <string.h>

#include <unordered_map>
#include <utility>
#include <vector>

static const PkNdsFieldGame PLATINUM_US_REV1 = {
    "Platinum (USA, rev 1)",
    0x021C07DC,   // sFieldSystem
    0x020EA358,   // gBattleApplicationTemplate
    0x00, 0x10, 0x3C, 0x68,
    0x1C,
    0x14, 0x920, 0x920 + 0xCC,
    0x1C,
    0x021D0F69,   // FieldMap_Main (overlay 5)
    // BGM id sits at sSoundSystem (0x02101DF8) + 0xBCD0C, the only u16 there holding both known ids.
    0x021BEB04,
    0x021CAF64,   // sSeqPlayer (libnnssnd's player.c)
    0,
    1,
    0x30,         // BattleSystem.battleCtx (Gen4Reader.kt; checked on retail Platinum)
    0x08,         // BattleContext.command follows two four-byte battler-state arrays
};

// French Platinum: the US cart's code with globals 0x1E0 higher and the battle template 0x88 higher (scripts/port_nds.py).
static const PkNdsFieldGame PLATINUM_FR = {
    "Platinum (France)",
    0x021C09BC,   // sFieldSystem
    0x020EA3E0,   // gBattleApplicationTemplate
    0x00, 0x10, 0x3C, 0x68,
    0x1C,
    0x14, 0x920, 0x920 + 0xCC,
    0x1C,
    0x021D1149,   // FieldMap_Main (overlay 5)
    0x021BECE4,   // sSoundSystem (0x02101FD8) + 0xBCD0C
    0x021CB144,   // sSeqPlayer
    0,
    8,
    0x30,
    0x08,
};

static const PkNdsFieldGame HEARTGOLD_US = {
    "HeartGold / SoulSilver (USA)",
    0x021D4158,   // sFieldSysPtr
    0x020FA484,   // gOverlayTemplate_Battle
    0x00, 0x10, 0x40, 0x6C,
    0x18,
    0x14, 0x920, 0x921,
    0x20,
    0x021E5BE5,   // ov01_02206378's main (the field map's OverlayManagerTemplate)
    0x021D0554,   // sSoundWork (0x02111958) + 0xBEBFC: currentSeqNo, GF_GetCurrentPlayingBGM's answer
    0x021DF984,   // sSeqPlayer
    1,
    2,
    0x30,         // BattleSystem.ctx
    0x08,         // BattleContext.command (5 at the command menus, 22 running a move's script: headless dumps)
};

// German HeartGold: ARM9 literal pools and overlay 1 template differ; structs and callSet 2 addresses match the US carts.
static const PkNdsFieldGame HEARTGOLD_DE = {
    "HeartGold / SoulSilver (Germany)",
    0x021D4138,   // sFieldSysPtr
    0x020FA438,   // gOverlayTemplate_Battle
    0x00, 0x10, 0x40, 0x6C,
    0x18,
    0x14, 0x920, 0x921,
    0x20,
    0x021E5BC5,   // ov01_02206378's main in German overlay 1
    0x021D0534,   // sSoundWork (0x02111938) + 0xBEBFC
    0x021DF964,   // sSeqPlayer
    1,
    2,
    0x30,
    0x08,
};

// French HG/SS: the US carts' code with globals and field overlays 0x20 higher, battle template 0x1C lower (scripts/port_nds.py).
static const PkNdsFieldGame HEARTGOLD_FR = {
    "HeartGold / SoulSilver (France)",
    0x021D4178,   // sFieldSysPtr
    0x020FA468,   // gOverlayTemplate_Battle
    0x00, 0x10, 0x40, 0x6C,
    0x18,
    0x14, 0x920, 0x921,
    0x20,
    0x021E5C05,   // ov01_02206378's main in French overlay 1
    0x021D0574,   // sSoundWork (0x02111978) + 0xBEBFC
    0x021DF9A4,   // sSeqPlayer
    1,
    2,
    0x30,
    0x08,
};

static const PkNdsFieldGame ORIGIN_HEARTGOLD = {
    "Origin HeartGold",
    0x021D31F4,   // sFieldSysPtr
    0x020F70B8,   // gOverlayTemplate_Battle
    0x00, 0x10, 0x40, 0x6C,
    0x18,
    0x14, 0x920, 0x921,
    0x20,
    0x021E4C51,   // FieldMap_Main in its overlay 1
    0x021CF39C,   // sSoundWork (0x021107A0) + 0xBEBFC
    0x021DEA04,   // sSeqPlayer
    1,
    7,
    0, 0,         // no BattleSystem / BattleContext: its battle engine is its own (battleManagerPtr below)
    0,
    0, 0, 0, 0, 0,
    0, 0,
    0, 0, 0, 0,
    0,
    0,
    0, 0, 0, 0, 0,
    0,
    0x02255BAC, 0x238, 0x10,
};

static const PkNdsFieldGame BLACK_US = {
    "Black (USA / Europe)",
    0x02146248,   // the GameSystem
    0,
    0, 0, 0, 0,
    0,
    0, 0, 0,
    0,
    0,            // no field map hook: PC / FLY take the GameSystem's event check's place (pk_nds_call.cpp's Gen5Fns)
    0x020AA1BC,   // the BGM stack's first song (u16; 0x1C an entry, the depth at bgmDepth)
    0x0214E024,   // sSeqPlayer (NitroSDK's, 16 x 0x44: player 6 plays the field's song, 12 a battle's)
    0,
    3,            // pk_nds_call's Gen 5 jobs (BLACK there)
    0, 0,
    5,
    0x08, 0x08, 0x04, 21, 93,
    0x14, 0x18,
    0x14, 0x10, 0x50, 0x0F,
    3,
    1,            // the field's message window: engine A's BG1 (192 tiles while one is up, none on the free field)
    0x1C,         // GameData
    0x114,        // its player record's zone (then fx32 x / y / z)
    0x154,        // the move form (1 on the Bicycle, Y > Bicycle and back)
    0x158,        // EVENTDATA_SYSTEM
    0x38,         // its encounter table: the season's block of /a/1/2/6, rates first (Route 1: 08 08 01 03 01 32 01)
    0x020AA1B0,   // the BGM stack's depth: 0 on the field, 1 in a battle
};

// White: Black's code with statics and overlays 0x20 higher; the structs are Black's.
static const PkNdsFieldGame WHITE_US = {
    "White (USA / Europe)",
    0x02146268,   // the GameSystem
    0,
    0, 0, 0, 0,
    0,
    0, 0, 0,
    0,
    0,
    0x020AA1DC,   // the BGM stack's first song
    0x0214E044,   // sSeqPlayer
    0,
    4,            // pk_nds_call's Gen 5 jobs (WHITE there)
    0, 0,
    5,
    0x08, 0x08, 0x04, 21, 93,
    0x14, 0x18,
    0x14, 0x10, 0x50, 0x0F,
    3,
    1,
    0x1C,
    0x114,
    0x154,
    0x158,
    0x38,
    0x020AA1D0,   // the BGM stack's depth
};

// French Black/White: the US/Europe carts' code with statics and field overlays 0x80 lower (scripts/port_nds.py).
static const PkNdsFieldGame BLACK_FR = {
    "Black (France)",
    0x021461C8,   // the GameSystem
    0,
    0, 0, 0, 0,
    0,
    0, 0, 0,
    0,
    0,
    0x020AA13C,   // the BGM stack's first song
    0x0214DFA4,   // sSeqPlayer
    0,
    9,            // pk_nds_call's Gen 5 jobs
    0, 0,
    5,
    0x08, 0x08, 0x04, 21, 93,
    0x14, 0x18,
    0x14, 0x10, 0x50, 0x0F,
    3,
    1,
    0x1C,
    0x114,
    0x154,
    0x158,
    0x38,
    0x020AA130,   // the BGM stack's depth
};

static const PkNdsFieldGame WHITE_FR = {
    "White (France)",
    0x021461E8,   // the GameSystem
    0,
    0, 0, 0, 0,
    0,
    0, 0, 0,
    0,
    0,
    0x020AA15C,   // the BGM stack's first song
    0x0214DFC4,   // sSeqPlayer
    0,
    10,            // pk_nds_call's Gen 5 jobs
    0, 0,
    5,
    0x08, 0x08, 0x04, 21, 93,
    0x14, 0x18,
    0x14, 0x10, 0x50, 0x0F,
    3,
    1,
    0x1C,
    0x114,
    0x154,
    0x158,
    0x38,
    0x020AA150,   // the BGM stack's depth
};

static const PkNdsFieldGame BLACK2_US = {
    "Black 2 (USA / Europe)",
    0x021410F4,   // the GameSystem
    0,
    0, 0, 0, 0,
    0,
    0, 0, 0,
    0,
    0,
    0x0209DA80,   // the BGM stack's first song
    0x02148EE4,   // sSeqPlayer
    0,
    5,            // pk_nds_call's Gen 5 jobs (BLACK2 there)
    0, 0,
    5,
    0x08, 0x08, 0x04, 36, 167,
    0x14, 0x18,
    0x14, 0x10, 0x50, 0x0F,
    3,
    1,
    0x1C,
    0x114,
    0x154,
    0x158,
    0x38,
    0x0209DA74,   // the BGM stack's depth
};

// White 2: Black 2's code with statics and overlays 0x40 higher.
static const PkNdsFieldGame WHITE2_US = {
    "White 2 (USA / Europe)",
    0x02141134,   // the GameSystem
    0,
    0, 0, 0, 0,
    0,
    0, 0, 0,
    0,
    0,
    0x0209DAC0,   // the BGM stack's first song
    0x02148F24,   // sSeqPlayer
    0,
    6,            // pk_nds_call's Gen 5 jobs (WHITE2 there)
    0, 0,
    5,
    0x08, 0x08, 0x04, 36, 167,
    0x14, 0x18,
    0x14, 0x10, 0x50, 0x0F,
    3,
    1,
    0x1C,
    0x114,
    0x154,
    0x158,
    0x38,
    0x0209DAB4,   // the BGM stack's depth
};

// WILD ENCOUNTERS OFF's hold: the MapHeaderData whose rates it zeroed, for which map, and their values before.
static uint32_t heldData, heldMap, heldGrass, heldSurf;
static int holding;

// The cart's rates by map header id (pk_nds_field_set_rates), and the map ON last checked against them.
static std::unordered_map<uint32_t, std::pair<uint32_t, uint32_t>> cartRates;
static uint32_t checkedData, checkedMap;
static int checked;

void pk_nds_field_set_rates(const int32_t* triples, int n)
{
    cartRates.clear();
    for (int i = 0; i < n; i++)
        cartRates[(uint32_t) triples[3 * i]] = { (uint32_t) triples[3 * i + 1], (uint32_t) triples[3 * i + 2] };
    checked = 0;
}

// PLAYER_AVATAR_* (constants/player_avatar.h)
enum { AVATAR_WALKING = 0, AVATAR_CYCLING = 1, AVATAR_SURFING = 2 };

static const uint32_t ORIGIN_HEARTGOLD_SIG_OFFSET = 0x4000 + 0x2773C, ORIGIN_HEARTGOLD_SIG = 0x021D11B0;

int pk_nds_origin_heartgold(const uint8_t* rom, uint32_t romLen)
{
    if (!rom || romLen < ORIGIN_HEARTGOLD_SIG_OFFSET + 4 || memcmp(rom + 0xC, "IPKJ", 4) != 0 || rom[0x1E] != 0) return 0;
    const uint8_t* w = rom + ORIGIN_HEARTGOLD_SIG_OFFSET;
    return (uint32_t) (w[0] | w[1] << 8 | w[2] << 16 | (uint32_t) w[3] << 24) == ORIGIN_HEARTGOLD_SIG;
}

const PkNdsFieldGame* pk_nds_field_game_rom(const uint8_t* rom, uint32_t romLen)
{
    if (pk_nds_origin_heartgold(rom, romLen)) return &ORIGIN_HEARTGOLD;
    if (!rom || romLen < 0x20) return 0;
    return pk_nds_field_game((const char*) rom + 0xC, rom[0x1E]);
}

static const PkNdsFieldGame* portGame(const char code[4], int revision);

const PkNdsFieldGame* pk_nds_field_game(const char code[4], int revision)
{
    if (memcmp(code, "CPUE", 4) == 0 && revision == 1) return &PLATINUM_US_REV1;
    if (memcmp(code, "CPUF", 4) == 0 && revision == 0) return &PLATINUM_FR;
    if ((memcmp(code, "IPKE", 4) == 0 || memcmp(code, "IPGE", 4) == 0) && revision == 0) return &HEARTGOLD_US;
    if ((memcmp(code, "IPKD", 4) == 0 || memcmp(code, "IPGD", 4) == 0) && revision == 0) return &HEARTGOLD_DE;
    if ((memcmp(code, "IPKF", 4) == 0 || memcmp(code, "IPGF", 4) == 0) && revision == 0) return &HEARTGOLD_FR;
    if (memcmp(code, "IRBO", 4) == 0 && revision == 0) return &BLACK_US;
    if (memcmp(code, "IRAO", 4) == 0 && revision == 0) return &WHITE_US;
    if (memcmp(code, "IRBF", 4) == 0 && revision == 0) return &BLACK_FR;
    if (memcmp(code, "IRAF", 4) == 0 && revision == 0) return &WHITE_FR;
    if (memcmp(code, "IREO", 4) == 0 && revision == 0) return &BLACK2_US;
    if (memcmp(code, "IRDO", 4) == 0 && revision == 0) return &WHITE2_US;
    return portGame(code, revision);
}

static int inMainRam(uint32_t p) { return p >= 0x02000000u && p < 0x02400000u; }

struct PkNdsTouchApp {
    uint32_t init;
    uint32_t states;
};

struct PkNdsTouchRules {
    const PkNdsFieldGame* game;
    uint32_t startMenuTask;   // Task_StartMenu (Thumb)
    int offBattleInput;       // BattleSystem.battleInput
    int offPanelShown;        // BattleInput.textObj[]'s first pointer: NULL while no panel is drawn
    PkNdsTouchApp touchOnly[4];
    int offMenuInputState;    // FieldSystem.menuInputState: 0 buttons, 1 touch (the last input on a menu screen)
    PkNdsTouchApp topOnly[2]; // menu screens all on the top screen (their touch screen only a picture): no touch screen
    int offFieldTouch;        // FieldSystem's touch screen task (a SysTask, 0 = none): see fieldScriptMenu
};

static const PkNdsTouchRules TOUCH_RULES[] = {
    { &ORIGIN_HEARTGOLD, 0x0203B3E9, 0x19C, 0x4D0, {
        { 0x02076E9D, 0 },                                      // the party
        { 0x023DE0F9, 0 },                                      // the options
    }, 0x10C, {}, 0xD8 },
    { &HEARTGOLD_US, 0x0203BEF1, 0x19C, 0x4D0, {
        { 0x02078E31, 0 },                                      // the party
        { 0x021E5901, 0 },                                      // the options
        { 0x021E5AA1, (1u << 0) | (1u << 2) | (1u << 5) | (1u << 6) },   // the Pokédex (HeartGold)
        { 0x021E5A9D, (1u << 0) | (1u << 2) | (1u << 5) | (1u << 6) },   // the Pokédex (SoulSilver)
    }, 0x10C, {}, 0xD8 },
    // German HeartGold / SoulSilver: the US apps, their overlays 0x20 lower (scripts/port_nds_fns.py, checked headless).
    { &HEARTGOLD_DE, 0x0203BEF1, 0x19C, 0x4D0, {
        { 0x02078E31, 0 },                                      // the party
        { 0x021E58E1, 0 },                                      // the options
        { 0x021E5A81, (1u << 0) | (1u << 2) | (1u << 5) | (1u << 6) },   // the Pokédex (HeartGold)
        { 0x021E5A7D, (1u << 0) | (1u << 2) | (1u << 5) | (1u << 6) },   // the Pokédex (SoulSilver)
    }, 0x10C, {}, 0xD8 },
    // The French carts: the US apps at their French addresses (the ARM9's the same, the overlays 0x20 higher).
    { &HEARTGOLD_FR, 0x0203BEF1, 0x19C, 0x4D0, {
        { 0x02078E31, 0 },                                      // the party
        { 0x021E5921, 0 },                                      // the options
        { 0x021E5AC1, (1u << 0) | (1u << 2) | (1u << 5) | (1u << 6) },   // the Pokédex (HeartGold)
        { 0x021E5ABD, (1u << 0) | (1u << 2) | (1u << 5) | (1u << 6) },   // the Pokédex (SoulSilver)
    }, 0x10C, {}, 0xD8 },
    { &PLATINUM_US_REV1, 0, 0x19C, 0x4D0, {}, 0, {
        { 0x0207E0B9, 0 },   // the party
        { 0x021D0D81, 0 },   // the options
    } },
    { &PLATINUM_FR, 0, 0x19C, 0x4D0, {}, 0, {
        { 0x0207E159, 0 },   // the party
        { 0x021D0F61, 0 },   // the options
    } },
};

static int pageIn(const PkNdsTouchApp* apps, int n, uint32_t (*read32)(uint32_t), uint32_t child)
{
    uint32_t init = read32(child);
    for (int i = 0; i < n; i++) {
        const PkNdsTouchApp& a = apps[i];
        if (!a.init || a.init != init) continue;
        if (!a.states) return 1;
        uint32_t state = read32(child + 0x14);
        return state < 32 && (a.states >> state & 1);
    }
    return 0;
}

static int fieldScriptMenu(const PkNdsTouchRules* t, uint32_t (*read32)(uint32_t), uint32_t fs)
{
    if (!t->offFieldTouch) return 0;
    uint32_t task = read32(fs + t->offFieldTouch);
    uint32_t data = inMainRam(task) ? read32(task + 0x10) : 0;
    if (!inMainRam(data) || (read32(data) & 0xFF) != 3) return 0;
    uint32_t sub = read32(data + 4);
    uint32_t subData = inMainRam(sub) ? read32(sub + 0x10) : 0;
    if (!inMainRam(subData)) return 0;
    uint32_t state = read32(subData);
    return state == 7 || state == 8;
}

// [child]'s app is on a page all on the touch screen.
static int touchOnlyPage(const PkNdsTouchRules* t, uint32_t (*read32)(uint32_t), uint32_t child)
{
    return pageIn(t->touchOnly, 4, read32, child);
}

// [child]'s app is all on the top screen.
static int topOnlyPage(const PkNdsTouchRules* t, uint32_t (*read32)(uint32_t), uint32_t child)
{
    return pageIn(t->topOnly, 2, read32, child);
}

struct PkNdsGen5Touch {
    const PkNdsFieldGame* game;
    uint32_t startMenuEvent;  // the X menu's event function (Thumb)
    int touchOnly[4];         // apps' overlays all on the touch screen (0: none)
    int offScd, offInput, offSubscreen;   // btlv_core -> btlv_scd, btlv_scd -> btlv_input, btlv_scd's opened screen
};

static const PkNdsGen5Touch GEN5_TOUCH[] = {
    { &BLACK_US, 0x0215FD0D, { 91, 111, 68, 0 }, 0x180, 0xB0, 0x98 },
    // White: Black's code, its overlays 0x20 higher (the X menu's function checked in White's capture of the same save).
    { &WHITE_US, 0x0215FD2D, { 91, 111, 68, 0 }, 0x180, 0xB0, 0x98 },
    // The French carts: the X menu's function 0x90 lower (overlay 10 lost 0x10 before it), the rest the same.
    { &BLACK_FR, 0x0215FC7D, { 91, 111, 68, 0 }, 0x180, 0xB0, 0x98 },
    { &WHITE_FR, 0x0215FC9D, { 91, 111, 68, 0 }, 0x180, 0xB0, 0x98 },
    { &BLACK2_US, 0x0215A875, { 165, 186, 140, 0 }, 0x1C4, 0xBC, 0xA4 },
    { &WHITE2_US, 0x0215A8B5, { 165, 186, 140, 0 }, 0x1C4, 0xBC, 0xA4 },
};

// Language ports (gamedata/nds/ports.toml) are each a base cart's tables with its own words; callSet 100/200/300 + n is the n-th port.
struct PortTables {
    std::vector<PkNdsFieldGame> games4, games4p, games5;
    std::vector<PkNdsTouchRules> touch4;
    std::vector<PkNdsGen5Touch> touch5;
};

static const PortTables& ports()
{
    static const PortTables t = [] {
        PortTables p;
        p.games4.reserve(PK_NDS_PORTS4_COUNT);
        p.games4p.reserve(PK_NDS_PORTS4P_COUNT);
        p.games5.reserve(PK_NDS_PORTS5_COUNT);
        for (int i = 0; i < PK_NDS_PORTS4_COUNT; i++) {
            const PkNdsPort4& r = PK_NDS_PORTS4[i];
            PkNdsFieldGame g = HEARTGOLD_US;
            g.name = r.name;
            g.fieldSystemPtr = r.fieldSystemPtr;
            g.battleTemplate = r.battleTemplate;
            g.fieldMapMain = r.fieldMapMain;
            g.currentBgm = r.soundWork + 0xBEBFC;
            g.seqPlayers = r.seqPlayer;
            g.callSet = 100 + i;
            p.games4.push_back(g);
        }
        // Platinum builds: the US rev 1 table, callSet 300 + n (pk_nds_call.cpp's portPlatinumFns).
        for (int i = 0; i < PK_NDS_PORTS4P_COUNT; i++) {
            const PkNdsPort4P& r = PK_NDS_PORTS4P[i];
            PkNdsFieldGame g = PLATINUM_US_REV1;
            g.name = r.name;
            g.fieldSystemPtr = r.fieldSystemPtr;
            g.battleTemplate = r.battleTemplate;
            g.fieldMapMain = r.fieldMapMain;
            g.currentBgm = r.soundSystem + 0xBCD0C;
            g.seqPlayers = r.seqPlayer;
            g.callSet = 300 + i;
            p.games4p.push_back(g);
        }
        for (int i = 0; i < PK_NDS_PORTS5_COUNT; i++) {
            const PkNdsPort5& r = PK_NDS_PORTS5[i];
            PkNdsFieldGame g = r.sequel ? BLACK2_US : BLACK_US;
            g.name = r.name;
            g.fieldSystemPtr = r.gameSystem;
            g.currentBgm = r.bgmStack;
            g.seqPlayers = r.seqPlayer;
            g.callSet = 200 + i;
            g.bgmDepth = r.bgmStack - 0xC;
            p.games5.push_back(g);
        }
        // After both reserves, so these pointers stay put.
        for (int i = 0; i < PK_NDS_PORTS4_COUNT; i++) {
            const PkNdsPort4& r = PK_NDS_PORTS4[i];
            if (!r.startMenu || !r.partyInit || !r.optionsInit || !r.dexInit) continue;
            PkNdsTouchRules t = {};
            t.game = &p.games4[i];
            t.startMenuTask = r.startMenu;
            t.offBattleInput = 0x19C;
            t.offPanelShown = 0x4D0;
            t.touchOnly[0] = { r.partyInit, 0 };
            t.touchOnly[1] = { r.optionsInit, 0 };
            t.touchOnly[2] = { r.dexInit, (1u << 0) | (1u << 2) | (1u << 5) | (1u << 6) };
            t.offMenuInputState = 0x10C;
            t.offFieldTouch = 0xD8;
            p.touch4.push_back(t);
        }
        // Platinum's: no X menu task to follow, HeartGold's battle panels, the party and options as top-screen pages.
        for (int i = 0; i < PK_NDS_PORTS4P_COUNT; i++) {
            const PkNdsPort4P& r = PK_NDS_PORTS4P[i];
            if (!r.partyInit || !r.optionsInit) continue;
            PkNdsTouchRules t = {};
            t.game = &p.games4p[i];
            t.offBattleInput = 0x19C;
            t.offPanelShown = 0x4D0;
            t.topOnly[0] = { r.partyInit, 0 };
            t.topOnly[1] = { r.optionsInit, 0 };
            p.touch4.push_back(t);
        }
        for (int i = 0; i < PK_NDS_PORTS5_COUNT; i++) {
            const PkNdsPort5& r = PK_NDS_PORTS5[i];
            if (!r.startMenuEvent) continue;
            PkNdsGen5Touch t = r.sequel ? PkNdsGen5Touch{ nullptr, 0, { 165, 186, 140, 0 }, 0x1C4, 0xBC, 0xA4 }
                                        : PkNdsGen5Touch{ nullptr, 0, { 91, 111, 68, 0 }, 0x180, 0xB0, 0x98 };
            t.game = &p.games5[i];
            t.startMenuEvent = r.startMenuEvent;
            p.touch5.push_back(t);
        }
        return p;
    }();
    return t;
}

static const PkNdsFieldGame* portGame(const char code[4], int revision)
{
    const PortTables& p = ports();
    for (int i = 0; i < PK_NDS_PORTS4_COUNT; i++)
        if (memcmp(code, PK_NDS_PORTS4[i].code, 4) == 0 && revision == PK_NDS_PORTS4[i].revision) return &p.games4[i];
    for (int i = 0; i < PK_NDS_PORTS4P_COUNT; i++)
        if (memcmp(code, PK_NDS_PORTS4P[i].code, 4) == 0 && revision == PK_NDS_PORTS4P[i].revision) return &p.games4p[i];
    for (int i = 0; i < PK_NDS_PORTS5_COUNT; i++)
        if (memcmp(code, PK_NDS_PORTS5[i].code, 4) == 0 && revision == PK_NDS_PORTS5[i].revision) return &p.games5[i];
    return 0;
}

static const int GEN5_OFF_VIEW = 0x54;
static const int GEN5_OFF_SLIDE = 0x08, GEN5_OFF_PANEL = 0x58, GEN5_OFF_WAITING = 0x60;
static const int GEN5_ACMD_PARTY = 5;
// Switch prompt: panel 4, then the party under the same command with panel 0; KEEP BATTLING leaves the command ~12 frames.
static const int GEN5_ACMD_SWITCH_ASK = 4;
static int gen5SwitchAsked;   // the prompt was up during this GEN5_ACMD_SWITCH_ASK

static const PkNdsGen5Touch* gen5Touch(const PkNdsFieldGame* g)
{
    for (const PkNdsGen5Touch& t : GEN5_TOUCH)
        if (t.game == g) return &t;
    for (const PkNdsGen5Touch& t : ports().touch5)
        if (t.game == g) return &t;
    return nullptr;
}

static int byteAt(uint32_t (*read32)(uint32_t), uint32_t a) { return (int) ((read32(a & ~3u) >> ((a & 3) * 8)) & 0xFF); }

static int gen5BattlePanel(const PkNdsFieldGame* g, const PkNdsGen5Touch* t, uint32_t (*read32)(uint32_t), uint32_t proc,
                           int* panel, int* waiting, int* subscreen)
{
    uint32_t main = read32(proc + g->offProcWork);
    uint32_t client = inMainRam(main) ? read32(main + g->offClient) : 0;
    uint32_t view = inMainRam(client) ? read32(client + GEN5_OFF_VIEW) : 0;
    uint32_t scd = inMainRam(view) ? read32(view + t->offScd) : 0;
    uint32_t input = inMainRam(scd) ? read32(scd + t->offInput) : 0;
    if (!inMainRam(input)) return 0;
    *panel = byteAt(read32, input + GEN5_OFF_PANEL);
    *waiting = byteAt(read32, scd + GEN5_OFF_WAITING) && !read32(input + GEN5_OFF_SLIDE);
    *subscreen = byteAt(read32, scd + t->offSubscreen);
    return 1;
}

static const PkNdsTouchRules* touchRules(const PkNdsFieldGame* g)
{
    for (const PkNdsTouchRules& r : TOUCH_RULES)
        if (r.game == g) return &r;
    for (const PkNdsTouchRules& r : ports().touch4)
        if (r.game == g) return &r;
    return nullptr;
}

// A hack's own battle engine: its touch input handler is set only while the battle waits for a tap.
static uint32_t managedBattleInput(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t))
{
    uint32_t mgr = read32(g->battleManagerPtr);
    uint32_t ui = inMainRam(mgr) ? read32(mgr + g->offBattleUi) : 0;
    return inMainRam(ui) ? read32(ui + g->offUiHandler) : 0;
}

static int battleTouch(const PkNdsFieldGame* g, const PkNdsTouchRules* t, uint32_t (*read32)(uint32_t), uint32_t child)
{
    // Own battle engine: BATTLE BUTTONS cannot steer its panels, so any wait for a tap is the touch screen's.
    if (g->battleManagerPtr) return managedBattleInput(g, read32) ? PK_NDS_FIELD_TOUCH : 0;
    uint32_t bs = read32(child + 0x1C);
    if (!inMainRam(bs)) return 0;
    uint32_t ctx = read32(bs + g->offBattleContext);
    uint32_t input = read32(bs + t->offBattleInput);
    if (inMainRam(input) && read32(input) != bs) return PK_NDS_FIELD_TOUCH | PK_NDS_FIELD_TOUCH_FADES;
    bool panel = inMainRam(input) && inMainRam(read32(input + t->offPanelShown));
    if (inMainRam(ctx) && read32(ctx + g->offCommand) == PK_NDS_BATTLE_SELECTING) {
        uint32_t steps = read32(ctx);
        int step = (int) (steps & 0xFF);
        bool doubles = (read32(bs + g->offBattleContext - 4) & 2) != 0;
        auto choosing = [](int s) { return s <= 10 || s == 15; };
        int second = (int) ((steps >> 16) & 0xFF);
        if (doubles && !choosing(step) && choosing(second)) step = second;
        // Target choice has no BATTLE BUTTONS or panel text (BattleInput +0x4D0 NULL), so the touch screen floats in.
        if (step == 5 || step == 6) return doubles ? PK_NDS_FIELD_TOUCH : 0;
        // The bag / the party: their own screens, faded in and out (the engine waits the fades out).
        if (step >= 7 && step <= 10) return PK_NDS_FIELD_TOUCH | PK_NDS_FIELD_TOUCH_FADES;
        // Commands and moves (1-4), steps between (0-2) and a message wait (15) belong to the battle buttons.
        if (step <= 4 || step == 15) return panel ? PK_NDS_FIELD_TOUCH_BATTLE_MENU : 0;
    }
    return panel ? PK_NDS_FIELD_TOUCH : 0;
}

// An encounter rate: a u32 (Platinum) or a u8 (HeartGold / SoulSilver), read and written through the aligned word.
static uint32_t rateRead(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t), uint32_t a)
{
    if (!g->rateBytes) return read32(a);
    return (read32(a & ~3u) >> ((a & 3) * 8)) & 0xFF;
}

static void rateWrite(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t), void (*write32)(uint32_t, uint32_t),
                      uint32_t a, uint32_t v)
{
    if (!g->rateBytes) { write32(a, v); return; }
    int shift = (a & 3) * 8;
    uint32_t w = read32(a & ~3u);
    write32(a & ~3u, (w & ~(0xFFu << shift)) | ((v & 0xFF) << shift));
}

static void releaseWild(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t), void (*write32)(uint32_t, uint32_t),
                        uint32_t data, uint32_t map)
{
    // Only the struct it changed, still holding the same map's data: a map change reloaded both rates already.
    if (holding && data == heldData && map == heldMap) {
        if (rateRead(g, read32, heldData + g->offGrassRate) == 0) rateWrite(g, read32, write32, heldData + g->offGrassRate, heldGrass);
        if (rateRead(g, read32, heldData + g->offSurfRate) == 0) rateWrite(g, read32, write32, heldData + g->offSurfRate, heldSurf);
    }
    holding = 0;
}

int pk_nds_battle_margins(const PkNdsFieldGame* g) { return g && g->gen != 5; }

int pk_nds_battle_3d(const PkNdsFieldGame* g) { return g && g->gen == 5; }

int pk_nds_battle_selecting(const PkNdsFieldGame* g) { return g && g->battleSelecting ? g->battleSelecting : PK_NDS_BATTLE_SELECTING; }

static const uint32_t NAMING_SCREEN_DISPCNT = 0x00013710;

int pk_nds_field_screen_touch(const PkNdsFieldGame* g, int bits, uint32_t dispCntA)
{
    if (!g || g->gen == 5 || !touchRules(g)) return 0;
    return bits == PK_NDS_FIELD_KNOWN && dispCntA == NAMING_SCREEN_DISPCNT ? PK_NDS_FIELD_TOUCH : 0;
}

// Gen 5: the GameSystem's running proc, or 0.
static uint32_t gen5Proc(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t), uint32_t gs)
{
    uint32_t ps = read32(gs + g->offProcSys);
    if (!inMainRam(ps)) return 0;
    uint32_t proc = read32(ps + g->offCurrentProc);
    return inMainRam(proc) ? proc : 0;
}

static int gen5BattleCommand(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t))
{
    uint32_t gs = read32(g->fieldSystemPtr);
    if (!inMainRam(gs)) return -1;
    uint32_t proc = gen5Proc(g, read32, gs);
    if (!proc || (int) read32(proc + g->offProcOverlay) != g->battleOverlay) return -1;
    uint32_t main = read32(proc + g->offProcWork);
    uint32_t client = inMainRam(main) ? read32(main + g->offClient) : 0;
    uint32_t adapter = inMainRam(client) ? read32(client + g->offAdapter) : 0;
    if (!inMainRam(adapter)) return -1;
    uint32_t a = adapter + g->offAdapterCommand;
    return (int) ((read32(a & ~3u) >> ((a & 3) * 8)) & 0xFF);
}

int pk_nds_gen5_battle_panel(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t), int out[3])
{
    const PkNdsGen5Touch* t = g && g->gen == 5 ? gen5Touch(g) : nullptr;
    uint32_t gs = t ? read32(g->fieldSystemPtr) : 0;
    uint32_t proc = inMainRam(gs) ? gen5Proc(g, read32, gs) : 0;
    if (!proc || (int) read32(proc + g->offProcOverlay) != g->battleOverlay) return 0;
    return gen5BattlePanel(g, t, read32, proc, &out[0], &out[1], &out[2]);
}

// Gen 5 battle touch: commands and moves are the battle buttons' own; bag, party and other panels are the touch screen's.
static int gen5BattleTouch(const PkNdsFieldGame* g, const PkNdsGen5Touch* t, uint32_t (*read32)(uint32_t), uint32_t proc)
{
    int panel = 0, waiting = 0, sub = 0;
    if (!gen5BattlePanel(g, t, read32, proc, &panel, &waiting, &sub)) return 0;
    int command = gen5BattleCommand(g, read32);
    if (command == g->battleSelecting) {
        if (panel == 1 || panel == 2) return waiting ? PK_NDS_FIELD_TOUCH_BATTLE_MENU : 0;
        if (sub == 2 || sub == 3) return PK_NDS_FIELD_TOUCH | PK_NDS_FIELD_TOUCH_FADES;
        // Target choice (panel 3): no BATTLE BUTTONS of ours, so the touch screen floats in.
        return panel >= 3 ? PK_NDS_FIELD_TOUCH : 0;
    }
    if (command == GEN5_ACMD_PARTY) return PK_NDS_FIELD_TOUCH | PK_NDS_FIELD_TOUCH_FADES;
    // The switch prompt's party has no panel and fades in, so KEEP BATTLING's few frames never float anything in.
    if (command != GEN5_ACMD_SWITCH_ASK) gen5SwitchAsked = 0;
    else if (panel == 4) gen5SwitchAsked = 1;
    else if (gen5SwitchAsked && panel == 0) return PK_NDS_FIELD_TOUCH | PK_NDS_FIELD_TOUCH_FADES;
    return panel >= 3 ? PK_NDS_FIELD_TOUCH : 0;
}

static uint32_t heldTable, heldZone5, heldRates[2];
static int holding5;

void pk_nds_field_reset_wild(void)
{
    holding = holding5 = checked = 0;
    gen5SwitchAsked = 0;
}

static void gen5Wild(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t), void (*write32)(uint32_t, uint32_t),
                     uint32_t gd, int wildOff, int* bits);

// Gen 5's field bits: the scene from the running proc, the field map and the event; the form from the GameData.
static int gen5FieldState(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t), void (*write32)(uint32_t, uint32_t),
                          int wildOff)
{
    int bits = PK_NDS_FIELD_KNOWN;
    uint32_t gs = read32(g->fieldSystemPtr);
    if (!inMainRam(gs)) return bits;   // the title screen, the intro
    uint32_t proc = gen5Proc(g, read32, gs);
    if (!proc) return bits;
    int overlay = (int) read32(proc + g->offProcOverlay);
    uint32_t fieldMap = read32(gs + g->offFieldMap);
    uint32_t event = read32(gs + g->offEvent);
    const PkNdsGen5Touch* touch = gen5Touch(g);
    if (overlay == g->battleOverlay)
        return bits | PK_NDS_FIELD_BATTLE | PK_NDS_FIELD_LOCKED | (touch ? gen5BattleTouch(g, touch, read32, proc) : 0);
    gen5SwitchAsked = 0;
    if (overlay != g->fieldOverlay || !inMainRam(fieldMap)) {
        bits |= PK_NDS_FIELD_MENU | PK_NDS_FIELD_LOCKED;
        if (touch) {
            bits |= PK_NDS_FIELD_TOUCH;
            for (int o : touch->touchOnly) if (o && o == overlay) bits |= PK_NDS_FIELD_TOUCH_ONLY;
        }
        return bits;
    }
    bits |= PK_NDS_FIELD_SCREEN;
    // A script, a text box, the X menu (drawn on the touch screen over the field), a warp: each runs as an event.
    if (event) bits |= PK_NDS_FIELD_LOCKED | PK_NDS_FIELD_TEXT;
    // The X menu, or what it runs on the field (the save's prompt: two events under it).
    if (touch && inMainRam(event)) {
        uint32_t e = event;
        for (int depth = 0; depth < 3 && inMainRam(e); depth++, e = read32(e)) {
            if (read32(e + 4) == touch->startMenuEvent) { bits |= PK_NDS_FIELD_TOUCH; break; }
        }
    }
    uint32_t gd = read32(gs + g->offGameData);
    if (!inMainRam(gd)) return bits;
    uint32_t form = read32(gd + g->offMoveForm);
    bits |= PK_NDS_FIELD_AVATAR;
    if (form == AVATAR_CYCLING) bits |= PK_NDS_FIELD_BIKE;
    if (form == AVATAR_SURFING) bits |= PK_NDS_FIELD_SURF;
    if (write32) gen5Wild(g, read32, write32, gd, wildOff, &bits);
    return bits;
}

static void gen5Wild(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t), void (*write32)(uint32_t, uint32_t),
                     uint32_t gd, int wildOff, int* bits)
{
    uint32_t ev = read32(gd + g->offEventData);
    if (!inMainRam(ev)) return;
    uint32_t table = ev + g->offEncounterRates;
    uint32_t zone = read32(gd + g->offZone) & 0xFFFF;
    uint32_t w0 = read32(table), w1 = read32(table + 4);
    if (holding5 && (table != heldTable || zone != heldZone5)) holding5 = 0;   // a new zone loaded its own table
    if (wildOff) {
        if (!holding5) {
            heldTable = table;
            heldZone5 = zone;
            heldRates[0] = w0;
            heldRates[1] = w1 & 0x00FFFFFFu;
            holding5 = 1;
        }
        checked = 0;
        if (w0) write32(table, 0);
        if (w1 & 0x00FFFFFFu) write32(table + 4, w1 & 0xFF000000u);
    } else {
        if (holding5 && table == heldTable && zone == heldZone5 && !w0 && !(w1 & 0x00FFFFFFu)) {
            write32(table, heldRates[0]);
            write32(table + 4, (w1 & 0xFF000000u) | heldRates[1]);
        }
        holding5 = 0;
        // A zone still at 0 where the cart has rates is a hold lost to a resume state, so restore the cart's rates.
        if (!checked || table != checkedData || zone != checkedMap) {
            auto it = cartRates.find(zone);
            if (it != cartRates.end() && !w0 && !(w1 & 0x00FFFFFFu) && (it->second.first || it->second.second)) {
                write32(table, it->second.first);
                write32(table + 4, (w1 & 0xFF000000u) | (it->second.second & 0x00FFFFFFu));
            }
            checked = 1;
            checkedData = table;
            checkedMap = zone;
        }
    }
    if (holding5) *bits |= PK_NDS_FIELD_WILD_HELD;
}

int pk_nds_bgm_settle(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t))
{
    if (!g || !g->seqPlayers) return 0x7F00;
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t p = g->seqPlayers + i * 0x44;
        if ((read32(p + 0x2C) & 0xFF) && (int32_t) read32(p + 0x24) < (int32_t) read32(p + 0x28)) return -1;
    }
    if (!g->bgmDepth) return 0x7F00;   // Gen 4: no song's player read, so always full volume
    uint32_t depth = read32(g->bgmDepth);
    if (depth > 7) return -1;
    uint32_t handle = g->currentBgm + 0x1C * depth + 4;
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t p = g->seqPlayers + i * 0x44;
        if (read32(p) != handle) continue;
        uint32_t status = read32(p + 0x2C);
        if (!(status & 0xFF) || (status & 0xFF0000)) return -1;
        uint32_t target = read32(p + 0x20) & 0xFFFF;
        return (int) ((i << 16) | target);
    }
    return -1;
}

int pk_nds_battle_command(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t))
{
    if (g && g->gen == 5) return gen5BattleCommand(g, read32);
    if (g && g->battleManagerPtr) {
        uint32_t fs = read32(g->fieldSystemPtr);
        uint32_t pm = inMainRam(fs) ? read32(fs + g->offProcessManager) : 0;
        uint32_t child = inMainRam(pm) ? read32(pm + 4) : 0;
        if (!inMainRam(child) || read32(child) != read32(g->battleTemplate)) return -1;
        return managedBattleInput(g, read32) ? PK_NDS_BATTLE_SELECTING : 0;
    }
    if (!g || !g->offBattleContext) return -1;
    uint32_t fs = read32(g->fieldSystemPtr);
    if (!inMainRam(fs)) return -1;
    uint32_t pm = read32(fs + g->offProcessManager);
    if (!inMainRam(pm)) return -1;
    uint32_t child = read32(pm + 4);
    if (!inMainRam(child) || read32(child) != read32(g->battleTemplate)) return -1;
    // The battle's OverlayManager: its data (+0x1C) is the BattleSystem.
    uint32_t bs = read32(child + 0x1C);
    if (!inMainRam(bs)) return -1;
    uint32_t ctx = read32(bs + g->offBattleContext);
    if (!inMainRam(ctx)) return -1;
    uint32_t c = read32(ctx + g->offCommand);
    return c < 64 ? (int) c : -1;
}

int pk_nds_field_state(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t), void (*write32)(uint32_t, uint32_t),
                       int wildOff)
{
    if (!g) return 0;
    if (g->gen == 5) return gen5FieldState(g, read32, write32, wildOff);
    int bits = PK_NDS_FIELD_KNOWN;
    uint32_t fs = read32(g->fieldSystemPtr);
    if (!inMainRam(fs)) return bits;   // title screen, the intro: no overworld at all
    uint32_t pm = read32(fs + g->offProcessManager);
    if (!inMainRam(pm)) return bits;
    uint32_t parent = read32(pm), child = read32(pm + 4), pause = read32(pm + 8);
    uint32_t task = read32(fs + g->offTask);
    int running = read32(fs + g->offRunningFieldMap) != 0;
    const PkNdsTouchRules* touch = touchRules(g);
    if (inMainRam(child)) {
        // The battle's child process starts from gBattleApplicationTemplate (its template is copied in whole).
        int battle = read32(child) == read32(g->battleTemplate);
        bits |= battle ? PK_NDS_FIELD_BATTLE : PK_NDS_FIELD_MENU;
        // (A top-screen page wants no touch screen: the game alone, not side by side.)
        if (touch) bits |= battle ? battleTouch(g, touch, read32, child)
                         : topOnlyPage(touch, read32, child) ? PK_NDS_FIELD_TOP_ONLY
                         : PK_NDS_FIELD_TOUCH | (touchOnlyPage(touch, read32, child) ? PK_NDS_FIELD_TOUCH_ONLY : 0);
        return bits | PK_NDS_FIELD_LOCKED;
    }
    if (inMainRam(parent) && running) bits |= PK_NDS_FIELD_SCREEN;
    // The field's own input runs only with no task and no pause; scripts, text boxes, warps and the X menu hold a task.
    if (task || pause || !running) {
        bits |= PK_NDS_FIELD_LOCKED;
        if (task && running) bits |= PK_NDS_FIELD_TEXT;
    }
    // The X menu (HeartGold / SoulSilver: on the touch screen): its field task.
    if (touch && touch->startMenuTask && inMainRam(task) && read32(task + 4) == touch->startMenuTask) bits |= PK_NDS_FIELD_TOUCH;
    // A script's touch-screen menu (PC, move tutor) floats in like the X menu.
    else if (touch && task && running && fieldScriptMenu(touch, read32, fs)) bits |= PK_NDS_FIELD_TOUCH;
    // WILD ENCOUNTERS: the current map's rates, held at 0 while it's off.
    uint32_t data = read32(fs + g->offMapHeaderData);
    uint32_t loc = read32(fs + g->offLocation);
    uint32_t map = inMainRam(loc) ? read32(loc) : 0xFFFFFFFFu;
    if (write32 && inMainRam(data) && inMainRam(loc)) {
        if (holding && (data != heldData || map != heldMap)) holding = 0;   // a new map: its own rates were loaded
        if (wildOff) {
            uint32_t grass = rateRead(g, read32, data + g->offGrassRate), surf = rateRead(g, read32, data + g->offSurfRate);
            if (!holding) {
                heldData = data;
                heldMap = map;
                heldGrass = grass;
                heldSurf = surf;
                holding = 1;
            }
            checked = 0;
            if (grass) rateWrite(g, read32, write32, data + g->offGrassRate, 0);
            if (surf) rateWrite(g, read32, write32, data + g->offSurfRate, 0);
        } else {
            if (holding) releaseWild(g, read32, write32, data, map);
            // Rates still at 0 where the cart has some are a hold lost to a resume state, so restore the cart's own.
            if (!checked || data != checkedData || map != checkedMap) {
                auto it = cartRates.find(map);
                if (it != cartRates.end()) {
                    if (it->second.first && rateRead(g, read32, data + g->offGrassRate) == 0)
                        rateWrite(g, read32, write32, data + g->offGrassRate, it->second.first);
                    if (it->second.second && rateRead(g, read32, data + g->offSurfRate) == 0)
                        rateWrite(g, read32, write32, data + g->offSurfRate, it->second.second);
                }
                checked = 1;
                checkedData = data;
                checkedMap = map;
            }
        }
        if (holding) bits |= PK_NDS_FIELD_WILD_HELD;
    }
    uint32_t avatar = read32(fs + g->offPlayerAvatar);
    if (inMainRam(avatar)) {
        uint32_t state = read32(avatar + g->offAvatarState);
        bits |= PK_NDS_FIELD_AVATAR;
        if (state == AVATAR_CYCLING) bits |= PK_NDS_FIELD_BIKE;
        if (state == AVATAR_SURFING) bits |= PK_NDS_FIELD_SURF;
    }
    return bits;
}

// The X menu closes itself after a touch-left screen, so the closing fade sets buttons mode to bring it back.
void pk_nds_field_keep_start_menu(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t), void (*write32)(uint32_t, uint32_t))
{
    const PkNdsTouchRules* t = touchRules(g);
    if (!t || !t->offMenuInputState || !write32) return;
    uint32_t fs = read32(g->fieldSystemPtr);
    if (!inMainRam(fs)) return;
    uint32_t task = read32(fs + g->offTask);
    if (!inMainRam(task) || read32(task + 4) != t->startMenuTask) return;
    if (read32(fs + t->offMenuInputState) != 0) write32(fs + t->offMenuInputState, 0);
}
