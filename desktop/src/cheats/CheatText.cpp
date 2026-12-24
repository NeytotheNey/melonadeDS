#include "CheatText.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <iconv.h>

#include <cerrno>
#include <cstdio>
#endif

#include <algorithm>

namespace Frontend
{

namespace
{

constexpr const char* REPLACEMENT = "\xEF\xBF\xBD";
constexpr std::string_view BLANKS = " \t\r\n";

// the length of the UTF-8 character [text] starts with, or 0 when it isn't one
size_t Utf8CharLength(std::string_view text)
{
    unsigned char first = text[0];
    size_t length = first < 0x80 ? 1 : first >= 0xC2 && first < 0xE0 ? 2 : first >= 0xE0 && first < 0xF0 ? 3 : first >= 0xF0 && first < 0xF5 ? 4 : 0;
    if (length == 0 || length > text.size())
        return 0;
    for (size_t i = 1; i < length; i++)
    {
        if (((unsigned char)text[i] & 0xC0) != 0x80)
            return 0;
    }
    unsigned char second = length > 1 ? text[1] : 0;
    // overlong forms, surrogates, and what's past U+10FFFF
    bool isBad = (first == 0xE0 && second < 0xA0) || (first == 0xED && second >= 0xA0) || (first == 0xF0 && second < 0x90) || (first == 0xF4 && second >= 0x90);
    return isBad ? 0 : length;
}

std::string ValidUtf8(std::string_view text)
{
    std::string valid;
    valid.reserve(text.size());
    while (!text.empty())
    {
        size_t length = Utf8CharLength(text);
        if (length > 0)
            valid += text.substr(0, length);
        else
            valid += REPLACEMENT;
        text.remove_prefix(std::max<size_t>(length, 1));
    }
    return valid;
}

#ifndef _WIN32
const char* IconvName(CheatEncoding encoding)
{
    switch (encoding)
    {
    case CheatEncoding::Gbk: return "GBK";
    case CheatEncoding::Big5: return "BIG5";
    case CheatEncoding::ShiftJis: return "CP932";
    case CheatEncoding::Latin1: return "CP1252";
    default: return nullptr;
    }
}

const iconv_t NO_CONVERTER = (iconv_t)-1;
#endif

}

#ifdef _WIN32
CheatTextDecoder::CheatTextDecoder(CheatEncoding encoding) : Encoding(encoding) {}
CheatTextDecoder::~CheatTextDecoder() = default;

std::string CheatTextDecoder::Convert(std::string_view text)
{
    UINT page = Encoding == CheatEncoding::Gbk ? 936 : Encoding == CheatEncoding::Big5 ? 950 : Encoding == CheatEncoding::ShiftJis ? 932 : 1252;
    std::wstring wide(text.size(), 0);
    wide.resize((size_t)std::max(MultiByteToWideChar(page, 0, text.data(), (int)text.size(), wide.data(), (int)wide.size()), 0));
    std::string utf8(wide.size() * 3, 0);
    if (!wide.empty())
        utf8.resize((size_t)std::max(WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), utf8.data(), (int)utf8.size(), nullptr, nullptr), 0));
    return utf8;
}
#else
CheatTextDecoder::CheatTextDecoder(CheatEncoding encoding) : Encoding(encoding), Converter(NO_CONVERTER)
{
    const char* name = IconvName(encoding);
    if (!name)
        return;
    Converter = iconv_open("UTF-8", name);
    if (Converter == NO_CONVERTER)
        fprintf(stderr, "cheats: the system can't read %s text\n", name);
}

CheatTextDecoder::~CheatTextDecoder()
{
    if (Converter != NO_CONVERTER)
        iconv_close(Converter);
}

std::string CheatTextDecoder::Convert(std::string_view text)
{
    if (Converter == NO_CONVERTER)
        return ValidUtf8(text);
    (void)iconv(Converter, nullptr, nullptr, nullptr, nullptr);
    std::string utf8;
    char* in = const_cast<char*>(text.data());
    size_t inLeft = text.size();
    char buffer[256];
    while (inLeft > 0)
    {
        char* out = buffer;
        size_t outLeft = sizeof(buffer);
        size_t result = iconv(Converter, &in, &inLeft, &out, &outLeft);
        utf8.append(buffer, sizeof(buffer) - outLeft);
        // anything but a full buffer is a byte that can't be read
        if (result == (size_t)-1 && errno != E2BIG)
        {
            utf8 += REPLACEMENT;
            in++;
            inLeft--;
        }
    }
    return utf8;
}
#endif

std::string CheatTextDecoder::Decode(std::string_view text, size_t maxBytes)
{
    // no encoding here needs more than two bytes for one of UTF-8, so the rest would be cut off anyway
    text = text.substr(0, 2 * maxBytes);
    std::string decoded = Encoding == CheatEncoding::Utf8 ? ValidUtf8(text) : Convert(text);
    size_t start = decoded.find_first_not_of(BLANKS);
    if (start == std::string::npos)
        return "";
    decoded = decoded.substr(start, decoded.find_last_not_of(BLANKS) - start + 1);
    if (decoded.size() > maxBytes)
    {
        size_t end = maxBytes;
        while (end > 0 && ((unsigned char)decoded[end] & 0xC0) == 0x80)
            end--;
        decoded.resize(end);
    }
    return decoded;
}

}
