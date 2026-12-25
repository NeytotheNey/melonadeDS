// The atomic file write: a new file in place of the old one, or the old one kept
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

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
    RemoveTree(root, error);
    fs::create_directories(root, error);
    std::ofstream(root / "real") << "hello";
    bool linked = MakeLink("real", root / "link") && MakeLink("gone", root / "dead");
    std::error_code plainError, missingError, linkError, deadError, sizeError;
    fs::path plain = WriteTarget(root / "real", plainError), missing = WriteTarget(root / "new", missingError);
    fs::path target = linked ? WriteTarget(root / "link", linkError) : fs::path();
    if (linked)
        (void)WriteTarget(root / "dead", deadError);
    bool isSame = linked && ReadText(target) == "hello";
    uint64_t size = linked ? FileSize(root / "link", sizeError) : 0;
    RemoveTree(root, error);
    CHECK(!plainError && plain == root / "real");
    CHECK(!missingError && missing == root / "new");
    if (!linked)
        return;
    CHECK(!linkError && target.filename() == "real" && isSame);
    CHECK(deadError);
    CHECK(!sizeError && size == 5);
}

TEST(FileUtil, aWriteOnlyReplacesAFile)
{
    std::error_code error;
    fs::path root = fs::temp_directory_path(error) / "melonade-tests-fileutil-target";
    RemoveTree(root, error);
    fs::create_directories(root / "folder", error);
    std::vector<fs::path> refused {root / "folder"};
    if (MakeLink(root / "folder", root / "link", true))
        refused.push_back(root / "link");
#ifndef _WIN32
    if (mkfifo((root / "fifo").c_str(), 0600) == 0 && MakeLink("fifo", root / "fifo-link"))
        refused.insert(refused.end(), {root / "fifo", root / "fifo-link"});
    if (MakeLink("loop", root / "loop"))
        refused.push_back(root / "loop");
#endif
    size_t errors = 0;
    for (const fs::path& path : refused)
    {
        std::error_code targetError;
        (void)WriteTarget(path, targetError);
        errors += targetError ? 1 : 0;
    }
    bool isFolderDead = IsDeadLink(root / "folder"), isLinkDead = refused.size() < 2 || IsDeadLink(root / "link");
    RemoveTree(root, error);
    CHECK(errors == refused.size());
    CHECK(!isFolderDead && isLinkDead);
}

// the empty save a new game gets, but not where a link leads to one on a drive that is away
TEST(FileUtil, anEmptyFileIsMadeOnlyWhereNothingIs)
{
    std::error_code error;
    fs::path root = fs::temp_directory_path(error) / "melonade-tests-fileutil-ensure";
    RemoveTree(root, error);
    fs::create_directories(root / "drive", error);
    std::ofstream(root / "old.sav") << "old";
    bool made = EnsureFile(root / "new.sav") && fs::exists(root / "new.sav", error) && ReadText(root / "new.sav").empty();
    bool kept = EnsureFile(root / "old.sav") && ReadText(root / "old.sav") == "old";
    bool inNoFolder = EnsureFile(root / "none" / "new.sav");
    bool linked = MakeLink("drive/real.sav", root / "link.sav") && MakeLink("old.sav", root / "good.sav");
    bool isDead = linked && IsDeadLink(root / "link.sav"), isEnsured = linked && EnsureFile(root / "link.sav");
    bool isTargetMade = !IsMissing(root / "drive" / "real.sav");
    bool isGood = linked && !IsDeadLink(root / "good.sav") && EnsureFile(root / "good.sav") && ReadText(root / "old.sav") == "old";
    RemoveTree(root, error);
    CHECK(made && kept && !inNoFolder);
    if (!linked)
        return;
    CHECK(isDead && !isEnsured && !isTargetMade);
    CHECK(isGood);
}

TEST(FileUtil, aDeadLinkIsNotMissing)
{
    std::error_code error;
    fs::path root = fs::temp_directory_path(error) / "melonade-tests-fileutil-missing";
    RemoveTree(root, error);
    fs::create_directories(root, error);
    bool linked = MakeLink("gone", root / "link");
    bool isNoneMissing = IsMissing(root / "none") && IsMissing(root / "none" / "in-it"), isLinkMissing = IsMissing(root / "link");
    RemoveTree(root, error);
    CHECK(isNoneMissing);
    CHECK(!linked || !isLinkMissing);
}

TEST(FileUtil, foldersAreMadeWithTheirParents)
{
    std::error_code error, deepError, slashError, againError, fileError;
    fs::path root = fs::temp_directory_path(error) / "melonade-tests-fileutil-folders";
    RemoveTree(root, error);
    MakeFolders(root / "a" / "b" / "c", deepError);
    MakeFolders(root / "d" / "e" / "", slashError);
    MakeFolders(root / "a" / "b", againError);
    std::ofstream(root / "file") << "x";
    MakeFolders(root / "file" / "in-it", fileError);
    bool made = IsFolder(root / "a" / "b" / "c") && IsFolder(root / "d" / "e");
    RemoveTree(root, error);
    CHECK(!deepError && !slashError && !againError);
    CHECK(made);
    CHECK(fileError);
}

TEST(FileUtil, aRemovedTreeLeavesWhatItsLinksLeadTo)
{
    std::error_code error;
    fs::path root = fs::temp_directory_path(error) / "melonade-tests-fileutil-tree";
    for (bool isJunction : {false, true})
    {
        RemoveTree(root, error);
        fs::create_directories(root / "tree" / "in", error);
        fs::create_directories(root / "kept", error);
        std::ofstream(root / "tree" / "in" / "file") << "x";
        std::ofstream(root / "kept" / "file") << "kept";
        auto link = [&](const fs::path& at)
        {
#ifdef _WIN32
            if (isJunction)
                return MakeJunction(root / "kept", at);
#endif
            return MakeLink(root / "kept", at, true);
        };
        // (a junction only leads to a folder, and needs no right to make links)
        bool hasFileLink = !isJunction;
        if (!link(root / "tree" / "in" / "link") || !link(root / "top") || (hasFileLink && !MakeLink(root / "kept" / "file", root / "tree" / "file")))
        {
            RemoveTree(root, error);
            CHECK(!isJunction);
            continue;
        }
        bool areLinks = IsLink(root / "top") && IsLink(root / "tree" / "file") == hasFileLink && !IsLink(root / "tree") && !IsLink(root / "kept" / "file");
        std::error_code treeError, topError, missingError;
        uintmax_t removed = RemoveTree(root / "tree", treeError), top = RemoveTree(root / "top", topError);
        uintmax_t missing = RemoveTree(root / "tree", missingError);
        bool isGone = IsMissing(root / "tree") && IsMissing(root / "top");
        std::string kept = ReadText(root / "kept" / "file");
        RemoveTree(root, error);
        CHECK(areLinks);
        CHECK(!treeError && removed == (hasFileLink ? 5 : 4));
        CHECK(!topError && top == 1);
        CHECK(!missingError && missing == 0);
        CHECK(isGone);
        CHECK(kept == "kept");
    }
}

TEST(FileUtil, aFolderThatTakesNoFileIsNotWritable)
{
    std::error_code error;
    fs::path root = fs::temp_directory_path(error) / "melonade-tests-fileutil-writable";
    fs::remove_all(root, error);
    fs::create_directories(root, error);
    bool canWrite = CanWriteIn(root), leavesNothing = fs::is_empty(root, error);
    std::ofstream(root / "file") << "x";
    bool canWriteInFile = CanWriteIn(root / "file");
#ifndef _WIN32
    fs::permissions(root, fs::perms::owner_read | fs::perms::owner_exec, error);
    bool canWriteReadOnly = CanWriteIn(root);
    fs::permissions(root, fs::perms::owner_all, error);
    CHECK(!canWriteReadOnly || geteuid() == 0);
#endif
    fs::remove_all(root, error);
    CHECK(canWrite);
    CHECK(leavesNothing);
    CHECK(!canWriteInFile);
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
