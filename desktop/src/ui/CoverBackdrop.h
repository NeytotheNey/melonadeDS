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

// Loading: the last cover's backdrop can stay up meanwhile; Failed: there's none to show, also for a game without a cover.
enum class BackdropState { Loading, Ready, Failed };

// [Texture] is 0 unless it's Ready
struct Backdrop
{
    BackdropState State = BackdropState::Loading;
    unsigned int Texture = 0;
    int Width = 0, Height = 0;
};

// The blurred texture of the cover [file], for stretching to any size, made by the art worker and bounded with the art.
Backdrop BackdropTexture(App& app, const std::string& file, uint64_t stamp);

// Blurs [picture] in place; the worker calls it.
void BlurBackdrop(Frontend::ArtPixels& picture);
// About a Gaussian blur of 2.4 pixels; the edge goes on outside, and clear pixels don't darken others as long as the colors are premultiplied.
std::vector<uint8_t> BlurPixels(const std::vector<uint8_t>& pixels, int width, int height);

}
