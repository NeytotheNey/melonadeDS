// What the library says about its games, as the app does; plain text, tested without ImGui.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Ui
{

// lowercased ASCII letters, for the search and the sort
std::string LowerAscii(std::string text);
// All of [title] on one line without its accents, for the big letters at the side of the picture (the app's sidewaysName).
std::string SidewaysName(const std::string& title);
// what stands for a game without an icon: the first letters of its title's first two words, or the first two of a single word
std::string TitleInitials(const std::string& title);

// How long ago [timeMs] was at [nowMs], both in ms since 1970 ("Just now", "3 h ago", "Yesterday", "Last week", "2 months ago").
std::string RelativeAge(int64_t timeMs, int64_t nowMs);
// the same up to now, or "Not played" for 0
std::string LastPlayedText(int64_t lastPlayedMs);
// "12 h 5 min", "5 min" or "Under 1 min"
std::string PlayTimeText(int64_t ms);

// why neither the game nor [otherFile], for the other system, starts
std::string SaveClashText(const std::string& otherFile);

// [text] on lines that [fits], broken at spaces and between Chinese, Japanese or Korean letters.
struct WrappedTitle
{
    std::vector<std::string> Lines;
    bool IsWhole = true; // false: more than [maxLines], or a word was too wide, and the last line ends in an ellipsis
};
WrappedTitle WrapTitle(const std::string& text, int maxLines, const std::function<bool(const std::string& line)>& fits);

}
