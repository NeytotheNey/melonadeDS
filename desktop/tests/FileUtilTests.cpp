// The atomic file write: a new file in place of the old one, or the old one kept
#include <filesystem>
#include <fstream>
#include <string>

#include "FileUtil.h"
#include "Test.h"
#include "TestLinks.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

// at most 64 bytes, so a file replaced by a link to /dev/full can't read forever
std::string ReadText(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    std::string text(64, '\0');
    in.read(text.data(), (std::streamsize)text.size());
    text.resize((size_t)in.gcount());
    return text;
}

}

TEST(FileUtil, aWriteReplacesTheFileAndLeavesNoTempFile)
{
    std::error_code error;
    fs::path root = fs::temp_directory_path(error) / "melonade-tests-fileutil";
    fs::remove_all(root, error);
    fs::path file = root / "sub" / "a.json";
    std::string first = "first", second = "second, longer";
    bool wroteFirst = WriteFileAtomically(file, first.data(), first.size());
    bool wroteSecond = WriteFileAtomically(file, second.data(), second.size());
    std::string text = ReadText(file);
    bool tempLeft = fs::exists(root / "sub" / "a.json.tmp", error);
    fs::remove_all(root, error);
    CHECK(wroteFirst);
    CHECK(wroteSecond);
    CHECK(second == text);
    CHECK(!tempLeft);
}

TEST(FileUtil, aWriteToALinkGoesToItsTarget)
{
    std::error_code error;
    fs::path root = fs::temp_directory_path(error) / "melonade-tests-fileutil-link";
    RemoveTree(root);
    fs::create_directories(root, error);
    std::ofstream(root / "real") << "hello";
    bool linked = MakeLink("real", root / "link") && MakeLink("gone", root / "dead");
    std::error_code plainError, missingError, linkError, deadError, sizeError;
    fs::path plain = WriteTarget(root / "real", plainError), missing = WriteTarget(root / "new", missingError);
    fs::path target = linked ? WriteTarget(root / "link", linkError) : fs::path();
    if (linked)
        (void)WriteTarget(root / "dead", deadError);
    bool isSame = linked && fs::equivalent(target, root / "real", error);
    uint64_t size = linked ? FileSize(root / "link", sizeError) : 0;
    RemoveTree(root);
    CHECK(!plainError && plain == root / "real");
    CHECK(!missingError && missing == root / "new");
    if (!linked)
        return;
    CHECK(!linkError && target.filename() == "real" && isSame);
    CHECK(deadError);
    CHECK(!sizeError && size == 5);
}

#ifndef _WIN32
// a disk that fills while the temp file is written: the last buffer fails only at close, and the old file stays (DSK-3)
TEST(FileUtil, aWriteThatFailsAtCloseKeepsTheOldFile)
{
    std::error_code error;
    fs::path root = fs::temp_directory_path(error) / "melonade-tests-fileutil-full";
    fs::remove_all(root, error);
    fs::create_directories(root, error);
    fs::path file = root / "a.json";
    {
        std::ofstream out(file, std::ios::binary);
        out << "good";
    }
    // the temp file is /dev/full, whose writes fail with "no space left"
    fs::create_symlink("/dev/full", root / "a.json.tmp", error);
    bool linked = !error;
    std::string text = "small enough to stay in the stream's buffer until it closes";
    bool wrote = WriteFileAtomically(file, text.data(), text.size());
    std::string kept = ReadText(file);
    bool tempLeft = fs::exists(fs::symlink_status(root / "a.json.tmp", error));
    fs::remove_all(root, error);
    CHECK(linked);
    CHECK(!wrote);
    CHECK(std::string("good") == kept);
    CHECK(!tempLeft);
}
#endif

}
