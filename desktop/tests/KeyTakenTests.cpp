// The keys that the player's bindings take from the fixed hotkeys
#include <utility>
#include <vector>

#include "KeyTaken.h"
#include "Test.h"

using namespace Frontend;

namespace
{

InputPart KeyPart(SDL_Keycode key) { return {InputPart::Kind::Key, (int)key, 0}; }

Binding Keys(const std::vector<SDL_Keycode>& keys)
{
    Binding binding;
    for (SDL_Keycode key : keys)
        binding.Parts.push_back(KeyPart(key));
    return binding;
}

DeviceProfile Keyboard(const std::vector<std::pair<Action, std::vector<SDL_Keycode>>>& bindings)
{
    DeviceProfile keyboard;
    keyboard.Keyboard = true;
    for (const auto& [action, keys] : bindings)
        keyboard.Map[(int)action].Primary = Keys(keys);
    return keyboard;
}

// the last of [held] is the one pressed now
bool Takes(const DeviceProfile& keyboard, const std::vector<SDL_Keycode>& held)
{
    Binding all = Keys(held);
    return IsKeyTaken(keyboard, {all.Parts.begin(), all.Parts.end()}, all.Parts.back());
}

}

TEST(KeyTaken, nothingBoundLeavesTheFixedKeys)
{
    CHECK(!Takes(Keyboard({}), {SDLK_F5}));
    CHECK(!Takes(Keyboard({{Action::A, {SDLK_x}}}), {SDLK_LCTRL, SDLK_r}));
    // an unbound key while a bound one is held
    CHECK(!Takes(Keyboard({{Action::A, {SDLK_x}}}), {SDLK_x, SDLK_F5}));
}

TEST(KeyTaken, ctrlRBoundTakesItAndRAloneDoesNot)
{
    DeviceProfile reset = Keyboard({{Action::Reset, {SDLK_LCTRL, SDLK_r}}});
    CHECK(Takes(reset, {SDLK_LCTRL, SDLK_r}));
    CHECK(!Takes(reset, {SDLK_r}));
    DeviceProfile alternate = Keyboard({});
    alternate.Map[(int)Action::Reset].Alt = Keys({SDLK_LCTRL, SDLK_r});
    CHECK(Takes(alternate, {SDLK_LCTRL, SDLK_r}));
    DeviceProfile plain = Keyboard({{Action::R, {SDLK_r}}});
    CHECK(Takes(plain, {SDLK_r}));
    CHECK(!Takes(plain, {SDLK_LCTRL, SDLK_r}));
}

TEST(KeyTaken, ctrlAsAGamesButtonTakesNoKeyBack)
{
    DeviceProfile game = Keyboard({{Action::B, {SDLK_LCTRL}}, {Action::R, {SDLK_r}}, {Action::TouchTap, {SDLK_F4}}, {Action::QuickSave, {SDLK_p}}});
    for (SDL_Keycode key : {SDLK_r, SDLK_F4, SDLK_p})
    {
        CHECK(Takes(game, {key}));
        CHECK(Takes(game, {SDLK_LCTRL, key}));
    }
    // a key that isn't bound keeps its job
    CHECK(!Takes(game, {SDLK_LCTRL, SDLK_F5}));
    CHECK(!Takes(Keyboard({{Action::B, {SDLK_LCTRL}}}), {SDLK_LCTRL, SDLK_r}));
}

TEST(KeyTaken, aComboNeedsAllItsKeys)
{
    DeviceProfile shifted = Keyboard({{Action::QuickSave, {SDLK_LSHIFT, SDLK_F5}}});
    CHECK(Takes(shifted, {SDLK_LSHIFT, SDLK_F5}));
    CHECK(!Takes(shifted, {SDLK_F5}));
    CHECK(Takes(Keyboard({{Action::QuickSave, {SDLK_F5}}}), {SDLK_LSHIFT, SDLK_F5}));
    DeviceProfile two = Keyboard({{Action::QuickSave, {SDLK_z, SDLK_F5}}});
    CHECK(Takes(two, {SDLK_z, SDLK_F5}));
    CHECK(!Takes(two, {SDLK_F5}));
}
