#include "GbaCheats.h"

#include <algorithm>
#include <cstdio>

#include "CheatText.h"

namespace Frontend
{

namespace
{

constexpr size_t MAX_LINES = 256, MAX_CHEATS = 1000, MAX_LINE_BYTES = 8192, NAME_BYTES = 512;
constexpr const char* BLANKS = " \t\n\v\f\r";
constexpr const char* HEX_DIGITS = "0123456789ABCDEF";

std::string UpperCase(std::string_view text)
{
    std::string upper(text);
    for (char& c : upper)
    {
        if (c >= 'a' && c <= 'z')
            c -= 'a' - 'A';
    }
    return upper;
}

std::string_view Trimmed(std::string_view text)
{
    size_t start = text.find_first_not_of(BLANKS);
    return start == std::string_view::npos ? std::string_view() : text.substr(start, text.find_last_not_of(BLANKS) - start + 1);
}

bool IsHex(std::string_view text, size_t digits)
{
    return text.size() == digits && text.find_first_not_of(HEX_DIGITS) == std::string_view::npos;
}

// address:value, one, two or four bytes
bool IsRaw(std::string_view text)
{
    if (text.size() < 9 || text[8] != ':' || !IsHex(text.substr(0, 8), 8))
        return false;
    std::string_view value = text.substr(9);
    return IsHex(value, 2) || IsHex(value, 4) || IsHex(value, 8);
}

std::string Joined(const std::vector<std::string>& lines, char separator)
{
    std::string text;
    for (const std::string& line : lines)
        text += (text.empty() ? "" : std::string(1, separator)) + line;
    return text;
}

// The number at the start of [text], which goes on behind it; none without a digit, and never more than one past the most cheats.
std::optional<size_t> TakeNumber(std::string_view& text)
{
    size_t digits = 0, number = 0;
    for (; digits < text.size() && text[digits] >= '0' && text[digits] <= '9'; digits++)
        number = std::min(number * 10 + (text[digits] - '0'), MAX_CHEATS + 1);
    text.remove_prefix(digits);
    return digits > 0 ? std::optional(number) : std::nullopt;
}

bool TakeStart(std::string_view& text, std::string_view start)
{
    if (!text.starts_with(start))
        return false;
    text.remove_prefix(start.size());
    return true;
}

void SkipBlanks(std::string_view& text)
{
    text.remove_prefix(std::min(text.find_first_not_of(BLANKS), text.size()));
}

// libretro's first line, cheats = N
std::optional<size_t> CheatCount(std::string_view line)
{
    if (!TakeStart(line, "cheats"))
        return std::nullopt;
    SkipBlanks(line);
    if (!TakeStart(line, "="))
        return std::nullopt;
    SkipBlanks(line);
    std::optional<size_t> count = TakeNumber(line);
    bool isEnd = line.empty() || std::string_view(BLANKS).find(line[0]) != std::string_view::npos;
    return isEnd ? count : std::nullopt;
}

// mGBA's parseQuotedString: the value starts with a quote and ends at the same quote, the line's end or an unknown escape
std::string ReadQuoted(std::string_view value)
{
    std::string text;
    if (value.empty() || (value[0] != '"' && value[0] != '\''))
        return text;
    for (size_t i = 1; i < value.size() && value[i] != value[0]; i++)
    {
        if (value[i] != '\\')
        {
            text += value[i];
            continue;
        }
        char escaped = ++i < value.size() ? value[i] : 0;
        if (escaped == 'n' || escaped == 'r')
            text += '\n';
        else if (escaped == '\\' || escaped == '\'' || escaped == '"')
            text += escaped;
        else
            break;
    }
    return text;
}

struct Block
{
    std::string Name, Code;
};

GbaCheatFile Failure(GbaCheatFile::Kind kind)
{
    GbaCheatFile file;
    file.Result = kind;
    return file;
}

GbaCheatFile FromBlocks(const std::vector<Block>& blocks)
{
    if (blocks.empty())
        return Failure(GbaCheatFile::Kind::Empty);
    GbaCheatFile file = Failure(GbaCheatFile::Kind::Cheats);
    CheatTextDecoder decoder(CheatEncoding::Utf8);
    for (const Block& block : blocks)
    {
        std::optional<std::vector<std::string>> lines = GbaCheatLines(block.Code);
        if (!lines)
        {
            file.Skipped++;
            continue;
        }
        std::string name = decoder.Decode(block.Name, NAME_BYTES);
        file.Cheats.push_back({name.empty() ? "Unnamed cheat" : name, "", Joined(*lines, ' ')});
    }
    return file;
}

GbaCheatFile ParseLibretro(const std::vector<std::string_view>& lines)
{
    std::optional<std::vector<Block>> blocks;
    for (std::string_view line : lines)
    {
        if (Trimmed(line).empty())
            continue;
        if (std::optional<size_t> count = CheatCount(line))
        {
            if (blocks)
                return Failure(GbaCheatFile::Kind::Unsupported);
            if (*count > MAX_CHEATS)
                return Failure(GbaCheatFile::Kind::TooLarge);
            blocks.emplace(*count);
            continue;
        }
        // cheatN_key = "value"
        std::optional<size_t> index = TakeStart(line, "cheat") ? TakeNumber(line) : std::nullopt;
        size_t equals = line.find('=');
        if (!blocks || !index || *index >= blocks->size() || !TakeStart(line, "_") || equals == std::string_view::npos)
            return Failure(GbaCheatFile::Kind::Unsupported);
        // (behind the _ just taken)
        std::string_view value = line.substr(equals);
        SkipBlanks(value);
        Block& block = (*blocks)[*index];
        // keys count by their start, as in mGBA; the others, enable too, are left out
        if (line.starts_with("desc"))
            block.Name = ReadQuoted(value);
        else if (line.starts_with("code"))
            block.Code += ReadQuoted(value) + '\n';
    }
    return FromBlocks(blocks.value_or(std::vector<Block>()));
}

// Lines that end in \n, \r\n or \r
std::vector<std::string_view> SplitLines(std::string_view text)
{
    std::vector<std::string_view> lines;
    while (true)
    {
        size_t end = text.find_first_of("\r\n");
        lines.push_back(text.substr(0, end));
        if (end == std::string_view::npos)
            return lines;
        text.remove_prefix(end + (text.substr(end, 2) == "\r\n" ? 2 : 1));
    }
}

}

std::optional<CheatRom> GbaCheatRom(std::string_view header, uint32_t crc32, const std::string& name)
{
    constexpr size_t CODE_AT = 0xAC, CODE_LENGTH = 4;
    if (header.size() < GBA_HEADER_SIZE)
        return std::nullopt;
    std::string code;
    for (char c : header.substr(CODE_AT, CODE_LENGTH))
    {
        if (c == 0)
            break;
        if (c >= 0x20 && c < 0x7F)
            code += c;
    }
    char text[9];
    snprintf(text, sizeof(text), "%08X", crc32);
    return CheatRom {name, std::string(Trimmed(code)), text, true};
}

std::optional<std::vector<std::string>> GbaCheatLines(std::string_view code)
{
    std::string upper = UpperCase(code);
    const std::string separators = std::string(BLANKS) + '+';
    std::vector<std::string> lines;
    // the first half of a line of two parts
    std::string first;
    for (size_t at = upper.find_first_not_of(separators); at != std::string::npos; at = upper.find_first_not_of(separators, at))
    {
        size_t end = std::min(upper.find_first_of(separators, at), upper.size());
        std::string part = upper.substr(at, end - at);
        at = end;
        if (!first.empty())
        {
            if (!IsHex(part, 8) && !IsHex(part, 4))
                return std::nullopt;
            lines.push_back(first + ' ' + part);
            first.clear();
        }
        else if (IsRaw(part))
            lines.push_back(part);
        else if (IsHex(part, 8))
            first = part;
        else
            return std::nullopt;
        if (lines.size() > MAX_LINES)
            return std::nullopt;
    }
    if (lines.empty() || !first.empty())
        return std::nullopt;
    return lines;
}

std::string FormatGbaCheatCode(std::string_view text)
{
    if (std::optional<std::vector<std::string>> lines = GbaCheatLines(text))
        return Joined(*lines, '\n');
    std::string code;
    for (char c : UpperCase(text))
    {
        if (std::string_view("0123456789ABCDEF :+\n").find(c) != std::string_view::npos)
            code += c;
    }
    return code;
}

const char* GbaCheatProblem(std::string_view text)
{
    if (Trimmed(text).empty())
        return "Code cannot be empty";
    return GbaCheatLines(text) ? nullptr : "Use one code per line: XXXXXXXX YYYYYYYY, XXXXXXXX YYYY or XXXXXXXX:YY";
}

// A cheat starts at a # line and ends at the next one; the ! lines only set its options, which the import leaves out.
GbaCheatFile ParseGbaCheats(std::string_view file)
{
    if (file.size() > GBA_CHEAT_FILE_BYTES)
        return Failure(GbaCheatFile::Kind::TooLarge);
    (void)TakeStart(file, "\xEF\xBB\xBF");
    std::vector<std::string_view> lines = SplitLines(file);
    if (std::any_of(lines.begin(), lines.end(), [](std::string_view line) { return line.size() > MAX_LINE_BYTES; }))
        return Failure(GbaCheatFile::Kind::TooLarge);
    std::vector<Block> blocks;
    // the first cheat has no # line
    bool isUnnamed = false;
    for (std::string_view line : lines)
    {
        std::string_view trimmed = Trimmed(line);
        if (trimmed.empty() || trimmed[0] == '!')
            continue;
        if (trimmed[0] == '#')
        {
            if (blocks.size() == MAX_CHEATS)
                return Failure(GbaCheatFile::Kind::TooLarge);
            blocks.push_back({std::string(Trimmed(trimmed.substr(1))), ""});
            continue;
        }
        if (blocks.empty())
        {
            // mGBA tells the formats apart at the first code line before any name
            if (CheatCount(line))
                return ParseLibretro(lines);
            if (line[0] == '[')
                return Failure(GbaCheatFile::Kind::Unsupported);
            blocks.emplace_back();
            isUnnamed = true;
        }
        blocks.back().Code.append(line) += '\n';
    }
    // neither a name nor a code: no cheat file
    if (isUnnamed && blocks.size() == 1 && !GbaCheatLines(blocks[0].Code))
        return Failure(GbaCheatFile::Kind::Unsupported);
    return FromBlocks(blocks);
}

}
