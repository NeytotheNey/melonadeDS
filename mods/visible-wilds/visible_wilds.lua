-- description: Visible wild Pokémon for Pokémon White 2 (US/EU), prototype. Wild Pokémon wander in the grass and caves around you; walk into one to battle it. Grid maps only.
-- option: count type=number min=1 max=8 step=1 default=4 label="Pokémon around you"
-- option: mode type=choice values=wild,test default=wild label="Spawn: wild (the area's encounters) or test (a fixed list)"
-- option: random_battles type=toggle default=false label="Keep random grass battles"
-- option: debug type=toggle default=true label="Show debug info"

-- How it works: vw/payload.lua is a small piece of Thumb code (src/payload.c, built by tools/build_payload.py) that
-- this script copies to 0x023C0000, a part of main RAM above the game's arena that the game never uses. The grid
-- field's event check calls EventTrainerEye_CheckAll once a frame while the player can move; this script points that
-- call at the payload's hook instead, which spawns the Pokémon as field actors, starts a battle when the player faces
-- one, and then calls EventTrainerEye_CheckAll itself. The field's code is an overlay that the game loads again after
-- a battle or a menu, which undoes the patch, so it's checked and redone every frame.

local payload = require("vw.payload")

local GAME_CODE = "IRDO" -- White 2, USA/Europe

-- In FieldEventProvider_Grid_CheckForEvent (overlay code, pokebw2 config/w2_us):
local HOOK_ADDR = 0x0218157A      -- BL EventTrainerEye_CheckAll
local HOOK_ORIG = { 0xF024, 0xFBF7 }
local ENC_ADDR = 0x021815A2       -- BL EncounterSystem_Update (the random encounters' step check)
local ENC_ORIG = { 0xF020, 0xF8C1 }
local THUMB_NOP = 0x46C0          -- mov r8, r8

-- The shared state's offsets (VWState in src/payload.c)
local S = payload.base
local OFF = {
    magic = 0x00, enabled = 0x08, wanted = 0x0C, spawnDelay = 0x10, despawnRange = 0x14, candidates = 0x18,
    species = 0x1C, level = 0x3C,
    ticks = 0x4C, px = 0x58, pz = 0x5A, pdir = 0x5C, zone = 0x5E, spawns = 0x60, battles = 0x64, noModel = 0x68,
    noTile = 0x6C, lastTile = 0x70, active = 0x74, moveDir = 0x76, slotSpecies = 0x78, slotLevel = 0x88, slotX = 0x90,
    slotZ = 0xA0, mode = 0xB0, slotForm = 0xB4, noRoll = 0xBC, lastNoModel = 0xC0,
}
local MAGIC = 0x444C5756

-- The test mode's species (national dex number, level). All have field models in the ROM's walking table.
local CANDIDATES = {
    { 133, 10 }, -- Eevee
    { 25, 10 },  -- Pikachu
    { 519, 8 },  -- Pidove
    { 16, 8 },   -- Pidgey
    { 263, 9 },  -- Zigzagoon
    { 396, 9 },  -- Starly
}

local w16, w32, r16, r32 = melon.mem.write16, melon.mem.write32, melon.mem.read16, melon.mem.read32

local function blTo(from, to)
    local off = to - (from + 4)
    return 0xF000 | ((off >> 12) & 0x7FF), 0xF800 | ((off >> 1) & 0x7FF)
end

local HOOK_HI, HOOK_LO = blTo(HOOK_ADDR, payload.hook)

local function payloadInPlace()
    local words = payload.words
    if r32(S + OFF.magic) ~= MAGIC then return false end
    -- The code starts at +0x100 (word 65 here). Compare all of it: a savestate made with an older payload has that
    -- one in RAM, and two builds can share many words. The state before it changes as the payload runs
    for i = 65, #words do
        if r32(S + (i - 1) * 4) ~= words[i] then return false end
    end
    return true
end

local function installPayload()
    for i, word in ipairs(payload.words) do
        w32(S + (i - 1) * 4, word)
    end
end

local function writeConfig()
    w32(S + OFF.wanted, melon.options.count or 4)
    w32(S + OFF.spawnDelay, 45)
    w32(S + OFF.despawnRange, 9)
    w32(S + OFF.candidates, #CANDIDATES)
    for i, c in ipairs(CANDIDATES) do
        w16(S + OFF.species + (i - 1) * 2, c[1])
        melon.mem.write8(S + OFF.level + (i - 1), c[2])
    end
    w32(S + OFF.mode, melon.options.mode == "test" and 1 or 0)
    w32(S + OFF.enabled, 1)
end

-- "off" (the field's overlay isn't loaded), "orig", "ours" or "other" (something else is at the address)
local function patchState(addr, orig, hi, lo)
    local a, b = r16(addr), r16(addr + 2)
    if a == orig[1] and b == orig[2] then return "orig" end
    if a == hi and b == lo then return "ours" end
    return "other"
end

local hookState, encState = "-", "-"
local installs = 0

local function update()
    if melon.game.code() ~= GAME_CODE then return end

    if not payloadInPlace() then
        installPayload()
        installs = installs + 1
    end
    writeConfig()

    hookState = patchState(HOOK_ADDR, HOOK_ORIG, HOOK_HI, HOOK_LO)
    if hookState == "orig" then
        -- Only patch while the encounter call next to it is the one we know too, so this is really the field overlay
        if patchState(ENC_ADDR, ENC_ORIG, THUMB_NOP, THUMB_NOP) ~= "other" then
            w16(HOOK_ADDR, HOOK_HI)
            w16(HOOK_ADDR + 2, HOOK_LO)
            hookState = "patched"
        end
    end

    encState = patchState(ENC_ADDR, ENC_ORIG, THUMB_NOP, THUMB_NOP)
    if not melon.options.random_battles and encState == "orig" and hookState ~= "other" then
        w16(ENC_ADDR, THUMB_NOP)
        w16(ENC_ADDR + 2, THUMB_NOP)
        encState = "patched"
    elseif melon.options.random_battles and encState == "ours" then
        w16(ENC_ADDR, ENC_ORIG[1])
        w16(ENC_ADDR + 2, ENC_ORIG[2])
        encState = "orig"
    end
end

local function s16(v)
    return v >= 0x8000 and v - 0x10000 or v
end

local function drawDebug()
    if not melon.options.debug then return end
    local lines = {
        string.format("VW hook:%s enc:%s inst:%d state:%s", hookState, encState, installs,
            tostring(melon.game.state())),
        string.format("ticks:%d spawn:%d battle:%d notile:%d noroll:%d",
            r32(S + OFF.ticks), r32(S + OFF.spawns), r32(S + OFF.battles), r32(S + OFF.noTile), r32(S + OFF.noRoll)),
        string.format("nomodel:%d (last #%d) tile:%X", r32(S + OFF.noModel), r16(S + OFF.lastNoModel),
            r32(S + OFF.lastTile)),
        string.format("player %d,%d dir:%d zone:%d active:%02X",
            s16(r16(S + OFF.px)), s16(r16(S + OFF.pz)), r16(S + OFF.pdir), r16(S + OFF.zone), r16(S + OFF.active)),
    }
    local active = r16(S + OFF.active)
    for slot = 0, 7 do
        if active & (1 << slot) ~= 0 then
            lines[#lines + 1] = string.format(" %d: #%d/%d L%d at %d,%d", slot, r16(S + OFF.slotSpecies + slot * 2),
                melon.mem.read8(S + OFF.slotForm + slot), melon.mem.read8(S + OFF.slotLevel + slot),
                s16(r16(S + OFF.slotX + slot * 2)),
                s16(r16(S + OFF.slotZ + slot * 2)))
        end
    end
    melon.draw.text("bottom", 2, 2, table.concat(lines, "\n"), 0xFFFFFFFF, 0xC0000000)
end

function on_frame()
    update()
end

function on_frame_end()
    drawDebug()
end
