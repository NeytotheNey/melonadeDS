// The menus' drag scrolling and focus on a real ImGui context, with fed events and no window
#include <cfloat>
#include <functional>
#include <string>

#include "imgui.h"
#include "imgui_internal.h"
#include "Test.h"
#include "ui/DragScroll.h"
#include "ui/FocusReturn.h"
#include "ui/PointerDrag.h"

using namespace Ui;

namespace
{

// a screen with a button over a list of rows, as the menus build theirs
struct Menu
{
    static constexpr int ROWS = 40;
    static constexpr float ROW_HEIGHT = 50;
    static constexpr ImVec2 BUTTON = ImVec2(100, 25), ON_LIST = ImVec2(100, 300);

    ImGuiContext* Context;
    DragScroll Drag;
    DragState State;
    FocusReturn Return;
    bool WantsFocus = false; // the button takes it, as a screen's default item
    double Now = 0;
    float Scroll = 0, ScrollMost = 0;
    int Pressed = -1; // the row, or ROWS for the button
    PointerDrag ButtonDrag = PointerDrag::None;

    Menu()
    {
        Context = ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(400, 500);
        io.DeltaTime = 1 / 60.f;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        io.ConfigNavCursorVisibleAlways = true;
        io.BackendFlags |= ImGuiBackendFlags_HasGamepad | ImGuiBackendFlags_RendererHasTextures;
        Frame();
        ImGui::GetIO().AddFocusEvent(true);
        Frame(3);
    }
    ~Menu() { ImGui::DestroyContext(Context); }
    Menu(const Menu&) = delete;

    void Frame(int count = 1)
    {
        for (int i = 0; i < count; i++)
        {
            ImGui::NewFrame();
            Now += 1 / 60.;
            State = Drag.Update({Now, 1, true});
            if (Return.Update())
                WantsFocus = true;
            Draw();
            ImGui::EndFrame();
        }
    }

    void Draw()
    {
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::Begin("screen", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollWithMouse);
        Item("button", ROWS, ImVec2(400, 50));
        ImGui::BeginChild("list", ImVec2(400, 400), ImGuiChildFlags_NavFlattened);
        for (int i = 0; i < ROWS; i++)
            Item(std::to_string(i).c_str(), i, ImVec2(380, ROW_HEIGHT));
        Scroll = ImGui::GetScrollY();
        ScrollMost = ImGui::GetScrollMaxY();
        ImGui::EndChild();
        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    void Item(const char* id, int index, ImVec2 size)
    {
        if (ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav))
            Pressed = index;
        if (index == ROWS)
            ButtonDrag = ItemPointerDrag();
        if (index == ROWS && WantsFocus)
        {
            ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
            WantsFocus = false;
        }
    }

    void Mouse(ImVec2 pos)
    {
        ImGui::GetIO().AddMousePosEvent(pos.x, pos.y);
        Frame();
    }
    void Down(ImVec2 pos)
    {
        ImGui::GetIO().AddMousePosEvent(pos.x, pos.y);
        ImGui::GetIO().AddMouseButtonEvent(0, true);
        Frame();
    }
    void Up()
    {
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        Frame();
    }
    void Tap(ImVec2 pos)
    {
        Down(pos);
        Frame(2);
        Up();
        Frame();
    }
    void Key(ImGuiKey key)
    {
        ImGui::GetIO().AddKeyEvent(key, true);
        Frame();
        ImGui::GetIO().AddKeyEvent(key, false);
        Frame(2);
    }
    // a quick drag up the list, which goes on after it
    void Flick()
    {
        Down(ON_LIST);
        for (int i = 1; i <= 5; i++)
            Mouse(ImVec2(ON_LIST.x, ON_LIST.y - 25 * i));
        Up();
        Frame();
    }
    bool HasFocus() const { return Context->NavWindow && Context->NavId != 0; }
};

}

namespace Tests
{

TEST(MenuInput, aTapPressesAndADragScrolls)
{
    Menu menu;
    menu.Tap(Menu::ON_LIST);
    CHECK_EQ(5, menu.Pressed);
    menu.Pressed = -1;
    menu.Flick();
    CHECK(menu.State.IsFlicking);
    CHECK(menu.Scroll > 90);
    CHECK_EQ(-1, menu.Pressed);
}

TEST(MenuInput, thePressThatStopsAFlickKeepsTheFocus)
{
    Menu menu;
    menu.Tap(Menu::ON_LIST);
    menu.Pressed = -1;
    menu.Flick();
    CHECK(menu.HasFocus());
    menu.Tap(Menu::ON_LIST);
    CHECK(!menu.State.IsFlicking);
    CHECK_EQ(-1, menu.Pressed);
    CHECK(menu.HasFocus());
    // so the keys go on from there
    menu.Key(ImGuiKey_GamepadDpadDown);
    menu.Key(ImGuiKey_GamepadFaceDown);
    CHECK(menu.Pressed >= 0);
}

TEST(MenuInput, aKeyWithoutAFocusOnlyBringsItBack)
{
    for (ImGuiKey key : {ImGuiKey_GamepadFaceDown, ImGuiKey_Enter, ImGuiKey_GamepadDpadDown, ImGuiKey_UpArrow})
    {
        Menu menu;
        ImGui::FocusWindow(nullptr);
        menu.Frame(2);
        CHECK(!menu.HasFocus());
        CHECK(!menu.WantsFocus);
        menu.Key(key);
        CHECK(menu.HasFocus());
        CHECK_EQ(-1, menu.Pressed);
        // and the next press is one again
        menu.Key(ImGuiKey_GamepadFaceDown);
        CHECK_EQ(Menu::ROWS, menu.Pressed);
    }
}

TEST(MenuInput, aTapElsewhereEndsTheFlickAndCounts)
{
    Menu menu;
    menu.Flick();
    menu.Tap(Menu::BUTTON);
    CHECK_EQ(Menu::ROWS, menu.Pressed);
    CHECK(!menu.State.IsFlicking);
}

TEST(MenuInput, anItemsOwnDragIsLetGoWhereThePointerIs)
{
    Menu menu;
    CHECK(menu.ButtonDrag == PointerDrag::None);
    menu.Down(Menu::BUTTON);
    menu.Mouse(ImVec2(250, 25));
    CHECK(menu.ButtonDrag == PointerDrag::Held);
    // also away from it
    menu.Mouse(ImVec2(300, 300));
    CHECK(menu.ButtonDrag == PointerDrag::Held);
    menu.Up();
    CHECK(menu.ButtonDrag == PointerDrag::LetGo);
    menu.Frame();
    CHECK(menu.ButtonDrag == PointerDrag::None);
}

TEST(MenuInput, anItemsOwnDragIsLostWithTheWindowsFocus)
{
    Menu menu;
    menu.Down(Menu::BUTTON);
    menu.Mouse(ImVec2(250, 25));
    ImGui::GetIO().AddFocusEvent(false);
    menu.Frame();
    CHECK(menu.ButtonDrag == PointerDrag::Lost);
    menu.Frame();
    CHECK(menu.ButtonDrag == PointerDrag::None);
    CHECK_EQ(-1, menu.Pressed);
}

TEST(MenuInput, aWindowThatLosesItsFocusUnderAFingerKeepsItsScroll)
{
    Menu menu;
    menu.Down(Menu::ON_LIST);
    menu.Mouse(ImVec2(100, 250));
    menu.Mouse(ImVec2(100, 240));
    float scroll = menu.Scroll;
    CHECK(scroll > 0);
    ImGui::GetIO().AddFocusEvent(false);
    menu.Frame(30);
    CHECK_NEAR(scroll, menu.Scroll, 1);
    CHECK(menu.Scroll < menu.ScrollMost);
    CHECK_EQ(-1, menu.Pressed);
}

}
