// Which GL context a start gets, and the version line of a shader without one (src/GLProfile.h)
#include <string_view>

#include "GLProfile.h"
#include "Test.h"

using namespace Frontend;

namespace Tests
{

TEST(GLProfile, SteamDesktopStartNeedsAGameIdOutsideGamescope)
{
    CHECK(IsSteamDesktopStart("1234", false));
    CHECK(!IsSteamDesktopStart("1234", true));
    CHECK(!IsSteamDesktopStart("", false));
    CHECK(!IsSteamDesktopStart(nullptr, false));
}

TEST(GLProfile, SteamGetsDesktopGLOnWindowsAndX11Only)
{
    CHECK(WantsDesktopGL(true, "windows", false));
    CHECK(WantsDesktopGL(true, "x11", false));
    CHECK(!WantsDesktopGL(true, "wayland", false));
    CHECK(!WantsDesktopGL(true, nullptr, false));
    CHECK(!WantsDesktopGL(false, "x11", false));
    CHECK(!WantsDesktopGL(false, "windows", false));
}

TEST(GLProfile, TheFlagAsksForDesktopGLAnywhere)
{
    CHECK(WantsDesktopGL(false, "x11", true));
    CHECK(WantsDesktopGL(false, "wayland", true));
    CHECK(WantsDesktopGL(false, "windows", true));
}

TEST(GLProfile, OnlyAShaderWithoutAVersionGetsOne)
{
    CHECK(std::string_view(MissingVersionLine("precision highp float;\n")) == "#version 100\n");
    CHECK(std::string_view(MissingVersionLine("#define DEBAND\nvoid main() {}\n")) == "#version 100\n");
    CHECK(std::string_view(MissingVersionLine("")) == "#version 100\n");
    CHECK(std::string_view(MissingVersionLine("#version 300 es\nvoid main() {}\n")) == "");
}

}
