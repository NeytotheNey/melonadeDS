// Copied from PokeDaisy's app/src/main/cpp/nds/pk_nds_field.h (https://gitlab.com/pokedaisy/pokedaisy, commit 69f5b1ea), GNU GPL 3.0.
// PokeDaisy, Copyright (C) 2026 Lidor Itzhari. Unchanged below this header.
// Kept as close to verbatim as possible so fixes can be diffed both ways; melonadeDS adapts it in GameState.cpp.

// The DS games' field read: what the overworld is doing this frame; portable, reads memory through a callback.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Where one DS game keeps its field state. */
typedef struct PkNdsFieldGame {
    const char* name;
    uint32_t fieldSystemPtr;   // sFieldSystem: the FieldSystem, NULL outside the overworld's process
    uint32_t battleTemplate;   // gBattleApplicationTemplate: the battle's child process copies its init function
    int offProcessManager;     // FieldSystem.processManager: FieldProcessManager { parent, child, pause, kill }
    int offTask;               // FieldSystem.task: a field task (a script, a warp, a menu's own task), NULL when free
    int offPlayerAvatar;       // FieldSystem.playerAvatar
    int offRunningFieldMap;    // FieldSystem.runningFieldMap: the field map is up and drawing
    int offAvatarState;        // PlayerAvatar.playerAvatarState: PLAYER_AVATAR_WALKING / _CYCLING / _SURFING / ...
    int offMapHeaderData;      // FieldSystem.mapHeaderData: the map's events and its WildEncounters, loaded on entering it
    int offGrassRate;          // MapHeaderData.wildEncounters.grassEncounters.encounterRate (0 = no random encounter)
    int offSurfRate;           // ... .surfEncounters.encounterRate
    int offLocation;           // FieldSystem.location: Location { mapHeaderID, ... }
    uint32_t fieldMapMain;     // gFieldMapTemplate.main (Thumb): the field map's per-frame function, where pk_nds_call hooks in
    uint32_t currentBgm;       // sSoundSystem.currentBGM (u16): the song playing (STEADY FF music starts again on a new one)
    uint32_t seqPlayers;       // NitroSystem's sSeqPlayer[16] (NNSSndSeqPlayer, 0x44 bytes): a volume fade running (STEADY waits it out)
    int rateBytes;             // the encounter rates are u8s (HeartGold / SoulSilver's EncounterData), not Platinum's u32s
    int callSet;               // pk_nds_call's function set id (0 none, 1 to 7 per game, 8 to 10 French ports, 100+ language ports)
    int offBattleContext;      // BattleSystem.ctx (the battle process's data is the BattleSystem), 0 = unknown
    int offCommand;            // BattleContext.command: the battle controller's step (constants/battle.h's CONTROLLER_COMMAND_*)
    // Gen 5 has no FieldSystem: fieldSystemPtr is the GameSystem pointer and the scene comes from its running proc.
    int gen;                   // 5 for Gen 5; 0 = Gen 4
    int offProcSys;            // GameSystem's GFL proc system; its running proc at offCurrentProc
    int offCurrentProc;
    int offProcOverlay;        // the proc's overlay id: fieldOverlay / battleOverlay, anything else an app (the party, the bag, ...)
    int fieldOverlay;
    int battleOverlay;
    int offFieldMap;           // GameSystem's field map work: NULL while a full-screen app or a battle runs
    int offEvent;              // GameSystem's running GMEVENT: NULL when the field is free (a script, a menu, a warp hold one)
    int offProcWork;           // the battle proc's work: the battle's main module
    int offClient;             // main module -> client 0 (the player's)
    int offAdapter;            // client -> its adapter
    int offAdapterCommand;     // adapter's command byte (BTL_ACMD_*)
    int battleSelecting;       // the command while the player chooses (Gen 4: PK_NDS_BATTLE_SELECTING)
    int textBg;                // engine A's BG the field text box is drawn on (0 = Gen 4's BG3)
    int offGameData;           // GameSystem -> GameData
    int offZone;               // GameData's player record: the zone (u16) the player is on, live
    int offMoveForm;           // GameData: the player's form (0 walking, 1 cycling, 2 surfing)
    int offEventData;          // GameData -> the zone's event data, which holds the zone's encounter table inline
    int offEncounterRates;     // the event data's encounter table: 7 rate bytes (grass, dark grass, rustling grass,
                               // surf, rippling surf, fishing, rippling fishing)
    uint32_t bgmDepth;         // the BGM stack's depth (u32); currentBgm is its first entry's song, 0x1C an entry
    // A hack's own battle engine: a manager whose touch controller is at offBattleUi and input handler at offUiHandler; 0 = HeartGold's.
    uint32_t battleManagerPtr;
    int offBattleUi;
    int offUiHandler;
} PkNdsFieldGame;

// pk_wide.h's PK_FIELD_* bits, which the engine already reads, plus two the DS sets:
#define PK_NDS_FIELD_KNOWN 1
#define PK_NDS_FIELD_LOCKED 2
#define PK_NDS_FIELD_BATTLE 4
#define PK_NDS_FIELD_TEXT 8
#define PK_NDS_FIELD_BIKE 16
#define PK_NDS_FIELD_WILD_HELD 32
#define PK_NDS_FIELD_SURF 64
#define PK_NDS_FIELD_AVATAR 128
/** The overworld itself is on screen (the field map process runs, no child process over it). */
#define PK_NDS_FIELD_SCREEN 256
/** A menu screen (the party, the bag, the Pokédex, ...) runs over the field as its child process. */
#define PK_NDS_FIELD_MENU 512
/** A battle waits for the player's command (pk_nds_battle_command is PK_NDS_BATTLE_SELECTING): SMART FF's 1x. */
#define PK_NDS_FIELD_BATTLE_INPUT 1024
/** The game wants its touch screen now, so one screen's DS LAYOUT floats it over the game. */
#define PK_NDS_FIELD_TOUCH 2048
/** A battle's command or move panel is on the touch screen (BATTLE BUTTONS take its place where they can). */
#define PK_NDS_FIELD_TOUCH_BATTLE_MENU 4096
/** A menu screen whose page is all on the touch screen: it floats in alone, not beside the top screen. */
#define PK_NDS_FIELD_TOUCH_ONLY 8192
/** The wanted touch screen is a new one the game fades in first, so float it in after the fade. */
#define PK_NDS_FIELD_TOUCH_FADES 16384
/** The top screen / the touch screen is one colour (black between scenes, a fade's end; pk_nds.cpp's oneColour). */
#define PK_NDS_FIELD_DARK_TOP 32768
#define PK_NDS_FIELD_DARK_BOTTOM 65536
/** A menu screen all on the top screen with only a picture on touch: one screen's layout keeps the game alone. */
#define PK_NDS_FIELD_TOP_ONLY 131072

#ifdef __cplusplus
}
namespace melonDS { class NDS; }
/** Count of top-screen BG3 map entries with a tile in the 24 visible rows; a field task alone is not a text box. */
int pk_nds_bg3_tiles(melonDS::NDS* nds, int bg = 3);
extern "C" {
#endif

/** The table entry for this cart (its header's game code and revision), or NULL. */
const PkNdsFieldGame* pk_nds_field_game(const char code[4], int revision);

/** The table entry for this cart from its header (and its code for a hack sharing a retail header), or NULL. */
const PkNdsFieldGame* pk_nds_field_game_rom(const uint8_t* rom, uint32_t romLen);

/** The cart is Origin HeartGold's build these tables were taken from (an IPKJ header with its code where it was mapped). */
int pk_nds_origin_heartgold(const uint8_t* rom, uint32_t romLen);

/** The battle controller's step (BattleContext.command: CONTROLLER_COMMAND_*) while a battle runs, else -1. */
int pk_nds_battle_command(const PkNdsFieldGame* game, uint32_t (*read32)(uint32_t addr));
/** Gen 5 battle touch screen as the touch rules read it: panel kind, takes taps, opened screen; 0 when no panel. */
int pk_nds_gen5_battle_panel(const PkNdsFieldGame* game, uint32_t (*read32)(uint32_t addr), int out[3]);

/** CONTROLLER_COMMAND_SELECTION_SCREEN_INPUT: the battle waits for the player's command, move or target. */
#define PK_NDS_BATTLE_SELECTING 5

/** EXPAND carries [game]'s battles into the margins; not Black's, where the carried HP boxes streaked. */
int pk_nds_battle_margins(const PkNdsFieldGame* game);

/** [game]'s battle is all 3D, so EXPAND draws its margins like the overworld's. */
int pk_nds_battle_3d(const PkNdsFieldGame* game);

/** [game]'s battle command while the player chooses (Gen 4's PK_NDS_BATTLE_SELECTING; Gen 5's adapter has its own). */
int pk_nds_battle_selecting(const PkNdsFieldGame* game);

/** Touch screen a Gen 4 game wants before the overworld exists (naming screens), known by engine A's DISPCNT. */
int pk_nds_field_screen_touch(const PkNdsFieldGame* game, int bits, uint32_t dispCntA);

int pk_nds_bgm_settle(const PkNdsFieldGame* game, uint32_t (*read32)(uint32_t addr));

/** The cart's own grass and surf rates by map id as [map, grass, surf] triples, used to restore rates after a lost hold; emu thread. */
void pk_nds_field_set_rates(const int32_t* triples, int n);

/** Forget the previous RAM image's held rates after reset or state load (emulator thread). */
void pk_nds_field_reset_wild(void);

/** This frame's bits for [game] via [read32]; with [wildOff] the map's encounter rates are held at 0 through [write32]. */
int pk_nds_field_state(const PkNdsFieldGame* game, uint32_t (*read32)(uint32_t addr),
                       void (*write32)(uint32_t addr, uint32_t value), int wildOff);

/** DS LAYOUT on one screen: brings the X menu back after a touch-closed screen; call on the closing fade. */
void pk_nds_field_keep_start_menu(const PkNdsFieldGame* g, uint32_t (*read32)(uint32_t), void (*write32)(uint32_t, uint32_t));

#ifdef __cplusplus
}
#endif
