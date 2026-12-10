#ifndef GAMESTATE_H
#define GAMESTATE_H

#include <atomic>
#include "types.h"
#include "pk_nds_field.h"

namespace melonDS { class NDS; }

namespace MelonDSAndroid
{

/** Shim over PokeDaisy's field read, giving the scene to the WideMelon camera and melon.game.state(). */
class GameState
{
public:
    /** Scene numbers match WideCamera.SCENE_* and GameScene; DS battles are BATTLE here so scripts can tell them apart. */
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

    /** The cart just loaded ([rom] null for none): looks it up in the tables; before the emulator thread runs. */
    void setCart(const melonDS::u8* rom, melonDS::u32 romLength);
    /** Forgets the scene (reset or state load); any thread. */
    void reset();
    /** Reads the scene after a frame if the cart is known and someone polled or asked; emulator thread. */
    void update(melonDS::NDS* nds);
    /** Scene of the last update, Unknown for an unknown cart or when nothing wanted it; polling counts for kPollFrames frames. */
    int pollScene();
    /** melon.game.state(): the scene read now and kept updated; a field whose top 3D is covered counts as a fade. */
    int getSceneForScript(melonDS::NDS* nds);

    /** Whether the cart is a Gen 4 game whose battles WideMelon draws wide (2D battles); any thread. */
    bool hasWideBattles() const;
    /** Before each frame: whether the GPU 2D shadow is in wide battle mode (3), held kWideBattleHoldFrames after a battle. */
    bool updateWideBattle(bool isWideView);
    /** EXPAND battle margins on the GPU 2D shadow for this frame; set after the shadow mode and before SetOutputNeed; emulator thread. */
    void applyWideBattle(melonDS::NDS* nds) const;

    /** Whether the field read knows the cart (Gen 4 and Gen 5), so the edge carry can follow its overworld; any thread. */
    bool hasWideField() const;
    /** Before each frame: whether the field edge carry is on (wide top screen and overworld); emulator thread. */
    bool updateWideField(bool isWideView);

    /** Whether the cart is White 2 (USA/Europe rev 0), the one cart whose weather is read; any thread. */
    bool hasWideWeather() const;
    /** Before each frame: whether White 2's weather sprites go into the wings (wide output, field shown, weather on); emulator thread. */
    bool updateWideWeather(melonDS::NDS* nds, bool isWideView, bool checksWeather);
    /** The overworld: field map on screen with no menu screen or battle, or an all-3D Gen 5 battle; [fieldBits] are the raw bits. */
    static bool isOverworld(int fieldBits, bool isGen5)
    {
        bool isBattle = (fieldBits & PK_NDS_FIELD_BATTLE) != 0;
        bool isFieldShown = (fieldBits & PK_NDS_FIELD_SCREEN) && !(fieldBits & (PK_NDS_FIELD_MENU | PK_NDS_FIELD_BATTLE));
        return isFieldShown || (isBattle && isGen5);
    }

    static const char* getSceneName(int scene);

private:
    int readScene(melonDS::NDS* nds, const PkNdsFieldGame* game);
    static bool isTop3DCovered(melonDS::NDS* nds);

    static int readWhite2Weather(melonDS::NDS* nds);

    // Frames the update keeps running after the last poll; generous, since fast-forward runs several frames per presented one
    static constexpr int kPollFrames = 240;
    // Frames the wide battle mode stays on after the last battle frame; only the recorder runs, the output cap is back.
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
