// When each CPU gets its VBlank interrupt: a small program on both measures the time from DISPSTAT's VBlank flag to the interrupt with a timer,
// in a made up ROM with a game's code
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "NDS.h"
#include "Savestate.h"
#include "Test.h"

namespace Tests
{

namespace
{

using namespace melonDS;

constexpr u32 ResultAddress9 = 0x02100000, ResultAddress7 = 0x02100004;
constexpr u32 DispStatVBlankIRQ = 1 << 3;

// the same program on both CPUs, whose registers for this are at the same addresses
std::vector<u32> MeasuringProgram(u32 resultAddress)
{
    return {
        0xE59F1054, //      ldr r1, =resultAddress
        0xE3A00301, //      mov r0, #0x04000000
        0xE2804C01, //      add r4, r0, #0x100
        0xE3A02008, //      mov r2, #8
        0xE1C020B4, //      strh r2, [r0, #4]       DISPSTAT: VBlank interrupt on
        0xE3A02502, //      mov r2, #0x800000
        0xE5842000, //      str r2, [r4]            timer 0 counts every cycle
        0xE1D020B4, // out: ldrh r2, [r0, #4]
        0xE3120001, //      tst r2, #1
        0x1AFFFFFC, //      bne out
        0xE3E02000, //      mvn r2, #0
        0xE5802214, //      str r2, [r0, #0x214]    clear IF
        0xE1D020B4, // in:  ldrh r2, [r0, #4]
        0xE3120001, //      tst r2, #1
        0x0AFFFFFC, //      beq in
        0xE1D430B0, //      ldrh r3, [r4]
        0xE5902214, // irq: ldr r2, [r0, #0x214]
        0xE3120001, //      tst r2, #1
        0x0AFFFFFC, //      beq irq
        0xE1D420B0, //      ldrh r2, [r4]
        0xE0422003, //      sub r2, r2, r3
        0xE5812000, //      str r2, [r1]
        0xEAFFFFEF, //      b out
        resultAddress,
    };
}

const std::vector<u32> IdleProgram = {0xEAFFFFFE}; // b .

std::unique_ptr<NDS> StartGame(const char* gameCode, const std::vector<u32>& program9, const std::vector<u32>& program7, bool isJitOn = true)
{
    std::vector<u8> rom(0x1000);
    NDSHeader header {};
    memcpy(header.GameCode, gameCode, 4);
    header.ARM9ROMOffset = 0x200;
    header.ARM9EntryAddress = header.ARM9RAMAddress = 0x02000000;
    header.ARM9Size = program9.size() * 4;
    header.ARM7ROMOffset = 0x800;
    header.ARM7EntryAddress = header.ARM7RAMAddress = 0x02380000;
    header.ARM7Size = program7.size() * 4;
    memcpy(rom.data(), &header, 0x200);
    memcpy(&rom[header.ARM9ROMOffset], program9.data(), header.ARM9Size);
    memcpy(&rom[header.ARM7ROMOffset], program7.data(), header.ARM7Size);

    NDSArgs args;
    if (!isJitOn)
        args.JIT = std::nullopt;
    auto nds = std::make_unique<NDS>(std::move(args));
    nds->SetNDSCart(NDSCart::ParseROM(rom.data(), rom.size()));
    nds->Reset();
    nds->SetupDirectBoot("test.nds");
    nds->Start();
    return nds;
}

bool HasVBlankInterrupt9(const NDS& nds) { return nds.IF[0] & (1u << IRQ_VBlank); }

// cycles from the flag to the interrupt on the ARM9 and the ARM7; 0 when it's there with the flag
std::pair<int, int> MeasureInterrupts(const char* gameCode, bool isJitOn)
{
    auto nds = StartGame(gameCode, MeasuringProgram(ResultAddress9), MeasuringProgram(ResultAddress7), isJitOn);
    // what a program that never got one leaves
    nds->ARM9Write32(ResultAddress9, 0xFFFF);
    nds->ARM9Write32(ResultAddress7, 0xFFFF);
    for (int i = 0; i < 4; i++)
        nds->RunFrame();
    return {nds->ARM9Read32(ResultAddress9) & 0xFFFF, nds->ARM9Read32(ResultAddress7) & 0xFFFF};
}

}

TEST(VBlankInterrupt, TheTwoZeldaGamesGetItLateOnTheArm9Only)
{
    for (const char* code : {"AZEE", "AZEJ", "AZEK", "AZEP", "BKIE", "BKIJ", "BKIP"})
        for (const bool isJitOn : {true, false})
        {
            const auto [arm9, arm7] = MeasureInterrupts(code, isJitOn);
            CHECK(arm9 > 1350 && arm9 < 1584); // before line 192's HBlank
            CHECK(arm7 < 100);
        }
}

TEST(VBlankInterrupt, OtherGamesGetItAtOnceOnBoth)
{
    for (const char* code : {"IREO", "AZDE"})
        for (const bool isJitOn : {true, false})
        {
            const auto [arm9, arm7] = MeasureInterrupts(code, isJitOn);
            CHECK(arm9 < 100);
            CHECK(arm7 < 100);
        }
}

TEST(VBlankInterrupt, TheFlagTheDmasAndTheArm7sInterruptStayAtTheStartOfVBlank)
{
    auto nds = StartGame("AZEE", IdleProgram, IdleProgram);
    nds->RunFrame();
    nds->GPU.SetDispStat(0, DispStatVBlankIRQ);
    nds->GPU.SetDispStat(1, DispStatVBlankIRQ);
    // DMA 3 of both CPUs: 4 words in main RAM at VBlank
    nds->ARM9Write32(0x040000D4, 0x02100000);
    nds->ARM9Write32(0x040000D8, 0x02100100);
    nds->ARM9Write32(0x040000DC, 0x8C000004);
    nds->ARM7Write32(0x040000D4, 0x02100200);
    nds->ARM7Write32(0x040000D8, 0x02100300);
    nds->ARM7Write32(0x040000DC, 0x94000004);
    CHECK(!nds->DMAsRunning(0) && !nds->DMAsRunning(1));

    nds->IF[0] = nds->IF[1] = 0;
    nds->GPU.VCount = 191;
    nds->GPU.StartScanline(192);
    CHECK(!HasVBlankInterrupt9(*nds));
    CHECK((nds->GPU.DispStat[0] & 1) && (nds->GPU.DispStat[1] & 1));
    CHECK(nds->DMAsRunning(0));
    CHECK(nds->DMAsRunning(1));
    CHECK(nds->IF[1] & (1u << IRQ_VBlank));
}

TEST(VBlankInterrupt, ALateOneIsStillRaisedAfterASavestateAndWithTheInterruptTurnedOff)
{
    auto nds = StartGame("AZEE", IdleProgram, IdleProgram);
    nds->RunFrame();
    nds->GPU.SetDispStat(0, DispStatVBlankIRQ);
    nds->GPU.VCount = 191;
    nds->GPU.StartScanline(192);
    CHECK_EQ(192, (int)nds->GPU.VCount);
    CHECK(!HasVBlankInterrupt9(*nds));
    nds->GPU.SetDispStat(0, 0);

    Savestate saved;
    CHECK(nds->DoSavestate(&saved));
    auto loaded = StartGame("AZEE", IdleProgram, IdleProgram);
    Savestate state(saved.Buffer(), saved.Length(), false);
    CHECK(loaded->DoSavestate(&state));
    CHECK(!HasVBlankInterrupt9(*loaded));
    loaded->RunFrame();
    CHECK(HasVBlankInterrupt9(*loaded));

    // and only once
    loaded->IF[0] = 0;
    loaded->RunFrame();
    CHECK(!HasVBlankInterrupt9(*loaded));
}

}
