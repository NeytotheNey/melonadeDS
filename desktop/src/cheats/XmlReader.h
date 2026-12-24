// A small reader for the XML cheat files: elements and their text in order, without attributes, entity definitions or a tree.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace Frontend
{

class XmlReader
{
public:
    enum class Token { Start, End, Text, Done, Bad };

    explicit XmlReader(std::string_view file);

    // The next piece; after Bad (not well formed, or elements too deep) nothing more comes. An empty element gives Start and End.
    Token Next();
    // the element of the last Start or End
    std::string_view Name() const { return ElementName; }
    // the last Text, still in the file's encoding, with its entities resolved (those past ASCII as UTF-8)
    const std::string& Text() const { return Content; }
    size_t Position() const { return At; }
    // the names of the open elements, the root first
    const std::vector<std::string_view>& Path() const { return Open; }
    // the XML declaration's encoding, as written; empty without one
    std::string_view Encoding() const { return DeclaredEncoding; }

private:
    static constexpr size_t MAX_DEPTH = 32;

    Token Fail();
    Token ReadTag();
    Token ReadText();
    Token ReadCData();
    // past [end], or false when the file has none
    bool SkipPast(std::string_view end);
    bool SkipDoctype();
    void ReadDeclaration();

    std::string_view File, ElementName, DeclaredEncoding;
    std::string Content;
    std::vector<std::string_view> Open;
    size_t At = 0;
    bool IsEmptyElement = false, HasRoot = false, HasFailed = false;
};

}
