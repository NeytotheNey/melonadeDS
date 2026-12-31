// Prints what a game's companion reads, with the app's own native classes (docs/companions.md)

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "Files.h"
#include "Game.h"
#include "companion/GbaCompanion.h"

using namespace MelonDSAndroid;
using melonDS::s32;
using melonDS::u32;

static constexpr char USAGE[] = R"(Prints the numbers that a game's companion reads, a column for each state.

  companion-values ROM STATE... [--picture KIND ID WIDTH HEIGHT FILE] [--text KIND ID]

  STATE      one of the app's states (.ml0, .ml1, ...), a .state of companion-play, or a
             plain state of mGBA's core. One companion reads them in this order, as if
             the game had gone from one to the next. A * is a value that is not the one
             of the state before.
  --picture  write one of the companion's pictures as a PNG
  --text     print one of its texts

What a number, a kind and an ID mean is in the game's own native class. --picture and
--text can be there more than once and come after the last state.
The exit code is 0, 1 if the companion has no such picture or text, and 2 for wrong input.

Example, with the map as picture kind 0 and its ID, width and height as values 0 to 2:
  companion-values game.gba game.ml1 --picture 0 1 1600 896 map.png
)";

static constexpr u32 MAX_NUMBER = 0x7FFFFFFF;
static constexpr u32 MAX_PICTURE_SIDE = 8192;

/** What the companion doesn't have, for the exit code. */
struct NotFound : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

struct Picture
{
    int kind;
    int id;
    int width;
    int height;
    std::string path;
};

struct Text
{
    int kind;
    int id;
};

struct Options
{
    std::string romPath;
    std::vector<std::string> statePaths;
    std::vector<Picture> pictures;
    std::vector<Text> texts;
};

static int parse(const std::string& text, u32 max)
{
    const auto number = parseNumber(text, max);
    if (!number)
        throw std::runtime_error("\"" + text + "\" is not a number from 0 to " + std::to_string(max));
    return (int) *number;
}

static Options parseOptions(const std::vector<std::string>& args)
{
    Options options;
    for (size_t i = 0; i < args.size(); i++)
    {
        const size_t left = args.size() - i - 1;
        if (args[i] == "--picture" && left >= 5)
        {
            options.pictures.push_back({ parse(args[i + 1], MAX_NUMBER), parse(args[i + 2], MAX_NUMBER), parse(args[i + 3], MAX_PICTURE_SIDE),
                parse(args[i + 4], MAX_PICTURE_SIDE), args[i + 5] });
            i += 5;
        }
        else if (args[i] == "--text" && left >= 2)
        {
            options.texts.push_back({ parse(args[i + 1], MAX_NUMBER), parse(args[i + 2], MAX_NUMBER) });
            i += 2;
        }
        else if (args[i].starts_with("--"))
            throw std::runtime_error(args[i] + " is not an option or has too little after it; see --help");
        else if (options.romPath.empty())
            options.romPath = args[i];
        else
            options.statePaths.push_back(args[i]);
    }
    if (options.statePaths.empty())
        throw std::runtime_error("it needs a ROM and at least one state; see --help");
    return options;
}

static void printValues(const std::vector<std::string>& statePaths, const std::vector<std::vector<s32>>& columns)
{
    printf("value");
    std::vector<int> widths;
    for (const std::string& path : statePaths)
    {
        const std::string name = std::filesystem::path(path).filename().string();
        // Room for the smallest number
        widths.push_back(std::max((int) name.size(), 11));
        printf("  %*s ", widths.back(), name.c_str());
    }
    for (size_t i = 0; i < columns[0].size(); i++)
    {
        printf("\n%5zu", i);
        for (size_t column = 0; column < columns.size(); column++)
        {
            const bool isNew = column > 0 && columns[column][i] != columns[column - 1][i];
            printf("  %*d%c", widths[column], columns[column][i], isNew ? '*' : ' ');
        }
    }
    printf("\n");
}

static void writePicture(const GbaCompanion& companion, const Picture& picture)
{
    std::vector<u32> pixels((size_t) picture.width * picture.height);
    if (pixels.empty() || !companion.drawPicture(picture.kind, picture.id, pixels.data(), pixels.size()))
        throw NotFound("the companion has no picture of kind " + std::to_string(picture.kind) + " with the ID " + std::to_string(picture.id) + " and "
            + std::to_string(picture.width) + "x" + std::to_string(picture.height) + " pixels");
    // From blue in the low byte to red there; a clear pixel gets its color without the clearness
    std::transform(pixels.begin(), pixels.end(), pixels.begin(), [](u32 pixel) { return (pixel & 0xFF) << 16 | (pixel & 0xFF00) | (pixel >> 16 & 0xFF); });
    writePng(picture.path, pixels, picture.width, picture.height);
}

static void printText(const GbaCompanion& companion, const Text& text)
{
    const auto found = companion.getText(text.kind, text.id);
    if (!found)
        throw NotFound("the companion has no text of kind " + std::to_string(text.kind) + " with the ID " + std::to_string(text.id));
    printf("%s\n", found->c_str());
}

static void show(const Options& options)
{
    std::vector<std::string> inputs = options.statePaths;
    inputs.push_back(options.romPath);
    for (const Picture& picture : options.pictures)
        checkIsNoInput(picture.path, inputs);

    Game game(options.romPath, "");
    const auto companion = GbaCompanion::create(game.getCrc32(), game.getRom().data(), game.getRom().size());
    if (!companion)
    {
        char message[80];
        snprintf(message, sizeof(message), "no companion knows this ROM, whose CRC32 is 0x%08X", game.getCrc32());
        throw std::runtime_error(message);
    }

    std::vector<std::vector<s32>> columns;
    for (const std::string& path : options.statePaths)
    {
        game.loadState(path);
        // Only an asked companion reads
        companion->ask();
        companion->update(game.getVideoMemory());
        columns.push_back(companion->ask());
    }
    printf("companion %d\n", companion->getId());
    printValues(options.statePaths, columns);
    for (const Picture& picture : options.pictures)
        writePicture(*companion, picture);
    for (const Text& text : options.texts)
        printText(*companion, text);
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
        show(parseOptions(args));
        return 0;
    }
    catch (const std::exception& error)
    {
        fprintf(stderr, "companion-values: %s\n", error.what());
        return dynamic_cast<const NotFound*>(&error) ? 1 : 2;
    }
}
