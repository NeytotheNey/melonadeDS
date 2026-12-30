#ifndef DEBUGPROPERTIES_H
#define DEBUGPROPERTIES_H

// Where MelonInstance follows the frontend switches (Overrides): debug builds and the desktop
#if defined(MELONADE_DEBUG_TOOLS) || !defined(__ANDROID__)
#define MELONADE_DEBUG_OVERRIDES
#endif

#ifdef MELONADE_DEBUG_OVERRIDES
namespace DebugProperties
{

/** Frontend switches, -1 when unset; debug builds read them in apply(), the desktop sets them from its command line. */
struct Overrides
{
    int threaded2d = -1;
    int glThread = -1;
    int hiresCapture = -1;
    int filter2d = -1;
    int halfCamera = -1;
    // gledgemark, over the "Edge marking" setting (GPU::GLEdgeMark)
    int edgeMark = -1;
    // glseams, over the "Fix floor seams" setting (GPU::GLSeams)
    int glSeams = -1;
    // sporkgl, over the SporkGL renderer setting (GPU::SporkGL, 0 to 4), whatever the renderer setting is
    int sporkGL = -1;
    // gpu2d, over the "Sharper rotated 2D" setting: the GPU::SetShadow2D mode (0 off, 1, 2 all), -1 when the setting decides.
    int gpu2d = -1;
    // gpu2dwide and gpu2daffine as read (0 when unset), for a shadow the setting turns on later
    int gpu2dWide = 0;
    int gpu2dAffine = 0;
    // 1 auto, 2 or 3 a forced divisor, over the setting; the desktop leaves it unset and sets GPU::Adaptive3D itself.
    int adaptive3d = -1;
    // dynres, over the "Dynamic resolution (Experimental)" setting (0 off included): the OpenGL or Vulkan scale lowered and raised between frames
    // (MelonInstance::updateDynamicRes), 1 auto, 2 flip; only while adaptive 3D is off
    int dynres = -1;
    // widelook: 0 keeps the WideMelon camera inside the zoom step's view (MelonInstance::updateLookView)
    int wideLook = -1;
#ifndef __ANDROID__
    // The desktop's --no-wide-battles: 0 keeps WideMelon's Gen 4 battles at the edge, as in other games (MelonInstance::applyShadow2DMode)
    int wideBattles = -1;
    // Desktop --no-wide-field: 0 keeps the Pokemon field's wings as in other games, without the field edge carry.
    int wideField = -1;
#endif
};

}
#endif

#ifdef MELONADE_DEBUG_TOOLS

#include <string>

namespace melonDS { class NDS; }

/** Debug builds only: debug.melonade.<switch> properties (or the app setting) change a switch at game start; unset means default. */
namespace DebugProperties
{

/** Reads debug.melonade.[name] into [value] (PROP_VALUE_MAX bytes); false if unset; an app override wins. */
bool read(const char* name, char* value);

/** Reads the on/off switch debug.melonade.[name]: 1 or 0, or -1 when it is unset or neither. */
int readBool(const char* name);

/** Sets the app's switches for the next game as name=value lines; replaces the last ones. */
void setOverrides(const std::string& text);

/** The switches read since the last setOverrides, marked by source ("(prop)", "(app, over prop X)", "unread:"). */
std::string describeActive();

/** Reads logaserror into MelonLog::isLogAsError before a DS console (MelonInstance) or the GBA core (setupGba) is built. */
void readLogAsError();

/** Applies every core switch to [nds] before the JIT compiles, logs a summary, returns the frontend switches. */
Overrides apply(melonDS::NDS& nds);

}

#endif

#endif //DEBUGPROPERTIES_H
