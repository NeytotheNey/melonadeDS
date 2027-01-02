#include "CommandLine.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "GPU3D.h"

#include "Frontend.h"
#include "Library.h"
#include "RomConfig.h"
#include "Settings.h"
#include "camera/WidescreenLaunch.h"
#include "render/ShaderLibrary.h"
#include "version.h"

using namespace melonDS;

void Usage()
{
    printf(
        "melonadeDS for PC " MELONADE_VERSION_NAME "\n"
        "usage: melonade-desktop [options] [game.nds|.dsi|.gba|.zip|.7z]\n"
        "\n"
        "  Without a ROM the game library opens. With one the game boots (a zip or 7z unpacked first), and Esc or\n"
        "  a controller's Start or Guide opens the pause menu. The options below are for testing and scripted runs.\n"
        "\n"
        "  --renderer soft|gl|compute|vulkan\n"
        "                              3D renderer (default compute); vulkan is experimental and goes on\n"
        "                              with gl when it fails\n"
        "  --scale N                   internal resolution, not for soft, 1-16 (default 4)\n"
        "  --wide W                    WideMelon top screen width, even, 256-768 (256: off), over the game's own\n"
        "                              widescreen setting for the run; for a GBA game EXPAND knows, 256 is off and\n"
        "                              any other width on, as the window's shape gives the view\n"
        "  --wide-margin M             with --wide and no camera, M more 3D rows above and below the top screen (0-128)\n"
        "  --wide-camera on|off        the WideMelon camera for the run, over the game's setting (needs --wide or the\n"
        "                              game's widescreen or EXPAND)\n"
        "  --wide-camera-max W|max     the camera's widest view for the run (even, 256-768; max is 768)\n"
        "  --wide-camera-zoom Z        the zoom the camera starts at for the run (1 = native), not stored\n"
        "  --wide-look L,R,T,B         not software: a view with L, R, T and B more columns and rows at the left, right, top\n"
        "                              and bottom than --wide's, as for a camera that looks around (-256 to 256)\n"
        "  --wide-shift X,Y            debug, not software: shift the native 256x192 X columns right and Y rows down in the\n"
        "                              rendered view (within --wide and --wide-margin); the frame isn't cropped for it\n"
        "  --better-polygons           OpenGL: better polygon splitting\n"
        "  --precise-depth             3D depth at full precision, not the DS's 0x200 steps (GPU::PreciseDepth)\n"
        "  --no-high-res-coords        Compute: native-resolution vertex coordinates\n"
        "  --dither                    Compute: smooth gradients (color dithering)\n"
        "  --hires-capture             upscaled display capture (gl/compute)\n"
        "  --filter2d                  MMPX-filtered 2D (gl/compute, scale 2+)\n"
        "  --filter2d-mode N           filtered 2D as debug.melonade.filter2d: 2 the 2x map only, 3 identity\n"
        "  --gpu2d N                   GPU 2D shadow renderer: 0 off, 1 lines that gain, 2 all, 3 all with the\n"
        "                              GPU2D log line, 4 check (gl/compute)\n"
        "  --gpu2d-wide                with --gpu2d, every 2D layer draws past the edge (debug.melonade.gpu2dwide 1)\n"
        "  --gpu2d-affine N            with --gpu2d, rotated BGs drawn with the plain composite: 1 with the affine\n"
        "                              stack still written, 2 without it, -1 lifts the 6x cap on sharp rotated\n"
        "                              BGs (debug.melonade.gpu2daffine)\n"
        "  --smooth30                  gl/compute/vulkan: in-between frames for 30 fps games (half camera), the app's Frame\n"
        "                              interpolation (frame_pacing_smooth_30fps) for the run\n"
        "  --halfcam N                 debug.melonade.halfcam N, 1-5 (3 and up log HALFCAM lines), replaces --smooth30\n"
        "  --no-threaded2d             2D on the emulator thread\n"
        "  --no-threaded-soft          software 3D on the emulator thread\n"
        "  --jit, --no-jit             x86-64 JIT on or off (on by default)\n"
        "  --fastmem                   JIT with fast memory, as the app runs it\n"
        "  --ldmdirect 0|1             JIT: slow block transfers in one plain region straight in host memory (default 1)\n"
        "  --bios DIR                  official bios9.bin, bios7.bin (and firmware.bin) in DIR\n"
        "  --gba ROM                   GBA ROM for slot 2\n"
        "  --sav FILE                  the command line's game's save file (default: the ROM's path with .sav, or\n"
        "                              in a test run a copy of it in the profile); games opened from the menus\n"
        "                              use their own the same way\n"
        "  --state FILE                load a savestate after the reset; it replaces the save in\n"
        "                              memory, which gets flushed to --sav, so point that at a copy\n"
        "  --press F[-L]:KEYS          hold keys (a b x y l r start select up down left right, joined\n"
        "                              by +) over frames F..L (6 frames without L), for scripted runs\n"
        "  --boot-screen               boot through the firmware instead of directly\n"
        "  --fixed-time [DATE]         the RTC starts at DATE, YYYY-MM-DD[THH:MM[:SS]] (2000-2099; without it\n"
        "                              2026-01-01T12:00), for runs to compare\n"
        "  --set NAME=VALUE            a core debug switch, e.g. --set LateBlit=0 (see --list-sets)\n"
        "  --at F:reset|state|save=FILE|scale=N|renderer=R|shot=FILE|key=KEY|NAME=VALUE\n"
        "                              before frame F: a reset, the --state loaded again, a savestate\n"
        "                              written to FILE, the scale or renderer (as --renderer) changed, the last\n"
        "                              frame saved as FILE.bmp (as --screenshot), a hotkey pressed (key=F9,\n"
        "                              key=ctrl+r: what it changes is saved as when typed), or a --set\n"
        "  --touch F[-L]:X,Y           touch at X,Y in the drawable pixels of the window that shows the bottom\n"
        "                              screen over frames F..L (6 frames without L); off the screen does nothing\n"
        "  --state-dir DIR             the command line's game's savestate slots (.ml0-.ml8, or .gba.ml0-.gba.ml8)\n"
        "                              in DIR instead of next to the ROM (without it, a test run keeps them in its profile)\n"
        "  --list-sets                 list the switches --set knows\n"
        "  --widedrops                 log a WIDEDROPS line once a second (WideMelon's dropped polygons)\n"
        "\n"
        "  --profile DIR               settings.json in DIR instead of %%APPDATA%%\\melonadeDS (or the exe's folder with a\n"
        "                              portable.txt there); a scripted run (--hidden or --frames) without it\n"
        "                              gets a fresh temporary one, so it never reads or writes your settings\n"
        "  --setting KEY=VALUE         a setting for this run only, e.g. desktop_fit_bottom=integer (README lists them)\n"
        "  (the options that change a setting, --renderer, --scale, --filter, --linear, --deband, --ds-colors,\n"
        "  --screen-shadow, --vsync, --frame-buffer, --smooth30, --no-audio, --layout, --background, --detach and --rom-folder,\n"
        "  are for the run only too: none of them is written to settings.json)\n"
        "\n"
        "  --layout NAME|ID            the layout for this run, over the game's and the settings': a layout's name (any\n"
        "                              case) or id from layouts.json, default (the app's Default), or the desktop's\n"
        "                              vertical, horizontal, top, bottom; the screens together in one window (with\n"
        "                              --detach: the layout for when they're together again, and its detached ones)\n"
        "  --background FILE|NAME      the background for this run, over the layout's: an image or SVG file, a\n"
        "                              background's name (crimson, pearl-tech, ...) or id, or none\n"
        "  --background-mode MODE      how it's placed: stretch, fit-center, fit-top, fit-left, fit-bottom, fit-right\n"
        "  --export-layouts FILE       write the profile's layouts.json again to FILE (the app's format) and quit\n"
        "  --detach                    the screens detached: the top and bottom screens in two windows\n"
        "  --window W,H[,X,Y]          the main window's size in pixels (and desktop position) for this run\n"
        "  --window2 W,H[,X,Y]         the same for the second window when detached\n"
        "  --window-scale N            default window size in DS screens (default 2), times the monitor's\n"
        "                              scale (150%%: 3 screens) unless --hidden\n"
        "  --filter NAME               the screen filter for this run, the app's video_filtering: none, linear, xbr2,\n"
        "                              hq2x, hq4x, quilez, lcd, scanlines, scale2x, fxaa, sharp, mmpx (any case)\n"
        "  --linear                    the same as --filter linear\n"
        "  --deband on|off             smooth gradients (video_deband; also Compute's color dithering, as in the app)\n"
        "  --ds-colors on|off          the DS screen's colors (video_ds_screen_colors)\n"
        "  --screen-shadow on|off      a soft shadow around the screens (video_screen_shadow)\n"
        "  --tilt-shift TOP,BOTTOM,CENTER,WIDTH,RADIUS[,SATURATION,CONTRAST[,COLOR]]\n"
        "                              the Lua tilt-shift's passes over the top screen, for tests: the blur's strength\n"
        "                              above and below (0-1), the sharp band's center and width (0-1 of the screen), the\n"
        "                              radius in DS pixels, the color boost and what it follows (0-1)\n"
        "  --bloom STRENGTH[,THRESHOLD,RADIUS[,VIGNETTE,SIZE]]\n"
        "                              the Lua bloom's and vignette's passes over the top screen, for tests: the glow's\n"
        "                              strength (0-2), the luma it starts at (0-1, 0.7) and its radius in DS pixels (0-8,\n"
        "                              3), the vignette's strength (0-1) and where it starts (0-1 of the half-diagonal, 0.6);\n"
        "                              only the 3D glows when the frame has its depth (OpenGL and Vulkan), as Lua's only_3d\n"
        "  --bloom-all                 with --bloom, every bright pixel glows, 2D such as text boxes too (only_3d off)\n"
        "  --bloom-lights [THRESHOLD[,STRENGTH]]\n"
        "                              with --bloom, the light textures (--light-textures) glow by their brightest channel\n"
        "                              from THRESHOLD (0-1, 0.65) at STRENGTH times the rest (0-4, 1), and those that\n"
        "                              bright stay lit under --shade and --sun, as Lua's lights (OpenGL and Vulkan)\n"
        "  --haze STRENGTH[,START,FALLOFF[,RRGGBB]]\n"
        "                              the Lua haze over the top screen's 3D, for tests (OpenGL and Vulkan): how far the far 3D\n"
        "                              goes towards the color (0-1), the depth it starts at and how far past that it's full\n"
        "                              (0-1, 0.9968 and 0.0008), and the color in hex (DCE6F0)\n"
        "  --dof STRENGTH,RADIUS[,RANGE,FALLOFF[,FOCUS_X,FOCUS_Y[,FOCUS_DEPTH]]]\n"
        "                              the Lua depth of field's passes over the top screen, for tests (OpenGL and Vulkan): its\n"
        "                              strength (0-1) and radius in DS pixels (0-12), the sharp range around the focus and\n"
        "                              the falloff past it relative to the focus's distance (0-1, 0.045 and 0.33), the\n"
        "                              focus point in DS pixels (128,96) or a focus depth (0-1); with --focus-textures and\n"
        "                              no focus depth, the biggest polygon of those textures\n"
        "  --shade STRENGTH[,RADIUS,RANGE[,RRGGBB]]\n"
        "                              the Lua shading over the top screen's 3D, for tests (OpenGL and Vulkan): how far the most\n"
        "                              shaded pixels go towards the tint (0-1), the depth blur's radius in DS pixels (1-16,\n"
        "                              8), how much farther than the blurred depth a pixel is when fully shaded (0-1,\n"
        "                              0.0008), and the tint in hex (33384F)\n"
        "  --sun STRENGTH[,LENGTH,STEPS,BIAS[,SOFTNESS[,RRGGBB[,DX,DY,DZ[,UX,UY,UZ[,NEAR]]]]]]\n"
        "                              the Lua sun shadows over the top screen's 3D, for tests (OpenGL and Vulkan): how far the\n"
        "                              shadows go towards the tint (0-1), how far the march reaches in view-space units\n"
        "                              (1-1024, 96) in how many steps (1-128, 64), the bias in units (0-64, 1), the softness\n"
        "                              in DS pixels (0-8, 1.5), the tint in hex (33384F), the direction towards the sun\n"
        "                              (0.50,0.83,0.26) and up (0.0006,0.607,0.794) in view space, and how near the camera\n"
        "                              3D can be and still cast, in units (0-1024, 0: all of it)\n"
        "  --sun-guard G               --sun's guard band, as melon.screen.sun's guard: while the sun is on, OpenGL and Vulkan render\n"
        "                              G more DS pixels past the sides of the top screen its march can leave through\n"
        "                              (0-128, kept within WideMelon's 768 and 128), which the filters and the sun's march\n"
        "                              take in but the window doesn't show, so casters just off screen still cast\n"
        "  --sun-guard-sides auto|all  which sides any sun's guard band goes on: the ones its march can leave the screen\n"
        "                              through, by the last scene's camera (auto, the default), or all four (all)\n"
        "  --lua-script FILE.lua       run this Lua script with the command line's game instead of its own scripts, for\n"
        "                              the run (repeatable; the first one's folder gives require() and melon.image.load)\n"
        "  --lua-option KEY=VALUE      melon.options' KEY for every --lua-script whose header declares it, checked as a\n"
        "                              stored value is (one that doesn't fit gets the default; repeatable)\n"
        "  --output-cap                send the windows' screen size to the core (GPU::OutputCap), as the app does: the\n"
        "                              frame is drawn no bigger than the screens are shown\n"
        "  --vsync on|off              frame pacing (frame_pacing_vsync): the main window waits for vsync and the game's\n"
        "                              frames are paced to its monitor's refresh when it's near a multiple of 60 Hz;\n"
        "                              off, the timer runs them at 60 fps. Never in --hidden or --unthrottled runs\n"
        "  --frame-buffer on|off       with --vsync, frames are due a refresh later (frame_pacing_buffer, Triple buffering)\n"
        "  --unthrottled               run as fast as possible (benchmarks)\n"
        "  --no-audio\n"
        "  --frames N                  quit after N frames (prints timing stats): the game's frames, plus the UI's\n"
        "                              while no game frame runs (the start screen, a menu over the paused game)\n"
        "  --game-state                print the app's Pokemon game state scene whenever it changes, and the\n"
        "                              GPU 2D shadow's mode, which a Gen 4 game's battles turn on and off, and\n"
        "                              the field edge carry, which the overworld turns on and off\n"
        "  --no-wide-battles           with --wide, Gen 4 Pokemon battles stop at the edge as in other games\n"
        "  --no-wide-field             with --wide, the Pokemon field's wings don't carry its edge, as in other games\n"
        "  --screenshot FILE.bmp       save the last frame at the internal resolution when quitting\n"
        "  --window-shot FILE.bmp      save the window as drawn, menus included, when --frames or --ui-script ends\n"
        "                              the run; detached: the windows as FILE_top.bmp and FILE_bottom.bmp\n"
        "  --window-shot-linear        draw the window shot with the linear filter (the run keeps its own)\n"
        "  --depth-shot FILE.png       save the last frame's top screen depth (OpenGL and Vulkan) when --frames or --ui-script\n"
        "                              ends the run, near dark to far light, and print how many depth values it has\n"
        "  --depth-raw FILE.png        the same frame's depth texture as it is (RGB the 24-bit depth, A the flags)\n"
        "  --camera-dump FILE          debug: a JSON line per 3D scene with the projection matrices (20.12) and\n"
        "                              viewports its polygons were built under, how many polygons each, and the pick\n"
        "  --camera-shown FILE         debug: a JSON line per presented frame with the depth camera it came with,\n"
        "                              and the WideMelon camera's window while the camera is on\n"
        "  --list-textures FILE        debug: a line per texture of each frame OpenGL or Vulkan draws, with its content hash\n"
        "  --hide-textures HASH,...    OpenGL and Vulkan leave out the polygons of these textures (hex content hashes)\n"
        "  --light-textures HASH,...   OpenGL and Vulkan flag these textures' pixels as lights in the depth (flag 32)\n"
        "  --ui-textures HASH,...      the depth hands these textures' pixels over as 2D on top (flags 1 and 64)\n"
        "  --focus-textures HASH,...   --dof focuses on the biggest polygon of these textures (hex content hashes)\n"
        "  --hidden                   no visible window (with --frames); never fullscreen, saves no window places\n"
        "  --desktop-gl                desktop OpenGL instead of ES, as when Steam starts the app in a desktop session\n"
        "  --save-window-places        save the window places with --hidden too (tests)\n"
        "  --log FILE                  core log file (default melonade.log next to the exe; an installed Linux build's\n"
        "                              is in the profile folder)\n"
        "  --cache-dir DIR             Compute program cache directory\n"
        "  --verbose                   debug log lines on the console too\n"
        "\n"
        "  --open SCREEN               open a menu screen at the start: library (or start), library/details or\n"
        "                              library/settings (the first game's details or game settings, once the scan\n"
        "                              is done), library/settings/mods (its Mods tab), pause, pause/save,\n"
        "                              pause/load, pause/layout, pause/mods, pause/mods/options/ID (a script's\n"
        "                              options by its id, from 0), pause/achievements, layouts,\n"
        "                              layout-editor (the layout in use), layout-editor/new, layout-editor/ID,\n"
        "                              settings, settings/video (display, controls, audio, performance, library,\n"
        "                              achievements, emulation, appearance), settings/achievements/login,\n"
        "                              input, keyboard (a text field and the on-screen keyboard); with a\n"
        "                              game, once its first frame is shown\n"
        "  --rom-folder DIR            a folder for the game library (repeat it for more), for this run only:\n"
        "                              in place of the saved ones (rom_search_dirs), never written\n"
        "  --rom-config KEY=VALUE      over the game's own settings (library.db's rom_config) for this run, for\n"
        "                              whichever game boots (repeat it for more): console=default|ds|dsi,\n"
        "                              gba-slot=none|gba-rom|rumble-pak|memory-expansion|motion-pak-homebrew|\n"
        "                              motion-pak-retail, gba-rom=FILE.gba, mic=default|none|blow|device,\n"
        "                              name=TEXT, layout=ID|global, key-mapping=ID|default (a profile's id in\n"
        "                              input_profiles.json), and the app's widescreen fields:\n"
        "                              wideViewWidth=W|off|default, wideCamera=on|off, wideCameraMaxWidth=W|default,\n"
        "                              wideCameraReturnToCenter=on|off, wideCameraZoom=Z|default,\n"
        "                              wideCameraZoomOnText=on|off, and gbaExpand=on|off; never stored. --console,\n"
        "                              --gba and the --wide flags beat the stored ones too\n"
        "  --no-sync                   no network at all for this run: the metadata and art sync makes no requests\n"
        "                              (the art already downloaded still shows, and ROM hashes are still computed)\n"
        "  --sync-now                  scan the library and sync its metadata at the start, without opening the\n"
        "                              library, with RetroAchievements' hash library fetched whatever its age\n"
        "                              (it asks for nothing unless Download game covers is on:\n"
        "                              --setting download_covers=true)\n"
        "  --ra-web-api-key KEY        a RetroAchievements Web API key for this run only, never stored\n"
        "  --no-ra                     no RetroAchievements this run: no login, no requests, no achievements\n"
        "  --ra-hardcore on|off        RetroAchievements hardcore for this run's games, over ra_hardcore_enabled\n"
        "                              (a game is hardcore only when its session starts logged in)\n"
        "  --ra-host URL               RetroAchievements' server for this run (a test server,\n"
        "                              tools/fake-ra-server.py): URL/dorequest.php in place of retroachievements.org\n"
        "  --ra-user NAME --ra-token TOKEN\n"
        "                              log in to RetroAchievements as NAME with TOKEN for this run, over the saved\n"
        "                              login; never saved\n"
        "  --metadata-base-url URL     RetroAchievements' hosts for this run (a test server): URL/dorequest.php,\n"
        "                              URL/API/API_GetGame.php and URL/Images/... in place of retroachievements.org\n"
        "                              and media.retroachievements.org\n"
        "  --thumbnails-base-url URL   the DS games' libretro thumbnails' host for this run: URL/Named_Boxarts/<name>.png and\n"
        "                              URL/Named_Titles/<name>.png\n"
        "  --dat-url URL               the No-Intro DS DAT's address for this run (default: libretro-database's)\n"
        "  --gba-thumbnails-base-url URL, --gba-dat-url URL\n"
        "                              the same two for GBA games\n"
        "  --sync-backoff S            a sync that stopped early tries again after S seconds, then twice that, ...\n"
        "                              (default 60), for tests\n"
        "  --ui-script FILE            drive the menus from FILE, one step a line: up, down, left, right, confirm,\n"
        "                              back, tab-next, tab-prev, menu, text STRING, key NAME, pad NAME, wait N,\n"
        "                              wait-scan (until the library's scan is done), wait-sync (until the metadata\n"
        "                              sync is idle and its art drawn), frame N (the game held at its\n"
        "                              frame N), shot FILE.bmp, screenshot FILE.bmp, quit. It starts on the library\n"
        "                              or once the game's first frame is shown, and the run ends after its last line\n"
        "                              (README: UI scripts)\n"
        "\n"
        "  --virtual-pad xbox|switch|ps|generic  an SDL virtual controller (generic: one with no mapping), for --ui-script's\n"
        "                              pad and axis steps\n"
        "  --lan-host PLAYERS          host a local multiplayer session as the game starts, for tests, and log its numbers\n"
        "  --lan-join ADDRESS          join the session at that address the same way\n"
        "  --audio-log                 the sound's buffer fill and ratio once a second\n"
        "  --audio-wav FILE.wav        what the audio callback plays, before the volume\n"
        "  --mic-wav FILE.wav          the device microphone's sound, over and over, in place of the real device\n"
        "  --audio-trace FILE.csv      every callback's and frame's buffer fill, with the times\n"
        "  --console ds|dsi            the console (DSi needs --bios and --dsi-bios: bios9/7, firmware, nand.bin)\n"
        "  --dsi-bios DIR              the DSi BIOS folder\n"
        "  --arm9-double               the emulated ARM9 at twice its clock (DS mode only)\n"
        "  --sharper-rotated-2d, --gl-seams, --no-edge-marking   the app's renderer settings\n"
        "  --gba rumble                the Rumble Pak in the GBA slot\n"
        "\n"
        "keys (the input mapping's defaults; Settings > Controls changes them, input.json keeps them,\n"
        "and input_profiles.json the profiles for single games):\n"
        "      arrows = D-pad, X = A, Z = B, S = X, A = Y, Q = L, W = R, Enter = Start, Right Shift = Select,\n"
        "      Esc = pause menu, Tab (hold) or ` = fast forward, Ctrl+S / Ctrl+L = quick save / load,\n"
        "      F1 = swap screens, F9 = screens together/detached, F11 = fullscreen of the focused window,\n"
        "      F12 = screenshot, mouse on the bottom screen = touch\n"
        "      fixed: P = pause, Ctrl+R = reset, F5/F6/F7 = software/OpenGL/Compute, F3/F4 = scale down/up,\n"
        "      F2 = next layout, F8 = linear filter on/off, F10 = fit of the focused detached window\n"
        "      menus: arrows move, Enter chooses, Esc or Backspace goes back, Delete clears, Q/W switch tabs\n"
        "      controllers: Guide or Select+Start held = pause menu, the right stick moves a touch cursor and the\n"
        "      right trigger taps; face buttons by the pad's layout (Nintendo: east = A, others: south = A)\n"
        "      the wide camera (on): the right stick pans it and its click (R3) switches it to the touch cursor and\n"
        "      back; the mouse drags it and the wheel zooms on the top screen; Wide camera zoom (unbound) steps\n");
}

namespace
{

// [vector] normalized, false if it's too short to have a direction
bool NormalizeDirection(std::array<float, 3>& vector)
{
    float length = std::sqrt(vector[0] * vector[0] + vector[1] * vector[1] + vector[2] * vector[2]);
    if (!(length > 1e-6f) || !std::isfinite(length))
        return false;
    for (float& v : vector)
        v /= length;
    return true;
}

// Reads the comma-separated hex hashes of the --*-textures options, at most [maxHashes].
bool ParseTextureHashes(const std::string& spec, u32 maxHashes, std::vector<u32>& hashes)
{
    hashes.clear();
    size_t start = 0;
    while (start <= spec.size())
    {
        size_t end = std::min(spec.find(',', start), spec.size());
        std::string part = spec.substr(start, end - start);
        char* rest = nullptr;
        unsigned long long hash = strtoull(part.c_str(), &rest, 16);
        if (part.empty() || *rest != 0 || hash == 0 || hash > 0xFFFFFFFFull || hashes.size() == maxHashes)
            return false;
        hashes.push_back((u32) hash);
        start = end + 1;
    }
    return true;
}

// --fixed-time's YYYY-MM-DD[THH:MM[:SS]], with the DS RTC's year range (2000-2099) and the month's own days
bool ParseDateTime(const char* spec, std::array<int, 6>& out)
{
    std::array<int, 6> t = {0, 0, 0, 0, 0, 0};
    int length = 0;
    int count = sscanf(spec, "%4d-%2d-%2d%n", &t[0], &t[1], &t[2], &length);
    if (count != 3)
        return false;
    if (spec[length] != 0)
    {
        int timeLength = 0;
        count = sscanf(spec + length, "T%2d:%2d%n", &t[3], &t[4], &timeLength);
        if (count != 2)
            return false;
        length += timeLength;
        if (spec[length] != 0)
        {
            timeLength = 0;
            if (sscanf(spec + length, ":%2d%n", &t[5], &timeLength) != 1)
                return false;
            length += timeLength;
        }
        if (spec[length] != 0)
            return false;
    }
    static constexpr int MONTH_DAYS[12] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (t[0] < 2000 || t[0] > 2099 || t[1] < 1 || t[1] > 12 || t[2] < 1 || t[2] > MONTH_DAYS[t[1] - 1]
        || (t[1] == 2 && t[2] == 29 && (t[0] & 3)) || t[3] > 23 || t[4] > 59 || t[5] > 59 || t[3] < 0 || t[4] < 0 || t[5] < 0)
        return false;
    out = t;
    return true;
}

// Reads a --sun group of [count] fields into [sun] and [color]; false if the group is malformed.
bool ParseSun(int count, unsigned int color, Frontend::Sun& sun)
{
    if (count != 1 && count != 4 && count != 5 && count != 6 && count != 9 && count != 12 && count != 13)
        return false;
    if (!NormalizeDirection(sun.Direction) || !NormalizeDirection(sun.Up))
        return false;
    sun.Strength = std::clamp(sun.Strength, 0.f, 1.f);
    sun.Length = std::clamp(sun.Length, 1.f, 1024.f);
    sun.Steps = std::clamp(sun.Steps, 1, 128);
    sun.Bias = std::clamp(sun.Bias, 0.f, 64.f);
    sun.Softness = std::clamp(sun.Softness, 0.f, 8.f);
    sun.Near = std::clamp(sun.Near, 0.f, 1024.f);
    sun.Color = color & 0xFFFFFF;
    return true;
}

}

bool ParseArgs(int argc, char** argv, Options& opts)
{
    bool layoutGiven = false, detachGiven = false;
    // --bloom's glow and vignette, --bloom-all and --haze each set their part, in any order
    Frontend::Bloom bloom;
    for (int i = 1; i < argc; i++)
    {
        std::string arg = argv[i];
        auto next = [&]() -> std::string
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "%s needs a value\n", arg.c_str());
                exit(1);
            }
            return argv[++i];
        };

        // a setting for this run (see Options::SettingOverrides)
        auto setting = [&](const char* key, const picojson::value& value) { opts.SettingOverrides.emplace_back(key, value); };
        auto text = [](const char* value) { return picojson::value(std::string(value)); };

        if (arg == "--renderer")
        {
            std::string r = next();
            if (r == "soft" || r == "software") setting("video_renderer", text("software"));
            else if (r == "gl" || r == "opengl") setting("video_renderer", text("opengl"));
            else if (r == "compute") setting("video_renderer", text("compute"));
            else if (r == "vulkan") setting("video_renderer", text("vulkan"));
            else { fprintf(stderr, "unknown renderer %s\n", r.c_str()); return false; }
        }
        else if (arg == "--scale") setting("video_internal_resolution", text(std::to_string(std::clamp(atoi(next().c_str()), 1, 16)).c_str()));
        else if (arg == "--setting")
        {
            std::string spec = next();
            size_t eq = spec.find('=');
            if (eq == std::string::npos || eq == 0) { fprintf(stderr, "bad --setting %s (KEY=VALUE)\n", spec.c_str()); return false; }
            opts.SettingOverrides.emplace_back(spec.substr(0, eq), Frontend::Settings::ParseValue(spec.substr(eq + 1)));
        }
        else if (arg == "--profile") opts.ProfileDir = next();
        else if (arg == "--detach") { setting("desktop_screens", text("detached")); detachGiven = true; }
        else if (arg == "--window" || arg == "--window2")
        {
            std::string spec = next();
            Frontend::WindowPlace place;
            if (!Frontend::ParseWindowSpec(spec, place)) { fprintf(stderr, "bad %s %s (W,H or W,H,X,Y)\n", arg.c_str(), spec.c_str()); return false; }
            (arg == "--window" ? opts.Window : opts.Window2) = place;
        }
        else if (arg == "--save-window-places") opts.SaveHiddenPlaces = true;
        else if (arg == "--touch")
        {
            std::string spec = next();
            Options::Touch touch {};
            unsigned from = 0, to = 0;
            float x = 0, y = 0;
            if (sscanf(spec.c_str(), "%u-%u:%f,%f", &from, &to, &x, &y) == 4) {}
            else if (sscanf(spec.c_str(), "%u:%f,%f", &from, &x, &y) == 3) to = from + 5;
            else { fprintf(stderr, "bad --touch %s (F[-L]:X,Y)\n", spec.c_str()); return false; }
            touch = {from, to, x, y};
            if (to < from) { fprintf(stderr, "bad --touch %s\n", spec.c_str()); return false; }
            opts.Touches.push_back(touch);
        }
        else if (arg == "--wide")
        {
            int width = atoi(next().c_str());
            if (width < 256 || width > 768 || (width & 1))
            {
                fprintf(stderr, "--wide needs an even width 256-768\n");
                return false;
            }
            opts.WideWidthArg = width;
        }
        else if (arg == "--wide-margin") opts.WideMarginArg = std::clamp(atoi(next().c_str()), 0, 128);
        else if (arg == "--wide-camera")
        {
            std::string value = next();
            if (value != "on" && value != "off")
            {
                fprintf(stderr, "--wide-camera is on or off\n");
                return false;
            }
            opts.WideCameraArg = value == "on";
        }
        else if (arg == "--wide-camera-max")
        {
            std::string value = next();
            int width = value == "max" ? Frontend::MAX_WIDE_VIEW_WIDTH : atoi(value.c_str());
            if (!Frontend::ValidWideViewWidth(width))
            {
                fprintf(stderr, "--wide-camera-max needs an even width 256-768, or max\n");
                return false;
            }
            opts.WideCameraMaxArg = width;
        }
        else if (arg == "--wide-camera-zoom")
        {
            float zoom = (float)atof(next().c_str());
            if (!std::isfinite(zoom) || zoom < 1.f || zoom > 3.f)
            {
                fprintf(stderr, "--wide-camera-zoom needs a zoom from 1 (native) to 3\n");
                return false;
            }
            opts.WideCameraZoomArg = zoom;
        }
        else if (arg == "--wide-look")
        {
            std::string spec = next();
            MelonDSAndroid::LookBand band;
            if (sscanf(spec.c_str(), "%d,%d,%d,%d", &band.left, &band.right, &band.top, &band.bottom) != 4)
            {
                fprintf(stderr, "--wide-look needs L,R,T,B\n");
                return false;
            }
            for (int* side : {&band.left, &band.right, &band.top, &band.bottom})
                *side = std::clamp(*side, -256, 256);
            opts.WideLook = band;
        }
        else if (arg == "--wide-shift")
        {
            std::string spec = next();
            if (sscanf(spec.c_str(), "%d,%d", &opts.WideShiftX, &opts.WideShiftY) != 2)
            {
                fprintf(stderr, "--wide-shift needs X,Y\n");
                return false;
            }
            opts.WideShiftX = std::clamp(opts.WideShiftX, -256, 256);
            opts.WideShiftY = std::clamp(opts.WideShiftY, -128, 128);
        }
        else if (arg == "--better-polygons") opts.BetterPolygons = true;
        else if (arg == "--precise-depth") setting("video_precise_depth", picojson::value(true));
        else if (arg == "--no-high-res-coords") opts.HighResCoordinates = false;
        else if (arg == "--dither") opts.ColorDither = true;
        else if (arg == "--hires-capture") setting("video_hires_capture", picojson::value(true));
        else if (arg == "--filter2d") setting("video_filter_2d", picojson::value(true));
        else if (arg == "--filter2d-mode")
        {
            int mode = std::clamp(atoi(next().c_str()), 0, 3);
            setting("video_filter_2d", picojson::value(mode != 0));
            opts.Filter2DMode = mode >= 2 ? mode : -1;
        }
        else if (arg == "--sharper-rotated-2d") setting("video_sharper_rotated_2d", picojson::value(true));
        else if (arg == "--gl-seams") setting("video_gl_seams", picojson::value(true));
        else if (arg == "--no-edge-marking") setting("video_edge_marking", picojson::value(false));
        else if (arg == "--gpu2d") opts.Gpu2D = std::clamp(atoi(next().c_str()), 0, 4);
        else if (arg == "--gpu2d-wide") opts.Gpu2DWide = 1;
        else if (arg == "--gpu2d-affine") opts.Gpu2DAffine = std::clamp(atoi(next().c_str()), -1, 2);
        else if (arg == "--smooth30") setting("frame_pacing_smooth_30fps", picojson::value(true));
        else if (arg == "--halfcam") opts.HalfCameraMode = std::clamp(atoi(next().c_str()), 0, 5);
        else if (arg == "--no-threaded2d") opts.Threaded2D = false;
        else if (arg == "--no-threaded-soft") opts.ThreadedSoft3D = false;
        else if (arg == "--jit") setting("enable_jit", picojson::value(true));
        else if (arg == "--no-jit") setting("enable_jit", picojson::value(false));
        else if (arg == "--fastmem") { setting("enable_jit", picojson::value(true)); opts.FastMem = true; }
        else if (arg == "--ldmdirect") opts.LdmDirect = atoi(next().c_str()) ? 1 : 0;
        else if (arg == "--bios") { setting("bios_dir", text(next().c_str())); setting("use_custom_bios", picojson::value(true)); }
        else if (arg == "--console") setting("console_type", text(next().c_str()));
        else if (arg == "--arm9-double") opts.DoubleArm9Arg = true;
        else if (arg == "--dsi-bios") setting("dsi_bios_dir", text(next().c_str()));
        else if (arg == "--gba") opts.GbaRomPath = next();
        else if (arg == "--sav") opts.SavePath = next();
        else if (arg == "--state") opts.StatePath = next();
        else if (arg == "--press")
        {
            Options::Press press;
            std::string spec = next();
            if (!Frontend::ParsePress(spec, press)) { fprintf(stderr, "bad --press %s\n", spec.c_str()); return false; }
            opts.Presses.push_back(press);
        }
        else if (arg == "--boot-screen") setting("show_bios", picojson::value(true));
        else if (arg == "--fixed-time")
        {
            opts.FixedTime = true;
            // The date is optional; leave the next argument if it does not start like YYYY-.
            const char* date = i + 1 < argc ? argv[i + 1] : "";
            bool looksLikeDate = strlen(date) > 4 && date[4] == '-'
                && std::all_of(date, date + 4, [](char c) { return isdigit((unsigned char) c) != 0; });
            if (looksLikeDate)
            {
                if (!ParseDateTime(argv[i + 1], opts.FixedDateTime))
                {
                    fprintf(stderr, "bad --fixed-time %s (YYYY-MM-DD[THH:MM[:SS]], 2000-2099)\n", argv[i + 1]);
                    return false;
                }
                i++;
            }
        }
        else if (arg == "--set") opts.Sets.push_back(next());
        else if (arg == "--widedrops") opts.WideDrops = true;
        else if (arg == "--at")
        {
            std::string spec = next();
            size_t colon = spec.find(':');
            if (colon == std::string::npos || colon == 0) { fprintf(stderr, "bad --at %s\n", spec.c_str()); return false; }
            opts.Ats.push_back({(u32)strtoul(spec.c_str(), nullptr, 10), spec.substr(colon + 1)});
        }
        else if (arg == "--list-sets")
        {
            Frontend::ListSets();
            exit(0);
        }
        else if (arg == "--layout")
        {
            // checked against the layouts once the profile is read
            opts.LayoutArg = next();
            layoutGiven = true;
        }
        else if (arg == "--background") opts.BackgroundArg = next();
        else if (arg == "--background-mode")
        {
            std::string mode = next();
            opts.BackgroundMode = Frontend::ParseBackgroundMode(mode);
            if (!opts.BackgroundMode)
            {
                fprintf(stderr, "unknown background mode %s (stretch, fit-center, fit-top, fit-left, fit-bottom, fit-right)\n", mode.c_str());
                return false;
            }
        }
        else if (arg == "--export-layouts") opts.ExportLayouts = next();
        else if (arg == "--window-scale") opts.WindowScale = std::clamp(atoi(next().c_str()), 1, 8);
        else if (arg == "--linear") setting("video_filtering", text("linear"));
        else if (arg == "--filter")
        {
            std::string name = next();
            Frontend::VideoFiltering filtering = Frontend::VideoFiltering::None;
            if (!Frontend::ParseVideoFiltering(name, filtering)) { fprintf(stderr, "unknown filter %s (--help lists them)\n", name.c_str()); return false; }
            // stored as the app stores it, the enum's name in lower case
            std::string value = Frontend::VideoFilteringName(filtering);
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return (char)tolower(c); });
            setting("video_filtering", picojson::value(value));
        }
        else if (arg == "--deband" || arg == "--ds-colors" || arg == "--screen-shadow")
        {
            std::string value = next();
            if (value != "on" && value != "off") { fprintf(stderr, "%s needs on or off\n", arg.c_str()); return false; }
            setting(arg == "--deband" ? "video_deband" : arg == "--ds-colors" ? "video_ds_screen_colors" : "video_screen_shadow",
                picojson::value(value == "on"));
        }
        else if (arg == "--tilt-shift")
        {
            std::string spec = next();
            Frontend::TiltShift tilt;
            float color = -1;
            int count = sscanf(spec.c_str(), "%f,%f,%f,%f,%f,%f,%f,%f", &tilt.Top, &tilt.Bottom, &tilt.Center, &tilt.Width, &tilt.Radius,
                &tilt.Saturation, &tilt.Contrast, &color);
            if (count != 5 && count != 7 && count != 8)
            {
                fprintf(stderr, "bad --tilt-shift %s (TOP,BOTTOM,CENTER,WIDTH,RADIUS[,SATURATION,CONTRAST[,COLOR]])\n", spec.c_str());
                return false;
            }
            // held to what a script could ask for: the fades, the band and the color in 0-1, the radius to a test-sized 64 DS pixels
            tilt.Top = std::clamp(tilt.Top, 0.f, 1.f);
            tilt.Bottom = std::clamp(tilt.Bottom, 0.f, 1.f);
            tilt.Center = std::clamp(tilt.Center, 0.f, 1.f);
            tilt.Width = std::clamp(tilt.Width, 0.f, 1.f);
            tilt.Radius = std::clamp(tilt.Radius, 0.f, 64.f);
            tilt.Saturation = std::clamp(tilt.Saturation, 0.f, 4.f);
            tilt.Contrast = std::clamp(tilt.Contrast, 0.f, 4.f);
            if (count == 8)
                tilt.Color = std::clamp(color, 0.f, 1.f);
            opts.TiltShift = tilt;
        }
        else if (arg == "--bloom")
        {
            std::string spec = next();
            Frontend::Bloom given;
            int count = sscanf(spec.c_str(), "%f,%f,%f,%f,%f", &given.Strength, &given.Threshold, &given.Radius, &given.Vignette,
                &given.VignetteSize);
            if (count != 1 && count != 3 && count != 5)
            {
                fprintf(stderr, "bad --bloom %s (STRENGTH[,THRESHOLD,RADIUS[,VIGNETTE,SIZE]])\n", spec.c_str());
                return false;
            }
            // held to what a script could ask for (melon.screen.bloom and vignette)
            bloom.Strength = std::clamp(given.Strength, 0.f, 2.f);
            bloom.Threshold = std::clamp(given.Threshold, 0.f, 1.f);
            bloom.Radius = std::clamp(given.Radius, 0.f, 8.f);
            bloom.Vignette = std::clamp(given.Vignette, 0.f, 1.f);
            bloom.VignetteSize = std::clamp(given.VignetteSize, 0.f, 1.f);
        }
        else if (arg == "--bloom-all") bloom.OnlyThreeD = false;
        else if (arg == "--bloom-lights")
        {
            bloom.Lights = true;
            // its value is optional, so the next argument is only taken when it's a whole THRESHOLD[,STRENGTH]
            float threshold = bloom.LightThreshold, strength = bloom.LightStrength;
            int length = 0;
            if (i + 1 < argc)
            {
                const char* spec = argv[i + 1];
                int count = sscanf(spec, "%f%n,%f%n", &threshold, &length, &strength, &length);
                if (count >= 1 && spec[length] == 0)
                {
                    i++;
                    // held to what a script could ask for (melon.screen.bloom's light_threshold and light_strength)
                    bloom.LightThreshold = std::clamp(threshold, 0.f, 1.f);
                    if (count == 2)
                        bloom.LightStrength = std::clamp(strength, 0.f, 4.f);
                }
            }
        }
        else if (arg == "--haze")
        {
            std::string spec = next();
            Frontend::Bloom given;
            unsigned int color = given.HazeColor;
            int count = sscanf(spec.c_str(), "%f,%f,%f,%x", &given.Haze, &given.HazeStart, &given.HazeFalloff, &color);
            if (count != 1 && count != 3 && count != 4)
            {
                fprintf(stderr, "bad --haze %s (STRENGTH[,START,FALLOFF[,RRGGBB]])\n", spec.c_str());
                return false;
            }
            // held to what a script could ask for (melon.screen.haze)
            bloom.Haze = std::clamp(given.Haze, 0.f, 1.f);
            bloom.HazeStart = std::clamp(given.HazeStart, 0.f, 1.f);
            bloom.HazeFalloff = std::clamp(given.HazeFalloff, 0.f, 1.f);
            bloom.HazeColor = color & 0xFFFFFF;
        }
        else if (arg == "--dof")
        {
            std::string spec = next();
            Frontend::DepthOfField dof;
            int count = sscanf(spec.c_str(), "%f,%f,%f,%f,%f,%f,%f", &dof.Strength, &dof.Radius, &dof.Range, &dof.Falloff, &dof.FocusX, &dof.FocusY,
                &dof.FocusDepth);
            if (count != 2 && count != 4 && count != 6 && count != 7)
            {
                fprintf(stderr, "bad --dof %s (STRENGTH,RADIUS[,RANGE,FALLOFF[,FOCUS_X,FOCUS_Y[,FOCUS_DEPTH]]])\n", spec.c_str());
                return false;
            }
            // held to what a script could ask for (melon.screen.depth_of_field)
            dof.Strength = std::clamp(dof.Strength, 0.f, 1.f);
            dof.Radius = std::clamp(dof.Radius, 0.f, 12.f);
            dof.Range = std::clamp(dof.Range, 0.f, 1.f);
            dof.Falloff = std::clamp(dof.Falloff, 0.f, 1.f);
            dof.FocusX = std::clamp(dof.FocusX, -256.f, 512.f);
            dof.FocusY = std::clamp(dof.FocusY, -192.f, 384.f);
            dof.FocusDepth = count == 7 ? std::clamp(dof.FocusDepth, 0.f, 1.f) : -1.f;
            opts.DepthOfField = dof.IsOff() ? std::nullopt : std::optional<Frontend::DepthOfField>(dof);
        }
        else if (arg == "--shade")
        {
            std::string spec = next();
            Frontend::Shade shade;
            unsigned int color = shade.Color;
            int count = sscanf(spec.c_str(), "%f,%f,%f,%x", &shade.Strength, &shade.Radius, &shade.Range, &color);
            if (count != 1 && count != 3 && count != 4)
            {
                fprintf(stderr, "bad --shade %s (STRENGTH[,RADIUS,RANGE[,RRGGBB]])\n", spec.c_str());
                return false;
            }
            // held to what a script could ask for (melon.screen.shade)
            shade.Strength = std::clamp(shade.Strength, 0.f, 1.f);
            shade.Radius = std::clamp(shade.Radius, 1.f, 16.f);
            shade.Range = std::clamp(shade.Range, 0.f, 1.f);
            shade.Color = color & 0xFFFFFF;
            opts.Shade = shade.IsOff() ? std::nullopt : std::optional<Frontend::Shade>(shade);
        }
        else if (arg == "--sun")
        {
            std::string spec = next();
            Frontend::Sun sun;
            unsigned int color = sun.Color;
            std::array<float, 3>& d = sun.Direction;
            std::array<float, 3>& u = sun.Up;
            int count = sscanf(spec.c_str(), "%f,%f,%d,%f,%f,%x,%f,%f,%f,%f,%f,%f,%f", &sun.Strength, &sun.Length, &sun.Steps, &sun.Bias,
                &sun.Softness, &color, &d[0], &d[1], &d[2], &u[0], &u[1], &u[2], &sun.Near);
            if (!ParseSun(count, color, sun))
            {
                fprintf(stderr, "bad --sun %s (STRENGTH[,LENGTH,STEPS,BIAS[,SOFTNESS[,RRGGBB[,DX,DY,DZ[,UX,UY,UZ[,NEAR]]]]]])\n", spec.c_str());
                return false;
            }
            opts.Sun = sun.IsOff() ? std::nullopt : std::optional<Frontend::Sun>(sun);
        }
        else if (arg == "--sun-guard") opts.SunGuard = std::clamp(atoi(next().c_str()), 0, 128);
        else if (arg == "--sun-guard-sides")
        {
            std::string sides = next();
            if (sides != "auto" && sides != "all")
            {
                fprintf(stderr, "--sun-guard-sides needs auto or all\n");
                return false;
            }
            opts.SunGuardOnAllSides = sides == "all";
        }
        else if (arg == "--lua-script") opts.LuaScriptPaths.push_back(next());
        else if (arg == "--lua-option")
        {
            std::string spec = next();
            size_t eq = spec.find('=');
            if (eq == std::string::npos || eq == 0)
            {
                fprintf(stderr, "bad --lua-option %s (KEY=VALUE)\n", spec.c_str());
                return false;
            }
            opts.LuaOptions[spec.substr(0, eq)] = spec.substr(eq + 1);
        }
        else if (arg == "--output-cap") opts.OutputCap = true;
        else if (arg == "--vsync" || arg == "--frame-buffer")
        {
            std::string value = next();
            if (value != "on" && value != "off") { fprintf(stderr, "%s needs on or off\n", arg.c_str()); return false; }
            setting(arg == "--vsync" ? "frame_pacing_vsync" : "frame_pacing_buffer", picojson::value(value == "on"));
        }
        else if (arg == "--unthrottled") opts.Unthrottled = true;
        else if (arg == "--no-audio") setting("sound_enabled", picojson::value(false));
        else if (arg == "--audio-wav") opts.AudioWav = next();
        else if (arg == "--audio-log") opts.AudioLog = true;
        else if (arg == "--audio-trace") opts.AudioTrace = next();
        else if (arg == "--mic-wav") opts.MicWav = next();
        else if (arg == "--virtual-pad") opts.VirtualPad = next();
        else if (arg == "--lan-host")
        {
            opts.Lan.HostPlayers = atoi(next().c_str());
            if (opts.Lan.HostPlayers < 2 || opts.Lan.HostPlayers > 16) { fprintf(stderr, "bad --lan-host (2 to 16 players)\n"); return false; }
        }
        else if (arg == "--lan-join") opts.Lan.JoinAddress = next();
        else if (arg == "--frames") opts.Frames = strtoul(next().c_str(), nullptr, 0);
        else if (arg == "--game-state") opts.GameState = true;
        else if (arg == "--no-wide-battles") opts.WideBattles = false;
        else if (arg == "--no-wide-field") opts.WideField = false;
        else if (arg == "--screenshot") opts.ScreenshotPath = next();
        else if (arg == "--window-shot") opts.WindowShotPath = next();
        else if (arg == "--window-shot-linear") opts.WindowShotLinear = true;
        else if (arg == "--depth-shot") opts.DepthShotPath = next();
        else if (arg == "--depth-raw") opts.DepthRawPath = next();
        else if (arg == "--camera-dump") opts.CameraDumpPath = next();
        else if (arg == "--camera-shown") opts.CameraShownPath = next();
        else if (arg == "--list-textures") opts.ListTexturesPath = next();
        else if (arg == "--hide-textures")
        {
            std::string spec = next();
            if (!ParseTextureHashes(spec, MaxHiddenTextures, opts.HiddenTextures))
            {
                fprintf(stderr, "bad --hide-textures %s (HASH,... in hex, at most %u, none 0)\n", spec.c_str(), MaxHiddenTextures);
                return false;
            }
        }
        else if (arg == "--light-textures")
        {
            std::string spec = next();
            if (!ParseTextureHashes(spec, MaxLightTextures, opts.LightTextures))
            {
                fprintf(stderr, "bad --light-textures %s (HASH,... in hex, at most %u, none 0)\n", spec.c_str(), MaxLightTextures);
                return false;
            }
        }
        else if (arg == "--ui-textures")
        {
            std::string spec = next();
            if (!ParseTextureHashes(spec, MaxUiTextures, opts.UiTextures))
            {
                fprintf(stderr, "bad --ui-textures %s (HASH,... in hex, at most %u, none 0)\n", spec.c_str(), MaxUiTextures);
                return false;
            }
        }
        else if (arg == "--focus-textures")
        {
            std::string spec = next();
            if (!ParseTextureHashes(spec, MaxFocusTextures, opts.FocusTextures))
            {
                fprintf(stderr, "bad --focus-textures %s (HASH,... in hex, at most %u, none 0)\n", spec.c_str(), MaxFocusTextures);
                return false;
            }
        }
        else if (arg == "--hidden") opts.Hidden = true;
        else if (arg == "--gpu-sync") opts.GpuSync = true;
        else if (arg == "--desktop-gl") opts.DesktopGL = true;
        else if (arg == "--log") opts.LogPath = next();
        else if (arg == "--cache-dir") opts.CacheDir = next();
        else if (arg == "--verbose") Frontend::VerboseLog = true;
        else if (arg == "--open") opts.OpenScreen = next();
        else if (arg == "--ui-script") opts.UiScriptPath = next();
        else if (arg == "--state-dir") opts.StateDir = next();
        else if (arg == "--rom-folder") opts.RomFolders.push_back(next());
        else if (arg == "--rom-config")
        {
            std::string spec = next();
            size_t eq = spec.find('=');
            std::string error;
            Frontend::RomConfig check;
            if (eq == std::string::npos || !check.Apply(spec.substr(0, eq), spec.substr(eq + 1), error))
            {
                fprintf(stderr, "bad --rom-config %s (KEY=VALUE: %s)\n", spec.c_str(), error.empty() ? "no =" : error.c_str());
                return false;
            }
            opts.RomConfigOverrides.emplace_back(spec.substr(0, eq), spec.substr(eq + 1));
        }
        else if (arg == "--no-sync") opts.NoSync = true;
        else if (arg == "--sync-now") opts.SyncNow = true;
        else if (arg == "--metadata-base-url") opts.MetadataBaseUrl = next();
        else if (arg == "--thumbnails-base-url") opts.ThumbnailsBaseUrl = next();
        else if (arg == "--dat-url") opts.DatUrl = next();
        else if (arg == "--gba-thumbnails-base-url") opts.GbaThumbnailsBaseUrl = next();
        else if (arg == "--gba-dat-url") opts.GbaDatUrl = next();
        else if (arg == "--ra-web-api-key") opts.RaWebApiKey = next();
        else if (arg == "--no-ra") opts.NoRa = true;
        else if (arg == "--ra-hardcore")
        {
            std::string value = next();
            if (value != "on" && value != "off")
            {
                fprintf(stderr, "bad --ra-hardcore %s (on or off)\n", value.c_str());
                return false;
            }
            opts.RaHardcore = value == "on";
        }
        else if (arg == "--ra-host") opts.RaHost = next();
        else if (arg == "--ra-user") opts.RaUser = next();
        else if (arg == "--ra-token") opts.RaToken = next();
        else if (arg == "--sync-backoff") opts.SyncBackoffMs = std::max(1, atoi(next().c_str())) * 1000;
        else if (arg == "-h" || arg == "--help") { Usage(); exit(0); }
        else if (arg[0] == '-') { fprintf(stderr, "unknown option %s\n", arg.c_str()); return false; }
        else opts.RomPath = arg;
    }
    if (opts.RaUser.empty() != opts.RaToken.empty())
    {
        fprintf(stderr, "--ra-user and --ra-token go together\n");
        return false;
    }
    // as the app's LuaEffectRequests for bloom, which drops a request for none of them
    opts.Bloom = bloom.IsOff() ? std::nullopt : std::optional<Frontend::Bloom>(bloom);
    // a --layout is the screens together, unless --detach asks for them detached
    if (layoutGiven && !detachGiven)
        opts.SettingOverrides.emplace_back("desktop_screens", picojson::value(std::string("together")));
    // the library's folders for the run, in place of the saved ones
    if (!opts.RomFolders.empty())
    {
        picojson::array folders;
        for (const std::string& folder : opts.RomFolders)
            folders.emplace_back(Frontend::Library::NormalizePath(folder));
        opts.SettingOverrides.emplace_back("rom_search_dirs", picojson::value(folders));
    }
    return true;
}
