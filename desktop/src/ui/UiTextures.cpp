#include "Ui.h"

#include <algorithm>
#include <cstdio>

#include "ArtImage.h"
#include "CoverBackdrop.h"
#include "ImageFile.h"
#include "Settings.h"

namespace Ui
{

namespace
{

// takes [suffix] off the end of [key]; false when it isn't there
bool TakeSuffix(std::string& key, std::string_view suffix)
{
    if (!key.ends_with(suffix))
        return false;
    key.resize(key.size() - suffix.size());
    return true;
}

}

void App::DeleteDroppedTextures()
{
    glDeleteTextures((GLsizei)DroppedTextures.size(), DroppedTextures.data());
    DroppedTextures.clear();
}

GLuint App::IconTexture(long long key, const std::shared_ptr<const std::vector<unsigned char>>& icon)
{
    if (!icon || icon->size() != 32 * 32 * 4)
        return 0;
    const std::vector<unsigned char>& rgba = *icon;
    IconTex& texture = IconTextures[key];
    if (texture.Id && texture.Data == icon)
        return texture.Id;
    if (!texture.Id)
        glGenTextures(1, &texture.Id);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture.Id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 32, 32, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glBindTexture(GL_TEXTURE_2D, 0);
    texture.Data = icon;
    return texture.Id;
}

GLuint App::Thumbnail(const std::filesystem::path& file, long long stamp, int& width, int& height)
{
    Texture& texture = Textures[file];
    if (!texture.Id || texture.Stamp != stamp)
    {
        std::vector<unsigned char> rgba;
        int w = 0, h = 0;
        if (!Frontend::ReadImage(file, rgba, w, h))
        {
            if (texture.Id)
                glDeleteTextures(1, &texture.Id);
            texture = {};
            Textures.erase(file);
            return 0;
        }
        if (!texture.Id)
            glGenTextures(1, &texture.Id);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture.Id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        glBindTexture(GL_TEXTURE_2D, 0);
        texture.Stamp = stamp;
        texture.W = w;
        texture.H = h;
    }
    width = texture.W;
    height = texture.H;
    return texture.Id;
}

GLuint App::ArtTexture(const std::string& file, uint64_t stamp, bool topScreen, int& width, int& height)
{
    width = height = 0;
    if (file.empty())
        return 0;
    // (a whole screen's file is its own key, not copied: the popups ask for theirs every frame)
    std::string topKey;
    if (topScreen)
        topKey = file + "#top";
    const std::string& key = topScreen ? topKey : file;
    ArtTex& texture = ArtTextures[key];
    texture.LastUsed = FrameNumber;
    // the file saved again since (art replaced, or cleared and downloaded again): read again
    if (texture.Stamp != stamp)
    {
        if (texture.Id)
            glDeleteTextures(1, &texture.Id);
        texture.Id = 0;
        texture.Failed = false;
        texture.Queued = false;
        texture.Stamp = stamp;
    }
    if (texture.Id)
    {
        width = texture.W;
        height = texture.H;
        return texture.Id;
    }
    // for BackdropTexture, also while it's tried again; the art's callers don't look at a size without a texture
    if (texture.Failed)
        width = height = -1;
    // (one that failed is tried again after a while: the sync may have saved it since)
    if ((texture.Failed && FrameNumber - texture.FailedAt < 600) || texture.Queued)
        return 0;
    texture.Queued = true;
    {
        std::lock_guard guard(ArtLock);
        ArtQueue.push_back({key, stamp});
        if (!ArtWorker.joinable())
        {
            ArtStopping = false;
            ArtWorker = std::thread([this]
            {
                std::unique_lock lock(ArtLock);
                for (;;)
                {
                    ArtWake.wait(lock, [&] { return ArtStopping || !ArtQueue.empty(); });
                    if (ArtStopping)
                        return;
                    // the newest first: what's on screen now, after a fast scroll
                    ArtJob job = ArtQueue.back();
                    ArtQueue.pop_back();
                    lock.unlock();
                    std::string file = job.Key;
                    bool backdrop = TakeSuffix(file, BACKDROP_KEY);
                    bool top = TakeSuffix(file, "#top");
                    Frontend::ArtPixels pixels;
                    bool ok = Frontend::LoadArt(Frontend::PathFromUtf8(file), backdrop ? BACKDROP_SIZE : 512, top, pixels);
                    if (ok && backdrop)
                        BlurBackdrop(pixels);
                    lock.lock();
                    ArtDecoded decoded;
                    decoded.Key = job.Key;
                    decoded.Stamp = job.Stamp;
                    if (ok)
                    {
                        decoded.Rgba = std::move(pixels.Rgba);
                        decoded.W = pixels.Width;
                        decoded.H = pixels.Height;
                    }
                    ArtDone.push_back(std::move(decoded));
                }
            });
        }
    }
    ArtWake.notify_all();
    return 0;
}

Backdrop BackdropTexture(App& app, const std::string& file, uint64_t stamp)
{
    if (file.empty())
        return {BackdropState::Failed};
    int width = 0, height = 0;
    GLuint texture = app.ArtTexture(file + std::string(BACKDROP_KEY), stamp, false, width, height);
    if (!texture)
        return {width < 0 ? BackdropState::Failed : BackdropState::Loading};
    return {BackdropState::Ready, texture, width, height};
}

bool App::ArtPending()
{
    {
        std::lock_guard guard(ArtLock);
        if (!ArtQueue.empty() || !ArtDone.empty())
            return true;
    }
    for (const auto& [key, texture] : ArtTextures)
    {
        if (texture.Queued)
            return true;
    }
    return false;
}

void App::UploadArt()
{
    std::vector<ArtDecoded> done;
    {
        std::lock_guard guard(ArtLock);
        // a few a frame, so a screen full of new art doesn't stall one
        size_t n = std::min<size_t>(ArtDone.size(), 8);
        for (size_t i = 0; i < n; i++)
            done.push_back(std::move(ArtDone[i]));
        ArtDone.erase(ArtDone.begin(), ArtDone.begin() + n);
    }
    for (ArtDecoded& d : done)
    {
        auto it = ArtTextures.find(d.Key);
        // (an older stamp's, or one evicted meanwhile)
        if (it == ArtTextures.end() || it->second.Stamp != d.Stamp)
            continue;
        ArtTex& texture = it->second;
        texture.Queued = false;
        if (d.Rgba.empty())
        {
            texture.Failed = true;
            texture.FailedAt = FrameNumber;
            printf("ui: can't read the art %s\n", d.Key.c_str());
            fflush(stdout);
            continue;
        }
        glGenTextures(1, &texture.Id);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture.Id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, d.W, d.H, 0, GL_RGBA, GL_UNSIGNED_BYTE, d.Rgba.data());
        glBindTexture(GL_TEXTURE_2D, 0);
        texture.W = d.W;
        texture.H = d.H;
    }
    // over 160 (about 160 MB at most), the ones not drawn for the last few seconds go, the longest unused first
    constexpr size_t kMaxArt = 160;
    if (ArtTextures.size() > kMaxArt)
    {
        std::vector<std::pair<uint64_t, std::string>> old;
        for (const auto& [key, texture] : ArtTextures)
        {
            if (!texture.Queued && texture.LastUsed + 180 < FrameNumber)
                old.emplace_back(texture.LastUsed, key);
        }
        std::sort(old.begin(), old.end());
        for (size_t i = 0; i < old.size() && ArtTextures.size() > kMaxArt; i++)
        {
            auto it = ArtTextures.find(old[i].second);
            if (it->second.Id)
                glDeleteTextures(1, &it->second.Id);
            ArtTextures.erase(it);
        }
    }
}

void App::StopArtWorker()
{
    {
        std::lock_guard guard(ArtLock);
        ArtStopping = true;
        ArtQueue.clear();
    }
    ArtWake.notify_all();
    if (ArtWorker.joinable())
        ArtWorker.join();
    ArtDone.clear();
}

}
