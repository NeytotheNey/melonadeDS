// Built-in and user backgrounds (backgrounds.json); decoded off the UI thread; list is UI thread only.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "layout/LayoutModel.h"

namespace Frontend
{

// What a background's pixels are made from, copied for the decode worker.
struct BackgroundSource
{
    std::string Name;
    bool IsSvg = false;
    const unsigned char* Data = nullptr;
    size_t Size = 0;
    std::shared_ptr<const std::vector<uint8_t>> Bytes;
    std::filesystem::path Path;
};

// premultiplied RGBA rows, top row first
struct BackgroundImage
{
    std::vector<uint8_t> Rgba;
    int Width = 0, Height = 0;
    // an SVG, which is rasterized again when the surface's size changes (a raster image is only placed again)
    bool IsSvg = false;
};

// A decode job on a worker; the renderer never waits for it (it sets Cancel and drops the job).
struct BackgroundJob
{
    std::atomic<bool> Cancel {false};
    std::atomic<bool> Done {false};
    BackgroundImage Image;
    bool Ok = false;
    bool Cancelled = false;
    std::string Error;
    // a user's SVG the worker read, for the UI thread to keep
    std::shared_ptr<const std::vector<uint8_t>> SvgBytes;
};

class Backgrounds
{
public:
    struct Entry
    {
        std::string Id, Name;
        bool BuiltIn = false;
        // a built-in one's SVG, in the exe
        const unsigned char* Data = nullptr;
        size_t Size = 0;
        std::string FileName;
        // a user's one's file (empty when its uri isn't a file)
        std::filesystem::path Path;
    };

    // the built-in backgrounds, and [profileDir]'s backgrounds.json
    void Load(const std::filesystem::path& profileDir);
    // Adds [file] to backgrounds.json and rereads the list; returns its id or none with [error].
    std::optional<std::string> AddUserFile(const std::filesystem::path& file, std::string& error);
    const std::vector<Entry>& All() const { return Entries; }
    const Entry* Find(const std::string& id) const;

    // --background: "none", name, id or image file; [key] is the resulting id or "file:<path>"; false if not found.
    bool ResolveArgument(const std::string& text, std::string& key, std::string& error) const;
    // the name shown for a key
    std::string NameOf(const std::string& key) const;

    // What [key]'s pixels are made from, without reading; false with [error] if not a file background.
    bool Source(const std::string& key, BackgroundSource& out, std::string& error) const;
    // a user's SVG a decode read, kept for the next window size
    void CacheSvg(const std::string& key, std::shared_ptr<const std::vector<uint8_t>> bytes);
    // a background that couldn't be shown, logged once per key
    void Report(const std::string& key, const std::string& error);

private:
    std::filesystem::path Dir;
    std::vector<Entry> Entries;
    // the user's SVG files read so far, by key, so a resize doesn't read them again
    std::map<std::string, std::shared_ptr<const std::vector<uint8_t>>> SvgCache;
    std::map<std::string, bool> Reported;
};

// Decodes [source] for the surface on a worker thread; file caps 256 MB (SVG 16 MB) and never blocks.
std::shared_ptr<BackgroundJob> StartBackgroundDecode(BackgroundSource source, int surfaceWidth, int surfaceHeight, BackgroundMode mode, int maxSize);

}
