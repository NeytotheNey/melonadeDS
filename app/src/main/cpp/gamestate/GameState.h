#ifndef GAMESTATE_H
#define GAMESTATE_H

#include <atomic>
#include "types.h"
#include "pk_nds_field.h"

namespace melonDS { class NDS; }

namespace MelonDSAndroid
{

/**
 * What a Pokemon game PokeDaisy's field read knows is doing this frame (the field, a text box, a battle, a menu screen, a fade), for the
 * WideMelon camera's auto zoom and melon.game.state(). The read is PokeDaisy's pk_nds_field.cpp, copied as it is next to this file; this is
 * its shim: RAM through MainRAM, the cart found at ROM load, and one update per emulated frame, only for a known cart that something asked
 * about lately, so other games pay nothing.
 */
class GameState
{
public:
    /**
     * The scenes, numbered like PokeDaisy's WideCamera.SCENE_* (WideCamera.kt's GameScene has the same numbers). PokeDaisy's DS build calls a
     * battle SCENE_OFF; it's BATTLE here (PokeDaisy's SCENE_BATTLE_START number) so scripts can tell it apart
     */
    enum Scene : int
    {
        Unknown = -1,
        Field = 0,
        Text = 1,
        Battle = 3,
        Off = 4,
        Fade = 5,
        Menu = 6,
    };

    /**
     * The cart just loaded ([rom] null for none): looks it up in the field read's tables, and forgets what scripts asked for. Before the
     * emulator thread runs the game
     */
    void setCart(const melonDS::u8* rom, melonDS::u32 romLength);
    /**
     * Forgets the scene (a reset or a state load); any thread
     */
    void reset();
    /**
     * Reads the scene after a frame ran, if the cart is known and the camera polled lately or a script asked; emulator thread
     */
    void update(melonDS::NDS* nds);
    /**
     * The scene of the last update, Unknown for an unknown cart or while nothing wanted it. Polling counts as wanting it for the next
     * kPollFrames frames, so the camera keeps it updated just by asking; any thread
     */
    int pollScene();
    /**
     * melon.game.state(): the scene, read now if the last frame didn't, and kept updated for the rest of the game; emulator thread. Unlike
     * pollScene's, a field or text box whose top screen doesn't show its 3D (isTop3DCovered) is a fade
     */
    int getSceneForScript(melonDS::NDS* nds);

    /**
     * Whether the cart is a Gen 4 game whose battles WideMelon draws wide (PokeDaisy's pk_nds_battle_margins: HG/SS, Platinum and Diamond
     * battles are 2D, with only the Pokemon in 3D; Gen 5's are all 3D and get the 3D wings like the field); any thread
     */
    bool hasWideBattles() const;
    /**
     * WideMelon's Gen 4 battles, before each frame: reads the last frame's scene (polling it, so it stays updated while this wants it) for
     * applyWideBattle, and returns whether the GPU 2D shadow should be in its wide battle mode (3) for this frame: from the first battle frame
     * until kWideBattleHoldFrames frames after the last, so a scene that drops out of a battle for a frame doesn't start the recorder over,
     * and never outside that, so the rest of the game runs as without the shadow. [isWideView] is whether the top screen is wider than 256;
     * emulator thread
     */
    bool updateWideBattle(bool isWideView);
    /**
     * PokeDaisy's EXPAND battle margins on the GPU 2D shadow: unit A's wide modes for this frame, from what updateWideBattle read. In a battle
     * the background (BG3) goes on past the screen with the sprites behind the Pokemon (platforms, trainers), and the text box's rows repeat
     * the screen's edge, and the HP boxes at the sides are carried a few pixels past it; anywhere else nothing does. After the shadow's mode
     * is set, as the shadow drops them while it's off, and before the renderer's SetOutputNeed, whose output cap follows them; emulator thread
     */
    void applyWideBattle(melonDS::NDS* nds) const;

    /**
     * Whether the cart is one the field read knows (Gen 4 and Gen 5), so the field edge carry can follow its overworld; any thread
     */
    bool hasWideField() const;
    /**
     * WideMelon's field edge carry, before each frame: reads the last frame's field bits (polling the scene, so they stay updated while this
     * wants them) and returns whether the carry is on for this frame: the top screen wider than 256 ([isWideView]) and the overworld
     * (isOverworld). The core then repeats the screen's edge into the wings on the rows its rule picks (GPU::SetWideFieldEdges); emulator
     * thread
     */
    bool updateWideField(bool isWideView);

    /**
     * Whether the cart is White 2 (USA / Europe, rev 0), the one cart whose weather updateWideWeather reads; any thread
     */
    bool hasWideWeather() const;
    /**
     * WideMelon's weather in the wings, before each frame: whether White 2's rain or snow sprites go into the wings this frame
     * (GPU::SetWideWeather): the top screen and the renderer's output wider than 256 ([isWideView]), the field shown with no menu screen
     * and no battle (a text box or the X menu counts), and, with [checksWeather], the field's weather (readWhite2Weather) on. The field bits
     * are the last frame's, as for the field edge carry; the weather is read now, after the last frame ran; emulator thread
     */
    bool updateWideWeather(melonDS::NDS* nds, bool isWideView, bool checksWeather);
    /**
     * PokeDaisy's overworld (pk_nds.cpp, after pk_ndsm_field_bits): the field map on screen with no menu screen and no battle (a text box
     * or the X menu over it still counts), or a battle that's all 3D like the field (Gen 5's, [isGen5]). [fieldBits] are the field read's
     * raw PK_NDS_FIELD_* bits
     */
    static bool isOverworld(int fieldBits, bool isGen5)
    {
        bool isBattle = (fieldBits & PK_NDS_FIELD_BATTLE) != 0;
        bool isFieldShown = (fieldBits & PK_NDS_FIELD_SCREEN) && !(fieldBits & (PK_NDS_FIELD_MENU | PK_NDS_FIELD_BATTLE));
        return isFieldShown || (isBattle && isGen5);
    }

    static const char* getSceneName(int scene);

private:
    int readScene(melonDS::NDS* nds, const PkNdsFieldGame* game);
    // Whether engine A is on top and shows no 3D of its own: its 3D layer is off, the display isn't the layers, or a direct-color bitmap BG
    // (a captured frame) is up. Gen 5's doors zoom the old map's last frame with the 3D off, then cross-fade it into the new map's 3D, which
    // the depth hands over as 2D meanwhile, while the field read already says field
    static bool isTop3DCovered(melonDS::NDS* nds);

    // White 2's field weather: the u16 at [[[GameSystem]+0x14]+0x20]+0x0C (the field map, then its weather block), 0 none, 1 snow, 2 rain;
    // 0 while a pointer on the way isn't in main RAM (between maps, menu screens)
    static int readWhite2Weather(melonDS::NDS* nds);

    // Frames the update keeps running after the last poll; generous, since fast-forward runs several frames per presented one
    static constexpr int kPollFrames = 240;
    // Frames the shadow's wide battle mode stays on after the last battle frame (updateWideBattle). Only the recorder runs meanwhile: with
    // no wide modes it draws nothing and the output cap is back (GLCompositor::OutputNeed)
    static constexpr int kWideBattleHoldFrames = 16;

    std::atomic<const PkNdsFieldGame*> game = nullptr;
    std::atomic<int> scene = Unknown;
    // The raw field bits the scene came from (pk_nds_field_state, with the text box's tiles checked), 0 whenever the scene is Unknown
    std::atomic<int> fieldBits = 0;
    std::atomic<int> framesSincePoll = kPollFrames;
    std::atomic_bool isResetPending = false;
    // Emulator thread only
    bool isScriptWanted = false;
    // updateWideBattle's: whether the last frame's scene was a battle, and the frames the wide battle mode has left after it
    bool isWideBattle = false;
    int wideBattleHold = 0;
};

}

#endif //GAMESTATE_H
