// Runs a GBA game without a window: keys in, pictures, memory and states out (docs/companions.md)

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "Files.h"
#include "Game.h"

using melonDS::u32;

static constexpr char USAGE[] = R"(Runs a GBA game without a window, as fast as it can, and saves what you ask for.

  companion-play [--state FILE] [--save FILE] ROM FOLDER STEP...

  --state FILE  start from this state: one of the app's (.ml0, .ml1, ...), one that this
                tool wrote, or a plain state of mGBA's core; without it the game starts
                as if just switched on
  --save FILE   the battery save (.sav) to start with; a state's own save replaces it

A STEP is one of these; they run in the order given:

  KEYS:FRAMES        hold these keys for so many frames; the game has 60 a second.
                     Keys: a b l r start select up down left right, with + for more
                     than one, or none
  KEYS:FRAMES:NAME   the same, and then write to FOLDER
                       NAME.png    the screen
                       NAME.mem    the 256 KB of main RAM and then the 32 KB of internal
                                   RAM, for search.py
                       NAME.state  the state, to go on from there
  reset              switch the game off and on; its battery save stays
  poke8:ADDRESS:VALUE, poke16:..., poke32:...
                     change 1, 2 or 4 bytes of main or internal RAM

A key counts once a game has seen it for a few frames, so "a:4 none:60" is a press and
a second to wait. The ROM, the state and the save are only read.
The exit code is 0, 1 if the game crashed, where the run ends, and 2 for wrong input.

Example:
  companion-play --state game.ml1 game.gba out none:1:now start:4 none:60:menu
)";

static constexpr int MAX_FRAMES = 1000000;
static constexpr size_t MAX_NAME = 64;
// In the order of the GBA's key bits
static constexpr std::string_view KEYS[] = { "a", "b", "select", "start", "right", "left", "up", "down", "r", "l" };

struct Step
{
    enum Kind { RUN, RESET, POKE } kind = RUN;
    u32 keys = 0;
    int frames = 0;
    // Empty to write nothing
    std::string name;
    u32 address = 0;
    u32 value = 0;
    int bytes = 0;
};

struct Options
{
    std::string statePath;
    std::string savePath;
    std::string romPath;
    std::string folder;
    std::vector<Step> steps;
};

static std::vector<std::string> split(const std::string& text, char separator)
{
    std::vector<std::string> parts(1);
    for (const char character : text)
    {
        if (character == separator)
            parts.emplace_back();
        else
            parts.back() += character;
    }
    return parts;
}

static u32 parseKeys(const std::string& text)
{
    if (text == "none")
        return 0;
    u32 keys = 0;
    for (const std::string& name : split(text, '+'))
    {
        const auto key = std::find(std::begin(KEYS), std::end(KEYS), name);
        if (key == std::end(KEYS))
            throw std::runtime_error("there is no key \"" + name + "\"; the keys are a b l r start select up down left right, or none");
        keys |= 1u << (key - std::begin(KEYS));
    }
    return keys;
}

static bool isFileName(const std::string& name)
{
    return !name.empty() && name.size() <= MAX_NAME && std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    });
}

static Step parsePoke(const std::string& text, const std::vector<std::string>& parts)
{
    const int bytes = parts[0] == "poke8" ? 1 : parts[0] == "poke16" ? 2 : 4;
    const auto address = parts.size() == 3 ? parseNumber(parts[1], 0xFFFFFFFF) : std::nullopt;
    const auto value = parts.size() == 3 ? parseNumber(parts[2], 0xFFFFFFFF >> (32 - 8 * bytes)) : std::nullopt;
    if (!address || !value)
        throw std::runtime_error("\"" + text + "\" is not " + parts[0] + ":ADDRESS:VALUE with a value of " + std::to_string(8 * bytes) + " bits");
    return { .kind = Step::POKE, .address = *address, .value = *value, .bytes = bytes };
}

static Step parseStep(const std::string& text)
{
    if (text == "reset")
        return { .kind = Step::RESET };
    const std::vector<std::string> parts = split(text, ':');
    if (parts[0] == "poke8" || parts[0] == "poke16" || parts[0] == "poke32")
        return parsePoke(text, parts);

    if (parts.size() < 2 || parts.size() > 3)
        throw std::runtime_error("\"" + text + "\" is not a step; see --help");
    const auto frames = parseNumber(parts[1], MAX_FRAMES);
    if (!frames || *frames == 0)
        throw std::runtime_error("\"" + text + "\" needs a number of frames from 1 to " + std::to_string(MAX_FRAMES));
    if (parts.size() == 3 && !isFileName(parts[2]))
        throw std::runtime_error("\"" + text + "\" needs a name of letters, digits, - and _, at most " + std::to_string(MAX_NAME));
    return { .keys = parseKeys(parts[0]), .frames = (int) *frames, .name = parts.size() == 3 ? parts[2] : "" };
}

static Options parseOptions(const std::vector<std::string>& args)
{
    Options options;
    size_t next = 0;
    for (; next < args.size() && args[next].starts_with("--"); next += 2)
    {
        if (args[next] != "--state" && args[next] != "--save")
            throw std::runtime_error("there is no option " + args[next] + "; see --help");
        if (next + 1 == args.size())
            throw std::runtime_error(args[next] + " needs a file");
        (args[next] == "--state" ? options.statePath : options.savePath) = args[next + 1];
    }
    if (args.size() < next + 3)
        throw std::runtime_error("it needs a ROM, a folder and at least one step; see --help");
    options.romPath = args[next];
    options.folder = args[next + 1];
    std::transform(args.begin() + (std::ptrdiff_t) next + 2, args.end(), std::back_inserter(options.steps), parseStep);
    return options;
}

static std::string getOutput(const Options& options, const Step& step, const char* extension)
{
    return (std::filesystem::path(options.folder) / (step.name + extension)).string();
}

// Before anything runs, so that nothing is left half done
static void checkOutputs(const Options& options)
{
    for (const Step& step : options.steps)
    {
        for (const char* extension : { ".png", ".mem", ".state" })
        {
            if (!step.name.empty())
                checkIsNoInput(getOutput(options, step, extension), { options.romPath, options.statePath, options.savePath });
        }
    }
}

static void write(const Options& options, const Step& step, const Game& game, int frame)
{
    writePng(getOutput(options, step, ".png"), game.getPixels(), Game::WIDTH, Game::HEIGHT);
    const auto memory = game.getMemory();
    writeFile(getOutput(options, step, ".mem"), memory.data(), memory.size());
    const auto state = game.saveState();
    writeFile(getOutput(options, step, ".state"), state.data(), state.size());
    printf("frame %d: %s\n", frame, step.name.c_str());
}

/** Whether the game got to the end without a crash. */
static bool play(const Options& options)
{
    Game game(options.romPath, options.savePath);
    if (!options.statePath.empty())
        game.loadState(options.statePath);
    checkOutputs(options);
    std::filesystem::create_directories(options.folder);

    int frame = 0;
    for (const Step& step : options.steps)
    {
        switch (step.kind)
        {
        case Step::RESET:
            game.reset();
            break;
        case Step::POKE:
            game.poke(step.address, step.value, step.bytes);
            break;
        case Step::RUN:
            game.run(step.keys, step.frames);
            frame += step.frames;
            if (!step.name.empty())
                write(options, step, game, frame);
            break;
        }
        // After the pictures of the step, which can show what happened
        if (game.hasCrashed())
            return false;
    }
    return true;
}

int main(int argc, char** argv)
{
    const std::vector<std::string> args(argv + 1, argv + argc);
    if (args.empty() || args[0] == "--help")
    {
        fputs(USAGE, args.empty() ? stderr : stdout);
        return args.empty() ? 2 : 0;
    }
    try
    {
        return play(parseOptions(args)) ? 0 : 1;
    }
    catch (const std::exception& error)
    {
        fprintf(stderr, "companion-play: %s\n", error.what());
        return 2;
    }
}
