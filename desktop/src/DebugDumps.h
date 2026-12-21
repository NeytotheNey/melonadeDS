// The run's text and image dumps: the --frames timing summary, --depth-shot, --camera-dump, --camera-shown and --list-textures.
#pragma once

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <vector>

#include "GPU3D.h"
#include "types.h"

struct Frame;

// frame times over a stretch of frames, for the title bar and the --frames summary
struct FrameStats
{
    std::vector<double> WorkMs;
    void Add(double ms) { WorkMs.push_back(ms); }
    void Print(const char* label, double wallSeconds) const
    {
        if (WorkMs.empty())
            return;
        std::vector<double> sorted = WorkMs;
        std::sort(sorted.begin(), sorted.end());
        double sum = 0;
        for (double ms : sorted) sum += ms;
        auto pct = [&](double p) { return sorted[std::min(sorted.size() - 1, (size_t)(p * sorted.size()))]; };
        printf("%s: %zu frames in %.2f s (%.1f fps), work per frame avg %.2f ms, p50 %.2f, p99 %.2f, max %.2f\n",
            label, sorted.size(), wallSeconds, sorted.size() / wallSeconds, sum / sorted.size(), pct(0.5), pct(0.99), sorted.back());
    }
};

void PrintDepthCamera(FILE* file, bool hasDepth, bool valid, const std::array<float, 16>& proj, const std::array<float, 4>& viewport);
void DepthShot(const Frame& frame, const std::string& path, const std::string& rawPath);
void DumpCameraScene(FILE* file, melonDS::u32 frame, const melonDS::GPU3D::CameraLog& log);
void ListTextures(FILE* file, melonDS::u32 frame, const melonDS::TextureList& list);
