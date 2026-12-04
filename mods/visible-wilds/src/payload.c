// Visible wild Pokémon for Pokémon White 2 (US/EU, IRDO rev 0): code injected into main RAM by visible_wilds.lua.
//
// The Lua script copies this payload to 0x023C0000 (above the main arena's end at 0x023A8B04, a part of RAM the game
// never allocates) and points the grid field's per-frame event check at vw_hook: the BL to EventTrainerEye_CheckAll in
// FieldEventProvider_Grid_CheckForEvent. vw_hook spawns wandering Pokémon around the player as field actors, and
// returns a wild battle event when the player walks into one; otherwise it calls EventTrainerEye_CheckAll as the game
// would have.
//
// In the wild mode a Pokémon only spawns on a tile where the game itself could start a random encounter (tall grass,
// cave floors and the like, not water), and the game's own encounter roll for that tile picks it: the zone's table,
// the season, swarms, the lead's abilities and repels all count, as they would for a random battle.
//
// Addresses and layouts come from the pokebw2 decomp (github.com/fuddlesworth/pokebw2, config/w2_us), which matches
// the ROM byte for byte. Game functions are Thumb, so each is called through a pointer with bit 0 set.

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed short s16;
typedef signed int s32;
typedef s32 fx32;

typedef struct Field Field;
typedef struct MMSystem MMSystem;
typedef struct FieldActor FieldActor;
typedef struct FieldPlayer FieldPlayer;
typedef struct GameEvent GameEvent;
typedef struct WalkingPokemonData WalkingPokemonData;
typedef struct FieldWeather FieldWeather;

typedef struct {
    fx32 x, y, z;
} VecFx32;

// map_attribute.h
typedef struct {
    s16 normal[3];
    u16 pad06;
    u32 tileType;
    fx32 height;
} MapTerrainBuf;

// actor.h: ZoneNPC with its grid position (the union is padded past the rail position's size)
typedef struct {
    u16 uid;
    u16 modelId;
    u16 moveCode;
    u16 evType;
    u16 spawnFlag;
    u16 scriptId;
    u16 direction;
    u16 userParam[3];
    u16 areaW;
    u16 areaH;
    u32 isRail;
    u16 x;
    u16 z;
    s32 y;
    u32 pad[2];
} ZoneNPC;

// encounter.h: the start of EncounterData, the encounter rate of each ENCTYPE_ (0 for none)
typedef struct {
    u8 userData[7];
} EncounterData;

// encounter.h
typedef struct {
    Field *field;
    void *gsys;
    void *gameData;
    EncounterData *encounterData;
} EncounterSystem;

// encounter_pokemon_set.h
typedef struct {
    u16 species;
    u16 item;
    u8 level;
    u8 form;
    u8 shinyLock;
    u8 hiddenAbility;
    u8 padding8[8];
    u8 sex;
    u8 padding11[3];
} WildPkmParam;

// EncounterManager is about 0x2C bytes; this is room for it with some to spare
typedef struct {
    u32 words[24];
} EncounterManagerBuf;

#define CALL(addr, type) ((type)((addr) | 1))

#define Field_GetActorSystem CALL(0x021804f8, MMSystem * (*)(Field *))
#define Field_GetEncounterSystem CALL(0x02180564, EncounterSystem * (*)(Field *))
#define Field_GetPlayerStateZoneID CALL(0x02180518, u16(*)(Field *))
#define Field_GetPlayer CALL(0x02180530, FieldPlayer * (*)(Field *))
#define Field_GetWeatherSystem CALL(0x021804e8, FieldWeather * (*)(Field *))
#define FieldWeather_GetWeatherId CALL(0x02199260, u16(*)(FieldWeather *))
#define GCTX_HIDGetHeldKeys CALL(0x0203df4c, u32(*)(void))
#define FieldPlayer_GetMoveDirectionByKey CALL(0x0219a610, u16(*)(FieldPlayer *, u32))
#define EventTrainerEye_CheckAll CALL(0x021a5d6c, GameEvent * (*)(Field *))
#define FindFieldActor CALL(0x02167a54, FieldActor * (*)(MMSystem *, u16))
#define CreateNewActorByEntity CALL(0x02166818, FieldActor * (*)(MMSystem *, const ZoneNPC *, u32, void *))
#define DeleteActor CALL(0x02166980, void (*)(FieldActor *))
#define GetGPositionX CALL(0x021672e8, s16(*)(FieldActor *))
#define GetGPositionZ CALL(0x02167318, s16(*)(FieldActor *))
#define GetMModelWPositionPtr CALL(0x02167334, VecFx32 * (*)(FieldActor *))
#define GetActorFaceDirection CALL(0x021670b8, u16(*)(FieldActor *))
#define GetTerrainAtPositionByActor CALL(0x0215e8cc, u32(*)(FieldActor *, const VecFx32 *, MapTerrainBuf *))
#define CheckActorNewPositionOtherActorCollision CALL(0x0215e538, u32(*)(FieldActor *, s16, s16, s16))
#define MapTile_BlocksCollision CALL(0x021a2a58, u32(*)(u32))
#define FieldEncounter_DecideTypeByTerrain CALL(0x021a1b54, int (*)(u32, u32))
#define CreateEncounterManager CALL(0x021a0a5c, void (*)(EncounterManagerBuf *, void *, int, u32, u16))
#define FieldEncounter_GenWilds CALL(0x021a0c78, int (*)(EncounterData *, EncounterManagerBuf *, u16, WildPkmParam *))
#define LoadWalkingPokemonData CALL(0x02030404, WalkingPokemonData * (*)(u32))
#define FreeWalkingPokemonData CALL(0x0203044c, void (*)(WalkingPokemonData *))
#define GetPokemonFieldOBJCODE CALL(0x02030464, u16(*)(WalkingPokemonData *, u16, u16, u16))
#define GetFieldPokemonActorLUTIndex_ CALL(0x020304a8, u32(*)(WalkingPokemonData *, u16, u16, u16))
#define EventWildBattleCall_CreateStatic CALL(0x021a1914, GameEvent * (*)(EncounterSystem *, u16, u8, u8, u16))
#define GameEvent_GetData CALL(0x02016edc, void *(*)(GameEvent *))

// event_battle.c's EventWildBattleCallWork, up to callerReturns
typedef struct {
    void *gsys;
    void *setup;
    // Whether the caller returns to the field itself and handles a loss. EventWildBattleCall_CreateStatic sets it, as
    // the scripts that call it fade the field back in themselves; a random encounter clears it, so the event fades in
    // after a win, capture or escape, and whites out on a loss
    u8 callerReturns;
} EventWildBattleCallWork;

#define ACTOR_UID_PLAYER 0xff
#define HEAPID_FIELD_MAP 0x15
#define MOVE_CODE_WALK_RANDOM 3
#define WALKING_POKEMON_INDEX_NONE 0xffff
#define ENCOUNTER_MODE_NORMAL 0
#define ENCTYPE_GRASS 0
#define ENCTYPE_GRASS_RARE 1
#define DIR_UP 0
#define DIR_DOWN 1
#define DIR_LEFT 2
#define DIR_RIGHT 3
#define FX32_ONE 0x1000
#define GRID_CENTER(n) ((n) * (16 * FX32_ONE) + 8 * FX32_ONE)
#define POSITION_TO_GRID(pos) ((s16)(((pos) >> 4) / FX32_ONE))

// Our actors' UIDs: 0xE8 up. The Hidden Grottoes use 0xE0, the follower 0xF2, the player 0xFF
#define VW_UID_BASE 0xe8
#define VW_MAX_SLOTS 8
#define VW_MAX_CANDIDATES 16
#define VW_MAGIC 0x444c5756 // "VWLD"
#define VW_VERSION 3
// About half a second of field time (the hook runs at 30 a second) after a battle
#define VW_GRACE_TICKS 15

enum {
    VW_MODE_WILD,  // the zone's encounters, on encounter tiles
    VW_MODE_TEST,  // the Lua script's list, on any walkable tile
};

// Shared with visible_wilds.lua, which reads and writes it at fixed offsets: keep the two in step
typedef struct {
    u32 magic;                         // 0x00 VW_MAGIC once the payload is in place
    u32 version;                       // 0x04
    u32 enabled;                       // 0x08 Lua: 0 or 1
    u32 wanted;                        // 0x0C Lua: how many Pokémon to keep around (up to VW_MAX_SLOTS)
    u32 spawnDelay;                    // 0x10 Lua: hook calls between spawns
    u32 despawnRange;                  // 0x14 Lua: tiles from the player past which one is taken away
    u32 candidates;                    // 0x18 Lua, test mode: how many entries of species/level are set
    u16 species[VW_MAX_CANDIDATES];    // 0x1C Lua, test mode
    u8 level[VW_MAX_CANDIDATES];       // 0x3C Lua, test mode
    // What the payload reports
    u32 ticks;                         // 0x4C
    u32 rng;                           // 0x50
    u16 cooldown;                      // 0x54 hook calls until the next spawn
    u16 grace;                         // 0x56 hook calls until walking into one can start a battle again
    s16 px, pz;                        // 0x58
    u16 pdir, zone;                    // 0x5C
    u32 spawns;                        // 0x60
    u32 battles;                       // 0x64
    u32 noModel;                       // 0x68 rolls whose species has no field model
    u32 noTile;                        // 0x6C spawn tries that found no tile
    u32 lastTile;                      // 0x70
    u16 active;                        // 0x74 bit i: slot i has an actor
    u16 moveDir;                       // 0x76 where the keys push the player, or something else for nowhere
    u16 slotSpecies[VW_MAX_SLOTS];     // 0x78
    u8 slotLevel[VW_MAX_SLOTS];        // 0x88
    s16 slotX[VW_MAX_SLOTS];           // 0x90
    s16 slotZ[VW_MAX_SLOTS];           // 0xA0
    u32 mode;                          // 0xB0 Lua: VW_MODE_
    u8 slotForm[VW_MAX_SLOTS];         // 0xB4
    u32 noRoll;                        // 0xBC encounter rolls that gave nothing (repel, no table)
    u16 lastNoModel;                   // 0xC0 the last species rolled that has no field model
    u16 pad;                           // 0xC2
} VWState;

_Static_assert(sizeof(VWState) == 0xC4, "VWState layout is shared with the Lua script");

__attribute__((section(".vwstate"), used)) VWState vw = { VW_MAGIC, VW_VERSION };

void *memset(void *dst, int value, unsigned int size) {
    u8 *p = dst;
    while (size--) {
        *p++ = (u8)value;
    }
    return dst;
}

static int iabs(int v) {
    return v < 0 ? -v : v;
}

static u32 rnd(void) {
    vw.rng = vw.rng * 1103515245u + 12345u;
    return vw.rng >> 16;
}

// A random number from 0 to n - 1 without a division (ARMv5 has none and we link no runtime)
static int rndBelow(int n) {
    return (int)((rnd() * (u32)n) >> 16);
}

// The object code of a species' field model, or -1 when the ROM has none for it
static int lookupObjCode(u16 species, u16 form) {
    WalkingPokemonData *data = LoadWalkingPokemonData(HEAPID_FIELD_MAP);
    int objCode = -1;
    u16 sex;

    for (sex = 0; sex < 2 && objCode < 0; sex++) {
        if (GetFieldPokemonActorLUTIndex_(data, species, sex, form) != WALKING_POKEMON_INDEX_NONE) {
            objCode = GetPokemonFieldOBJCODE(data, species, sex, form);
        } else if (form != 0 && GetFieldPokemonActorLUTIndex_(data, species, sex, 0) != WALKING_POKEMON_INDEX_NONE) {
            objCode = GetPokemonFieldOBJCODE(data, species, sex, 0);
        }
    }
    FreeWalkingPokemonData(data);
    return objCode;
}

// Picks what spawns on a tile: from the test list, or by the game's own encounter roll for the tile's kind of
// encounter. FALSE when nothing can spawn there
static int rollPokemon(Field *field, u32 tileType, WildPkmParam *out) {
    EncounterSystem *encounters;
    EncounterManagerBuf manager;
    WildPkmParam params[2];
    int encounterType;

    memset(out, 0, sizeof(*out));
    if (vw.mode == VW_MODE_TEST) {
        int candidate;

        if (vw.candidates == 0) {
            return 0;
        }
        candidate = rndBelow(vw.candidates > VW_MAX_CANDIDATES ? VW_MAX_CANDIDATES : (int)vw.candidates);
        out->species = vw.species[candidate];
        out->level = vw.level[candidate];
        return 1;
    }

    encounterType = FieldEncounter_DecideTypeByTerrain(tileType, ENCOUNTER_MODE_NORMAL);
    if (encounterType != ENCTYPE_GRASS && encounterType != ENCTYPE_GRASS_RARE) {
        return 0;
    }
    encounters = Field_GetEncounterSystem(field);
    if (encounters->encounterData == 0 || encounters->encounterData->userData[encounterType] == 0) {
        return 0;
    }
    memset(&manager, 0, sizeof(manager));
    memset(params, 0, sizeof(params));
    CreateEncounterManager(&manager, encounters->gameData, encounterType, ENCOUNTER_MODE_NORMAL,
                           FieldWeather_GetWeatherId(Field_GetWeatherSystem(field)));
    if (FieldEncounter_GenWilds(encounters->encounterData, &manager, vw.zone, params) == 0 || params[0].species == 0) {
        vw.noRoll++;
        return 0;
    }
    *out = params[0];
    return 1;
}

static int spawnSlot(Field *field, MMSystem *mm, FieldActor *player, int slot) {
    VecFx32 *playerPos = GetMModelWPositionPtr(player);
    int tries;

    for (tries = 0; tries < 12; tries++) {
        int dx = rndBelow(13) - 6;
        int dz = rndBelow(11) - 5;
        s16 gx = (s16)(vw.px + dx);
        s16 gz = (s16)(vw.pz + dz);
        VecFx32 pos;
        MapTerrainBuf terrain;
        WildPkmParam pkm;
        ZoneNPC npc;
        FieldActor *actor;
        int objCode;

        if (iabs(dx) + iabs(dz) < 3) {
            continue;
        }
        pos.x = GRID_CENTER(gx);
        pos.y = playerPos->y;
        pos.z = GRID_CENTER(gz);
        if (!GetTerrainAtPositionByActor(player, &pos, &terrain)) {
            continue;
        }
        vw.lastTile = terrain.tileType;
        if (MapTile_BlocksCollision(terrain.tileType)) {
            continue;
        }
        if (CheckActorNewPositionOtherActorCollision(player, gx, POSITION_TO_GRID(terrain.height), gz)) {
            continue;
        }
        if (!rollPokemon(field, terrain.tileType, &pkm)) {
            continue;
        }
        objCode = lookupObjCode(pkm.species, pkm.form);
        if (objCode < 0) {
            // The game has no field model for it; let a later roll pick another
            vw.noModel++;
            vw.lastNoModel = pkm.species;
            return 0;
        }
        memset(&npc, 0, sizeof(npc));
        npc.uid = (u16)(VW_UID_BASE + slot);
        npc.modelId = (u16)objCode;
        npc.moveCode = MOVE_CODE_WALK_RANDOM;
        npc.direction = (u16)rndBelow(4);
        npc.areaW = 3;
        npc.areaH = 3;
        npc.x = (u16)gx;
        npc.z = (u16)gz;
        npc.y = terrain.height;
        actor = CreateNewActorByEntity(mm, &npc, vw.zone, 0);
        if (actor == 0) {
            return 0;
        }
        vw.slotSpecies[slot] = pkm.species;
        vw.slotLevel[slot] = pkm.level;
        vw.slotForm[slot] = pkm.form;
        vw.spawns++;
        return 1;
    }
    vw.noTile++;
    return 0;
}

static GameEvent *tick(Field *field) {
    MMSystem *mm = Field_GetActorSystem(field);
    FieldActor *player = FindFieldActor(mm, ACTOR_UID_PLAYER);
    u32 wanted = vw.wanted > VW_MAX_SLOTS ? VW_MAX_SLOTS : vw.wanted;
    u32 active = 0;
    int slot;

    if (player == 0) {
        return 0;
    }
    vw.px = GetGPositionX(player);
    vw.pz = GetGPositionZ(player);
    vw.pdir = GetActorFaceDirection(player);
    vw.zone = Field_GetPlayerStateZoneID(field);
    vw.moveDir = FieldPlayer_GetMoveDirectionByKey(Field_GetPlayer(field), GCTX_HIDGetHeldKeys());
    if (vw.grace > 0) {
        vw.grace--;
    }

    for (slot = 0; slot < VW_MAX_SLOTS; slot++) {
        FieldActor *actor = FindFieldActor(mm, (u16)(VW_UID_BASE + slot));
        int dx;
        int dz;

        if (actor == 0) {
            continue;
        }
        dx = GetGPositionX(actor) - vw.px;
        dz = GetGPositionZ(actor) - vw.pz;
        vw.slotX[slot] = (s16)(vw.px + dx);
        vw.slotZ[slot] = (s16)(vw.pz + dz);
        // vw.slotSpecies is 0 when the payload was copied in again (an update) while the field still had our actors:
        // we no longer know what they are, so they go and new ones spawn
        if ((u32)slot >= wanted || vw.slotSpecies[slot] == 0 || iabs(dx) > (int)vw.despawnRange ||
            iabs(dz) > (int)vw.despawnRange) {
            DeleteActor(actor);
            continue;
        }
        if (vw.grace == 0 && iabs(dx) + iabs(dz) == 1) {
            // Only when the player walks into it: facing it isn't enough, or one standing in front of the player when
            // the field comes back from a battle would start another at once
            u16 dir = vw.moveDir;
            int pushing = (dir == DIR_UP && dz == -1) || (dir == DIR_DOWN && dz == 1) ||
                          (dir == DIR_LEFT && dx == -1) || (dir == DIR_RIGHT && dx == 1);

            if (pushing) {
                GameEvent *event = EventWildBattleCall_CreateStatic(
                    Field_GetEncounterSystem(field), vw.slotSpecies[slot], vw.slotLevel[slot], vw.slotForm[slot], 0);

                if (event != 0) {
                    // We're no script: let the event return to the field and handle a loss, as a random battle does
                    ((EventWildBattleCallWork *)GameEvent_GetData(event))->callerReturns = 0;
                    DeleteActor(actor);
                    vw.battles++;
                    vw.cooldown = (u16)vw.spawnDelay;
                    vw.grace = VW_GRACE_TICKS;
                    return event;
                }
            }
        }
        active |= 1u << slot;
    }
    vw.active = (u16)active;

    if (vw.cooldown > 0) {
        vw.cooldown--;
        return 0;
    }
    for (slot = 0; (u32)slot < wanted; slot++) {
        if (!(active & (1u << slot))) {
            spawnSlot(field, mm, player, slot);
            vw.cooldown = (u16)vw.spawnDelay;
            break;
        }
    }
    return 0;
}

__attribute__((section(".text.vw_hook"), used)) GameEvent *vw_hook(Field *field) {
    vw.ticks++;
    if (vw.enabled) {
        GameEvent *event = tick(field);
        if (event != 0) {
            return event;
        }
    }
    return EventTrainerEye_CheckAll(field);
}
