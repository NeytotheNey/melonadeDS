// The app's GameState::isOverworld gate for the field edge carry, from the field read's raw bits and PokeDaisy's overworld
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
