// The app's GameState::isOverworld (app/src/main/cpp/gamestate): the field edge carry's gate from the field read's raw bits, PokeDaisy's
// overworld (pk_nds.cpp): the field on screen with no menu screen and no battle, a text box allowed, and Gen 5's all-3D battles
#include "Test.h"
#include "gamestate/GameState.h"

namespace Tests
{

using MelonDSAndroid::GameState;

static constexpr int FIELD = PK_NDS_FIELD_KNOWN | PK_NDS_FIELD_SCREEN;

TEST(GameStateOverworld, theFieldOnScreenIsTheOverworld)
{
    CHECK(GameState::isOverworld(FIELD, false));
    CHECK(GameState::isOverworld(FIELD, true));
}

TEST(GameStateOverworld, aTextBoxOverTheFieldIsTheOverworld)
{
    CHECK(GameState::isOverworld(FIELD | PK_NDS_FIELD_TEXT | PK_NDS_FIELD_LOCKED, false));
}

TEST(GameStateOverworld, aMenuScreenIsNot)
{
    CHECK(!GameState::isOverworld(FIELD | PK_NDS_FIELD_MENU, false));
    CHECK(!GameState::isOverworld(FIELD | PK_NDS_FIELD_MENU, true));
}

TEST(GameStateOverworld, noFieldOnScreenIsNot)
{
    CHECK(!GameState::isOverworld(PK_NDS_FIELD_KNOWN, false));
    CHECK(!GameState::isOverworld(0, true));
}

TEST(GameStateOverworld, aGen4BattleIsNot)
{
    CHECK(!GameState::isOverworld(PK_NDS_FIELD_KNOWN | PK_NDS_FIELD_BATTLE, false));
    CHECK(!GameState::isOverworld(FIELD | PK_NDS_FIELD_BATTLE, false));
}

TEST(GameStateOverworld, aGen5BattleIs)
{
    CHECK(GameState::isOverworld(PK_NDS_FIELD_KNOWN | PK_NDS_FIELD_BATTLE, true));
    CHECK(GameState::isOverworld(PK_NDS_FIELD_KNOWN | PK_NDS_FIELD_BATTLE | PK_NDS_FIELD_MENU, true));
}

}
