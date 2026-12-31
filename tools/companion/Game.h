#ifndef COMPANION_TOOLS_GAME_H
#define COMPANION_TOOLS_GAME_H

#include <string>
#include <vector>
#include "GbaVideoMemory.h"
#include "types.h"

struct mCore;

/** A GBA game that runs without a window, on copies of its files; everything that can fail throws a std::runtime_error. */
class Game
{
public:
    static constexpr int WIDTH = 240;
    static constexpr int HEIGHT = 160;

    /** Just switched on; without a battery save if [savePath] is empty. */
    Game(const std::string& romPath, const std::string& savePath);
    ~Game();
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    /** One of the app's state files, whose battery save comes with it, or an mGBA core's state as it is. */
    void loadState(const std::string& path);
    /** The app's state file of this moment, with the battery save. */
    std::vector<melonDS::u8> saveState() const;
    void reset();
    /** Up to so many frames, as it ends when the game crashes. */
    void run(melonDS::u32 keys, int frames);
    bool hasCrashed() const;
    /** Writes the low [bytes] of [value] as the game would; the whole of them must be in main or internal RAM. */
    void poke(melonDS::u32 address, melonDS::u32 value, int bytes);

    /** The 256 KB of main RAM, then the 32 KB of internal RAM. */
    std::vector<melonDS::u8> getMemory() const;
    /** As the app gives it to a companion. */
    MelonDSAndroid::GbaVideoMemory getVideoMemory() const;
    /** The screen as 0xAABBGGRR. */
    const std::vector<melonDS::u32>& getPixels() const { return pixels; }
    melonDS::u32 getCrc32() const { return crc32; }
    const std::vector<melonDS::u8>& getRom() const { return rom; }

private:
    void loadSave(const melonDS::u8* data, size_t size);

    std::vector<melonDS::u8> rom;
    std::vector<melonDS::u32> pixels;
    struct mCore* core;
    melonDS::u32 crc32 = 0;
};

#endif //COMPANION_TOOLS_GAME_H
