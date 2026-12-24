// A cover as a small blurred picture that fills the ground behind the menus (the app's CoverBackdrop.kt).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "ArtImage.h"

namespace Ui
{

class App;

// with this much blur in so few pixels, no pixel grid shows once the picture fills a screen
constexpr int BACKDROP_SIZE = 64;
// the end of a backdrop's key in the art worker's queue and textures
constexpr std::string_view BACKDROP_KEY = "#backdrop";

// The blurred texture of the cover [file], for stretching to any size; as App::ArtTexture: 0 until the worker has it, bounded with the art.
unsigned int BackdropTexture(App& app, const std::string& file, uint64_t stamp, int& width, int& height);

// Blurs [picture] in place; the worker calls it.
void BlurBackdrop(Frontend::ArtPixels& picture);
// About a Gaussian blur of 2.4 pixels; the edge goes on outside, and clear pixels don't darken others as long as the colors are premultiplied.
std::vector<uint8_t> BlurPixels(const std::vector<uint8_t>& pixels, int width, int height);

}
