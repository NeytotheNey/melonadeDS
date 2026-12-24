#include "XmlReader.h"

#include <algorithm>
#include <charconv>
#include <cstdint>

namespace Frontend
{

namespace
{

constexpr std::string_view BLANKS = " \t\r\n";

void AppendUtf8(std::string& text, uint32_t c)
{
    if (c < 0x80)
        text += (char)c;
    else if (c < 0x800)
    {
        text += (char)(0xC0 | c >> 6);
        text += (char)(0x80 | (c & 0x3F));
    }
    else if (c < 0x10000)
    {
        text += (char)(0xE0 | c >> 12);
        text += (char)(0x80 | (c >> 6 & 0x3F));
        text += (char)(0x80 | (c & 0x3F));
    }
    else
    {
        text += (char)(0xF0 | c >> 18);
        text += (char)(0x80 | (c >> 12 & 0x3F));
        text += (char)(0x80 | (c >> 6 & 0x3F));
        text += (char)(0x80 | (c & 0x3F));
    }
}

// Adds what "&[name];" stands for; false when it's none of XML's own, as a DOCTYPE's aren't read
bool AppendEntity(std::string& text, std::string_view name)
{
    constexpr std::pair<std::string_view, char> NAMED[] = {{"lt", '<'}, {"gt", '>'}, {"amp", '&'}, {"quot", '"'}, {"apos", '\''}};
    for (const auto& [entity, c] : NAMED)
    {
        if (name == entity)
        {
            text += c;
            return true;
        }
    }
    if (name.size() < 2 || name[0] != '#')
        return false;
    bool isHex = name[1] == 'x';
    name.remove_prefix(isHex ? 2 : 1);
    uint32_t c = 0;
    auto [end, error] = std::from_chars(name.data(), name.data() + name.size(), c, isHex ? 16 : 10);
    if (error != std::errc() || end != name.data() + name.size() || c == 0 || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000))
        return false;
    AppendUtf8(text, c);
    return true;
}

}

XmlReader::XmlReader(std::string_view file) : File(file)
{
    constexpr std::string_view BYTE_ORDER_MARK = "\xEF\xBB\xBF";
    if (File.substr(0, BYTE_ORDER_MARK.size()) == BYTE_ORDER_MARK)
        At = BYTE_ORDER_MARK.size();
    ReadDeclaration();
}

void XmlReader::ReadDeclaration()
{
    std::string_view rest = File.substr(At);
    size_t end = rest.find("?>");
    if (rest.substr(0, 5) != "<?xml" || end == std::string_view::npos)
        return;
    std::string_view declaration = rest.substr(0, end);
    size_t name = declaration.find("encoding");
    size_t open = name == std::string_view::npos ? name : declaration.find_first_of("\"'", name);
    size_t close = open == std::string_view::npos ? open : declaration.find(declaration[open], open + 1);
    if (close != std::string_view::npos)
        DeclaredEncoding = declaration.substr(open + 1, close - open - 1);
}

XmlReader::Token XmlReader::Fail()
{
    HasFailed = true;
    return Token::Bad;
}

bool XmlReader::SkipPast(std::string_view end)
{
    size_t found = File.find(end, At);
    if (found == std::string_view::npos)
        return false;
    At = found + end.size();
    return true;
}

bool XmlReader::SkipDoctype()
{
    // an internal subset's own declarations end in the same bracket
    size_t end = File.find_first_of("[>", At);
    if (end == std::string_view::npos)
        return false;
    At = end;
    return File[end] == '>' ? SkipPast(">") : SkipPast("]") && SkipPast(">");
}

XmlReader::Token XmlReader::Next()
{
    if (HasFailed)
        return Token::Bad;
    if (IsEmptyElement)
    {
        IsEmptyElement = false;
        Open.pop_back();
        return Token::End;
    }
    while (At < File.size())
    {
        std::string_view rest = File.substr(At);
        if (rest[0] != '<')
            return ReadText();
        if (rest.substr(0, 9) == "<![CDATA[")
            return ReadCData();
        bool isSkipped = true;
        if (rest.substr(0, 4) == "<!--")
            isSkipped = SkipPast("-->");
        else if (rest.substr(0, 2) == "<?")
            isSkipped = SkipPast("?>");
        else if (rest.substr(0, 2) == "<!")
            isSkipped = SkipDoctype();
        else
            return ReadTag();
        if (!isSkipped)
            return Fail();
    }
    return Open.empty() && HasRoot ? Token::Done : Fail();
}

XmlReader::Token XmlReader::ReadTag()
{
    bool isEnd = At + 1 < File.size() && File[At + 1] == '/';
    size_t start = At + (isEnd ? 2 : 1), end = start;
    // a ">" in quotes is an attribute's
    for (char quote = 0; end < File.size() && (quote || File[end] != '>'); end++)
    {
        char c = File[end];
        if (quote)
            quote = c == quote ? 0 : quote;
        else if (c == '"' || c == '\'')
            quote = c;
    }
    if (end >= File.size())
        return Fail();
    std::string_view tag = File.substr(start, end - start);
    At = end + 1;
    bool isEmpty = !isEnd && !tag.empty() && tag.back() == '/';
    if (isEmpty)
        tag.remove_suffix(1);
    ElementName = tag.substr(0, tag.find_first_of(BLANKS));
    if (ElementName.empty())
        return Fail();
    if (isEnd)
    {
        if (Open.empty() || Open.back() != ElementName)
            return Fail();
        Open.pop_back();
        return Token::End;
    }
    if (Open.size() >= MAX_DEPTH || (Open.empty() && HasRoot))
        return Fail();
    HasRoot = true;
    Open.push_back(ElementName);
    IsEmptyElement = isEmpty;
    return Token::Start;
}

XmlReader::Token XmlReader::ReadText()
{
    size_t end = std::min(File.find('<', At), File.size());
    std::string_view raw = File.substr(At, end - At);
    At = end;
    Content.clear();
    while (!raw.empty())
    {
        size_t entity = std::min(raw.find('&'), raw.size());
        Content += raw.substr(0, entity);
        raw.remove_prefix(entity);
        if (raw.empty())
            break;
        // a stray "&" stays as it is
        constexpr size_t MAX_ENTITY = 12;
        size_t close = raw.substr(0, MAX_ENTITY).find(';');
        bool isKnown = close != std::string_view::npos && AppendEntity(Content, raw.substr(1, close - 1));
        if (!isKnown)
            Content += '&';
        raw.remove_prefix(isKnown ? close + 1 : 1);
    }
    // only blanks may be outside the root
    return Open.empty() && Content.find_first_not_of(BLANKS) != std::string::npos ? Fail() : Token::Text;
}

XmlReader::Token XmlReader::ReadCData()
{
    size_t start = At + 9;
    if (Open.empty() || !SkipPast("]]>"))
        return Fail();
    Content = File.substr(start, At - 3 - start);
    return Token::Text;
}

}
