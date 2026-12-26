#include "FrozenFrame.h"

#include <cmath>

#include "PauseLayout.h"
#include "Terminal.h"
#include "Ui.h"

namespace Ui
{

namespace
{

// how far the second ink goes, so PAUSED stays readable over the brightest or darkest part
constexpr float INK_SHARE = 0.5f;

InkPair InksFor(const TerminalColors& c)
{
    return c.Dark ? MakeInkPair(c.Ground, Blend(c.Ground, c.Accent, INK_SHARE)) : MakeInkPair(Blend(c.Accent, c.Ink, INK_SHARE), c.Accent);
}

}

FrozenFrame::~FrozenFrame()
{
    if (Texture)
        Owner->DropTexture(Texture);
}

void FrozenFrame::Ask(App& app)
{
    Owner = &app;
    Screens = app.GetHost().IsGba && app.GetHost().IsGba() ? 1 : 2;
    Picture = std::make_shared<GamePicture>();
    if (app.GetHost().CaptureGame)
        app.GetHost().CaptureGame([into = std::weak_ptr<GamePicture>(Picture)](GamePicture picture)
        {
            if (std::shared_ptr<GamePicture> target = into.lock())
                *target = std::move(picture);
        });
}

void FrozenFrame::Upload()
{
    const GamePicture& picture = *Picture;
    glGenTextures(1, &Texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, Texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, picture.Width, picture.Height, 0, GL_RGBA, GL_UNSIGNED_BYTE, picture.Rgba.data());
    glBindTexture(GL_TEXTURE_2D, 0);
    ScreenSize = ImVec2((float)picture.Width, (float)picture.Height / Screens);
    *Picture = {};
}

void FrozenFrame::Draw(App& app, ImVec2 min, ImVec2 max, bool isStacked, float slipped)
{
    if (!Picture)
        Ask(app);
    // (a capture that failed leaves the picture empty, and the strips flat)
    if (!Texture && !Picture->Rgba.empty())
        Upload();

    const TerminalColors& c = app.Terminal();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    InkPair inks = InksFor(c);
    ImVec2 area(max.x - min.x, max.y - min.y);
    std::vector<FrameBox> boxes = Screens == 1 ? std::vector<FrameBox> {{ImVec2(0, 0), area}} : ScreenBoxes(area.x, area.y, isStacked, Snap(app, app.Px(8)));
    for (size_t screen = 0; screen < boxes.size(); screen++)
    {
        ImVec2 size(boxes[screen].Max.x - boxes[screen].Min.x, boxes[screen].Max.y - boxes[screen].Min.y);
        for (const FrameStrip& strip : FRAME_STRIP)
        {
            float left = min.x + boxes[screen].Min.x + strip.Shift * size.x * slipped, top = min.y + boxes[screen].Min.y;
            ImVec2 a = Snap(app, ImVec2(left, top + strip.Top * size.y)), b = Snap(app, ImVec2(left + size.x, top + strip.Bottom * size.y));
            if (!Texture)
            {
                FillAt(draw, a, b, c.PictureEmpty);
                continue;
            }
            FrameBox crop = CropToShape(ScreenSize, size);
            // half a texel in, so the other screen doesn't bleed in at the middle of the picture
            float edge = 0.5f / ScreenSize.y, from = std::max(crop.Min.y, edge), height = std::min(crop.Max.y, 1 - edge) - from;
            auto v = [&](float share) { return (screen + from + share * height) / Screens; };
            draw->AddImage(ImTextureRef((ImTextureID)(intptr_t)Texture), a, b, ImVec2(crop.Min.x, v(strip.Top)), ImVec2(crop.Max.x, v(strip.Bottom)),
                inks.Tint);
            FillAt(draw, a, b, inks.Wash);
        }
    }
}

}
