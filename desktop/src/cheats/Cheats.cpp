#include "Cheats.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <optional>
#include <utility>

#include "CheatParsers.h"
#include "CheatText.h"
#include "GbaCheats.h"
#include "PosixCompat.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

constexpr uintmax_t MAX_FILE_SIZE = 256 * 1024 * 1024;
constexpr size_t READ_SIZE = 1024 * 1024;

// [path]'s contents, none when it can't be read whole, with why in [error]; nothing in [error] when it was cancelled
std::optional<std::string> ReadCheatFile(const fs::path& path, const std::atomic<bool>& isCancelled, std::string& error)
{
    std::error_code sizeError;
    uintmax_t size = fs::is_regular_file(path, sizeError) ? fs::file_size(path, sizeError) : 0;
    std::ifstream file(path, std::ios::binary);
    if (sizeError || !file)
    {
        error = "the file can't be read";
        return std::nullopt;
    }
    if (size > MAX_FILE_SIZE)
    {
        error = "the file is too large";
        return std::nullopt;
    }
    std::string data((size_t)size, 0);
    for (size_t at = 0; at < data.size(); at += READ_SIZE)
    {
        if (isCancelled)
            return std::nullopt;
        if (!file.read(data.data() + at, (std::streamsize)std::min(READ_SIZE, data.size() - at)))
        {
            error = "the file can't be read";
            return std::nullopt;
        }
    }
    return data;
}

}

CheatImportResult ImportCheatFile(const fs::path& path, const fs::path& file, const std::atomic<bool>& isCancelled,
    const std::function<void(const std::string& game, float progress)>& onProgress)
{
    CheatImportResult result;
    std::string extension = PathToUtf8(path.extension());
    bool isXml = _stricmp(extension.c_str(), ".xml") == 0;
    if (!isXml && _stricmp(extension.c_str(), ".dat") != 0)
    {
        result.Error = "it's neither an .xml nor a .dat file";
        return result;
    }
    std::optional<std::string> data = ReadCheatFile(path, isCancelled, result.Error);
    CheatDb db;
    bool isWritten = data && db.Open(file) && db.BeginImport();
    if (!isWritten)
    {
        if (data)
            result.Error = "the cheat database can't be written";
        result.Outcome = isCancelled ? CheatImportResult::Kind::Cancelled : result.Outcome;
        return result;
    }
    auto onGame = [&](const ParsedGame& game, float progress)
    {
        isWritten = db.ImportGame(game);
        result.Games++;
        for (const ParsedFolder& folder : game.Folders)
            result.Cheats += folder.Cheats.size();
        onProgress(game.Rom.Name, progress);
        return isWritten && !isCancelled;
    };
    CheatParseResult parsed = isXml ? ParseXmlCheats(*data, onGame) : ParseUsrCheats(*data, onGame);
    // the player's old cheats stay when the new file has none
    if (parsed.IsOk && result.Games == 0)
        parsed = {false, "", "the file has no cheats"};
    // asked once, as it can change until the commit
    bool wasCancelled = isCancelled;
    if (parsed.IsOk && !wasCancelled)
        isWritten = db.CommitImport(parsed.DatabaseName);
    else
        db.CancelImport();
    if (wasCancelled)
        result.Outcome = CheatImportResult::Kind::Cancelled;
    else if (!isWritten)
        result.Error = "the cheat database can't be written";
    else if (!parsed.IsOk)
        result.Error = parsed.Error;
    else
        result.Outcome = CheatImportResult::Kind::Done;
    return result;
}

GbaCheatImport ImportGbaCheatFile(CheatDb& db, const fs::path& path, const CheatRom& rom)
{
    using Kind = GbaCheatImport::Kind;
    GbaCheatImport result;
    std::error_code error;
    // one byte more than the parser takes says it's too large
    std::string data(GBA_CHEAT_FILE_BYTES + 1, 0);
    std::ifstream file(path, std::ios::binary);
    if (!fs::is_regular_file(path, error) || !file)
        return result;
    file.read(data.data(), (std::streamsize)data.size());
    if (file.bad())
        return result;
    data.resize((size_t)file.gcount());
    GbaCheatFile parsed = ParseGbaCheats(data);
    if (parsed.Result != GbaCheatFile::Kind::Cheats)
    {
        result.Outcome = parsed.Result == GbaCheatFile::Kind::Empty ? Kind::Empty : parsed.Result == GbaCheatFile::Kind::TooLarge ? Kind::TooLarge : Kind::Unsupported;
        return result;
    }
    result.Cheats = parsed.Cheats.size();
    result.Skipped = parsed.Skipped;
    result.Folder = CheatTextDecoder(CheatEncoding::Utf8).Decode(PathToUtf8(path.stem()), 512);
    if (result.Folder.empty())
        result.Folder = "Cheat file";
    result.Outcome = Kind::Done;
    if (parsed.Cheats.empty())
        return result;
    // a second import of the same file would double every cheat
    std::vector<CheatFolder> folders = db.Folders(db.FindGame(rom));
    if (std::any_of(folders.begin(), folders.end(), [&](const CheatFolder& folder) { return folder.Name == result.Folder; }))
        result.Outcome = Kind::FolderExists;
    else if (!db.AddFolder(rom, ParsedFolder {result.Folder, std::move(parsed.Cheats)}))
        result.Outcome = Kind::WriteFailed;
    return result;
}

Cheats::~Cheats()
{
    while (!Close(std::chrono::hours(1)))
    {
    }
}

void Cheats::Open(const fs::path& profileDir)
{
    File = profileDir / "cheats.db";
    IsWorkerDone = false;
    Worker = std::thread([this] { Work(); });
}

void Cheats::Stop()
{
    IsImportCancelled = true;
    std::lock_guard guard(Lock);
    IsStopping = true;
    Wake.notify_all();
}

bool Cheats::Close(std::chrono::milliseconds limit)
{
    Stop();
    {
        std::unique_lock guard(Lock);
        if (!Wake.wait_for(guard, limit, [this] { return IsWorkerDone && IsImporterDone; }))
            return false;
    }
    if (Worker.joinable())
        Worker.join();
    if (Importer.joinable())
        Importer.join();
    return true;
}

void Cheats::Queue(Job job)
{
    std::lock_guard guard(Lock);
    Jobs.push_back(std::move(job));
    Wake.notify_all();
}

// The changes still queued at the end are made, as the player saw them.
void Cheats::Work()
{
    CheatDb db;
    (void)db.Open(File);
    std::unique_lock guard(Lock);
    while (true)
    {
        Wake.wait(guard, [this] { return IsStopping || !Jobs.empty(); });
        if (Jobs.empty())
            break;
        Job job = std::move(Jobs.front());
        Jobs.pop_front();
        guard.unlock();
        job(db);
        guard.lock();
    }
    guard.unlock();
    db.Close();
    guard.lock();
    IsWorkerDone = true;
    Wake.notify_all();
}

void Cheats::Changed()
{
    ChangeCount++;
    OnChanged();
}

void Cheats::Change(std::function<bool(CheatDb&)> change, std::function<void(bool isOk)> done)
{
    Ask<bool>(std::move(change), [this, done = std::move(done)](bool isOk)
    {
        Changed();
        if (done)
            done(isOk);
    });
}

std::optional<std::vector<std::string>> Cheats::EnabledCodesNow(const CheatRom& rom) const
{
    CheatDb db;
    return db.OpenToRead(File) ? db.EnabledCodes(rom) : std::nullopt;
}

bool Cheats::StartImport(const std::string& path)
{
    {
        std::lock_guard guard(Lock);
        if (!IsImporterDone || IsStopping)
            return false;
        IsImporterDone = false;
        Import = {true, 0, ""};
    }
    // the last one's thread, which is past its work
    if (Importer.joinable())
        Importer.join();
    IsImportCancelled = false;
    Importer = std::thread([this, path] { RunImport(PathFromUtf8(path)); });
    return true;
}

Cheats::ImportStatus Cheats::GetImport() const
{
    std::lock_guard guard(Lock);
    return Import;
}

void Cheats::RunImport(const fs::path& path)
{
    auto start = std::chrono::steady_clock::now();
    CheatImportResult result = ImportCheatFile(path, File, IsImportCancelled, [this](const std::string& game, float progress)
    {
        std::lock_guard guard(Lock);
        Import.Game = game;
        Import.Progress = progress;
    });
    double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (result.Outcome == CheatImportResult::Kind::Done)
        printf("cheats: imported %zu cheats for %zu games in %.2f s\n", result.Cheats, result.Games, seconds);
    else
        printf("cheats: import %s\n", result.Outcome == CheatImportResult::Kind::Cancelled ? "cancelled" : ("failed: " + result.Error).c_str());
    fflush(stdout);
    PostToUi([this, result]
    {
        Changed();
        OnImportDone(result);
    });
    std::lock_guard guard(Lock);
    Import = {};
    IsImporterDone = true;
    Wake.notify_all();
}

}
