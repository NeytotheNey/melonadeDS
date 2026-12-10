// SVG backgrounds via nanosvg, sized as the app does; <use>, patterns and box gradients are rewritten first; no <text>.
#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "layout/LayoutModel.h"

namespace Frontend
{

// SvgRasterSize.looksLikeSvg: the start of a file has "<svg" in it
bool LooksLikeSvg(const uint8_t* data, size_t size);

// SvgRasterSize.fitInside: the largest size with [aspectRatio] (none: the whole size) that fits [maxWidth] x [maxHeight]; false if empty
bool FitInside(std::optional<float> aspectRatio, int maxWidth, int maxHeight, int& width, int& height);
// SvgRasterSize.clampToMaxSize: scaled down, keeping its ratio, until neither side is over [maxSize]
void ClampToMaxSize(int& width, int& height, int maxSize);

// Rasterizes [svg] to premultiplied top-first RGBA; false with [error] if unreadable, over budget or cancelled.
bool RasterizeSvg(const std::string& svg, int surfaceWidth, int surfaceHeight, BackgroundMode mode, int maxSize, std::vector<uint8_t>& rgba,
    int& width, int& height, std::string& error, const std::atomic<bool>* cancel = nullptr);

}
