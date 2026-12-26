#include "LibraryText.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <string_view>

namespace Ui
{

namespace
{

constexpr const char* ELLIPSIS = "\xe2\x80\xa6";
// longer than any game's name; a ROM can carry whatever text it likes
constexpr int MAX_NAME_LENGTH = 200;

// U+00C0 to U+017F without their accents; '*' for one that is a letter of its own
constexpr std::string_view PLAIN_LETTERS =
    "AAAAAA*CEEEEIIII*NOOOOO**UUUUY**aaaaaa*ceeeeiiii*nooooo**uuuuy*y"
    "AaAaAaCcCcCcCcDd**EeEeEeEeEeGgGgGgGgHh**IiIiIiIiI***JjKk*LlLlLl****NnNnNn***OoOoOo**RrRrRrSsSsSsSsTtTt**UuUuUuUuUuUuWwYyYZzZzZz*";

// the bytes of the UTF-8 character at [at], which outside data can have cut short
size_t CharLength(const std::string& text, size_t at)
{
    size_t end = at + 1;
    while (end < text.size() && ((unsigned char)text[end] & 0xC0) == 0x80)
        end++;
    return end - at;
}

uint32_t CodePoint(const std::string& text, size_t at, size_t length)
{
    unsigned char lead = (unsigned char)text[at];
    size_t wanted = lead < 0xC0 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
    if (length != wanted || (length == 1 && lead >= 0x80))
        return 0xFFFD;
    uint32_t code = length == 1 ? lead : length == 2 ? lead & 0x1F : length == 3 ? lead & 0x0F : lead & 0x07;
    for (size_t i = 1; i < length; i++)
        code = code << 6 | ((unsigned char)text[at + i] & 0x3F);
    return code;
}

bool IsSpace(uint32_t c)
{
    return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029
        || c == 0x202F || c == 0x205F || c == 0x3000;
}

// a letter that a line can break beside
bool IsCjk(uint32_t c)
{
    return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFF00 && c <= 0xFFEF)
        || (c >= 0x20000 && c <= 0x3FFFF);
}

std::string FirstChars(const std::string& text, int count)
{
    size_t end = 0;
    for (int i = 0; i < count && end < text.size(); i++)
        end += CharLength(text, end);
    return text.substr(0, end);
}

std::string Plural(int64_t count, const char* unit)
{
    return std::to_string(count) + " " + unit + (count == 1 ? "" : "s") + " ago";
}

// where a line of [text] that starts at [from] can end, in order; the last is the text's end
std::vector<size_t> LineEnds(const std::string& text, size_t from)
{
    std::vector<size_t> ends;
    bool wasCjk = false;
    for (size_t at = from; at < text.size();)
    {
        size_t length = CharLength(text, at);
        bool isCjk = IsCjk(CodePoint(text, at, length));
        if (at > from && (text[at] == ' ' || isCjk || wasCjk))
            ends.push_back(at);
        wasCjk = isCjk;
        at += length;
    }
    ends.push_back(text.size());
    return ends;
}

std::string CutToFit(std::string text, const std::function<bool(const std::string&)>& fits)
{
    while (!text.empty() && !fits(text + ELLIPSIS))
    {
        while (((unsigned char)text.back() & 0xC0) == 0x80 && text.size() > 1)
            text.pop_back();
        text.pop_back();
    }
    return text + ELLIPSIS;
}

}

std::string LowerAscii(std::string text)
{
    for (char& c : text)
        c = (char)tolower((unsigned char)c);
    return text;
}

std::string SidewaysName(const std::string& title)
{
    std::string out;
    int count = 0;
    for (size_t at = 0; at < title.size() && count < MAX_NAME_LENGTH; count++)
    {
        size_t length = CharLength(title, at);
        uint32_t code = CodePoint(title, at, length);
        if (IsSpace(code))
            out += out.empty() || out.back() == ' ' ? "" : " ";
        else if (code >= 0xC0 && code - 0xC0 < PLAIN_LETTERS.size() && PLAIN_LETTERS[code - 0xC0] != '*')
            out += PLAIN_LETTERS[code - 0xC0];
        else if (code < 0x300 || code > 0x36F)
            out.append(title, at, length);
        at += length;
    }
    while (!out.empty() && out.back() == ' ')
        out.pop_back();
    return out;
}

std::string TitleInitials(const std::string& title)
{
    std::vector<std::string> words(1);
    for (char c : title)
    {
        if (c == ' ' && !words.back().empty())
            words.emplace_back();
        else if ((unsigned char)c >= 0x80 || isalnum((unsigned char)c))
            words.back() += c;
    }
    if (words.back().empty())
        words.pop_back();
    if (words.empty())
        return FirstChars(title.substr(std::min(title.find_first_not_of(' '), title.size())), 1);
    return words.size() == 1 ? FirstChars(words[0], 2) : FirstChars(words[0], 1) + FirstChars(words[1], 1);
}

std::string RelativeAge(int64_t timeMs, int64_t nowMs)
{
    int64_t hours = std::max<int64_t>(nowMs - timeMs, 0) / (60 * 60 * 1000), days = hours / 24;
    if (hours < 1)
        return "Just now";
    if (hours < 24)
        return std::to_string(hours) + " h ago";
    if (days < 2)
        return "Yesterday";
    if (days < 7)
        return Plural(days, "day");
    if (days < 14)
        return "Last week";
    if (days < 30)
        return Plural(days / 7, "week");
    if (days < 60)
        return "Last month";
    if (days < 365)
        return Plural(days / 30, "month");
    return days < 730 ? "Last year" : Plural(days / 365, "year");
}

std::string LastPlayedText(int64_t lastPlayedMs)
{
    if (lastPlayedMs <= 0)
        return "Not played";
    auto now = std::chrono::system_clock::now().time_since_epoch();
    return RelativeAge(lastPlayedMs, std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

std::string PlayTimeText(int64_t ms)
{
    int64_t minutes = ms / (60 * 1000), hours = minutes / 60;
    if (hours > 0)
        return std::to_string(hours) + " h " + std::to_string(minutes % 60) + " min";
    return minutes > 0 ? std::to_string(minutes) + " min" : "Under 1 min";
}

std::string SaveClashText(const std::string& otherFile)
{
    return "Same save name as " + otherFile;
}

WrappedTitle WrapTitle(const std::string& text, int maxLines, const std::function<bool(const std::string& line)>& fits)
{
    WrappedTitle out;
    size_t from = 0;
    while (from < text.size() || out.Lines.empty())
    {
        size_t end = from;
        for (size_t candidate : LineEnds(text, from))
        {
            if (!fits(text.substr(from, candidate - from)))
                break;
            end = candidate;
        }
        bool isLast = (int)out.Lines.size() == maxLines - 1;
        if (end < text.size() && (end == from || isLast))
        {
            out.Lines.push_back(CutToFit(text.substr(from), fits));
            out.IsWhole = false;
            return out;
        }
        out.Lines.push_back(text.substr(from, end - from));
        if (text.empty())
            break;
        from = end;
        while (from < text.size() && text[from] == ' ')
            from++;
    }
    return out;
}

}
