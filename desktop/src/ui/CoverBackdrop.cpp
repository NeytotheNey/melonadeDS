#include "CoverBackdrop.h"

#include <algorithm>
#include <cmath>

namespace Ui
{

namespace
{

constexpr int BLUR_RADIUS = 2;
constexpr int BLUR_PASSES = 3;
constexpr int CHANNELS = 4;

// Sets each value in [to] to the average of those around it in its line of [from].
void AverageLines(const std::vector<float>& from, std::vector<float>& to, int lines, int lineStep, int length, int step)
{
    for (int line = 0; line < lines; line++)
    {
        for (int channel = 0; channel < CHANNELS; channel++)
        {
            int start = line * lineStep + channel;
            for (int i = 0; i < length; i++)
            {
                float sum = 0;
                for (int source = i - BLUR_RADIUS; source <= i + BLUR_RADIUS; source++)
                    sum += from[start + std::clamp(source, 0, length - 1) * step];
                to[start + i * step] = sum / (BLUR_RADIUS * 2 + 1);
            }
        }
    }
}

}

std::vector<uint8_t> BlurPixels(const std::vector<uint8_t>& pixels, int width, int height)
{
    std::vector<float> picture(pixels.begin(), pixels.end());
    std::vector<float> across(pixels.size());
    for (int pass = 0; pass < BLUR_PASSES; pass++)
    {
        AverageLines(picture, across, height, width * CHANNELS, width, CHANNELS);
        AverageLines(across, picture, width, CHANNELS, height, width * CHANNELS);
    }
    std::vector<uint8_t> blurred(pixels.size());
    std::transform(picture.begin(), picture.end(), blurred.begin(), [](float value) { return (uint8_t)std::lround(value); });
    return blurred;
}

void BlurBackdrop(Frontend::ArtPixels& picture)
{
    std::vector<uint8_t>& rgba = picture.Rgba;
    for (size_t i = 0; i < rgba.size(); i++)
    {
        if (i % CHANNELS != 3)
            rgba[i] = (uint8_t)((rgba[i] * rgba[i | 3] + 127) / 255);
    }
    rgba = BlurPixels(rgba, picture.Width, picture.Height);
    // ImGui blends with colors that aren't premultiplied
    for (size_t i = 0; i < rgba.size(); i++)
    {
        int alpha = rgba[i | 3];
        if (i % CHANNELS != 3 && alpha > 0)
            rgba[i] = (uint8_t)std::min((rgba[i] * 255 + alpha / 2) / alpha, 255);
    }
}

}
