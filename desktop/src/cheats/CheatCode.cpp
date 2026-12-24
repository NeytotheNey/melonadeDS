#include "CheatCode.h"

#include <cstdio>

#include "miniz/miniz.h"

namespace Frontend
{

namespace
{

constexpr size_t WORD_DIGITS = 8;

int HexDigit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c |= 0x20;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

bool IsBlank(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

// the core copies the data that follows an E code by the length in the code, without looking at the code's end
bool StaysInside(const std::vector<uint32_t>& words)
{
    for (size_t i = 0; i < words.size(); i += 2)
    {
        if (words[i] >> 28 != 0xE)
            continue;
        size_t dataWords = ((size_t)words[i + 1] + 7) / 8 * 2;
        if (dataWords > words.size() - i - 2)
            return false;
        i += dataWords;
    }
    return true;
}

}

std::optional<CheatRom> CheatRomFromHeader(std::string_view header, const std::string& name)
{
    if (header.size() < ROM_HEADER_SIZE)
        return std::nullopt;
    // cheat databases leave out the CRC32's last inversion
    uint32_t checksum = ~(uint32_t)mz_crc32(MZ_CRC32_INIT, (const unsigned char*)header.data(), ROM_HEADER_SIZE);
    char text[WORD_DIGITS + 1];
    snprintf(text, sizeof(text), "%08X", checksum);
    return CheatRom {name, std::string(header.substr(0x0C, 4)), text};
}

std::string FormatCheatCode(std::string_view text)
{
    std::string code;
    size_t digits = 0;
    for (char c : text)
    {
        if (HexDigit(c) < 0)
            continue;
        if (digits > 0 && digits % WORD_DIGITS == 0)
            code += digits % (2 * WORD_DIGITS) == 0 ? '\n' : ' ';
        code += c >= 'a' ? (char)(c - 'a' + 'A') : c;
        digits++;
    }
    return code;
}

namespace
{

// pairs of eight hex digits, with blanks between them
std::optional<std::vector<uint32_t>> ReadWords(std::string_view text)
{
    std::vector<uint32_t> words;
    words.reserve(text.size() / (WORD_DIGITS + 1) + 1);
    for (size_t i = 0; i < text.size();)
    {
        if (IsBlank(text[i]))
        {
            i++;
            continue;
        }
        uint32_t word = 0;
        size_t digits = 0;
        for (; i < text.size() && !IsBlank(text[i]); i++)
        {
            int digit = HexDigit(text[i]);
            if (digit < 0 || ++digits > WORD_DIGITS)
                return std::nullopt;
            word = word << 4 | (uint32_t)digit;
        }
        if (digits != WORD_DIGITS)
            return std::nullopt;
        words.push_back(word);
    }
    if (words.empty() || words.size() % 2 != 0)
        return std::nullopt;
    return words;
}

}

std::optional<std::vector<uint32_t>> ParseCheatCode(std::string_view text)
{
    std::optional<std::vector<uint32_t>> words = ReadWords(text);
    return words && StaysInside(*words) ? words : std::nullopt;
}

const char* CheatCodeProblem(std::string_view text)
{
    if (text.empty())
        return "Code cannot be empty";
    std::optional<std::vector<uint32_t>> words = ReadWords(text);
    if (!words)
        return "Code format is invalid: it takes pairs of 8 digits, XXXXXXXX YYYYYYYY";
    return StaysInside(*words) ? nullptr : "An E line is short of data: its second half says how many bytes follow";
}

}
