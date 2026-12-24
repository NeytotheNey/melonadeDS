// Text from cheat files, which can be in the encodings the R4 tools write, as clean UTF-8.
#pragma once

#include <string>
#include <string_view>

namespace Frontend
{

enum class CheatEncoding { Utf8, Gbk, Big5, ShiftJis, Latin1 };

class CheatTextDecoder
{
public:
    explicit CheatTextDecoder(CheatEncoding encoding);
    ~CheatTextDecoder();
    CheatTextDecoder(const CheatTextDecoder&) = delete;
    CheatTextDecoder& operator=(const CheatTextDecoder&) = delete;

    // [text] in valid UTF-8 without blanks around it, cut to [maxBytes]; what can't be read becomes U+FFFD
    std::string Decode(std::string_view text, size_t maxBytes);

private:
    std::string Convert(std::string_view text);

    CheatEncoding Encoding;
#ifndef _WIN32
    void* Converter;
#endif
};

}
