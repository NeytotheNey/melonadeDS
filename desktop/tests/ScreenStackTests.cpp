// Which screens are in sight, and when the game is
#include "Test.h"

#include "ui/ScreenStack.h"

using namespace Ui;

namespace
{

class TestScreen : public Screen
{
public:
    TestScreen(bool isOverlay, bool isDialog, bool showsCovered) : IsOver(isOverlay), IsBox(isDialog), Shows(showsCovered) {}
    const char* Id() const override { return "test"; }
    bool Overlay() const override { return IsOver; }
    bool IsDialog() const override { return IsBox; }
    bool ShowsCovered() const override { return Shows; }
    void Draw(App&) override {}

private:
    bool IsOver, IsBox, Shows;
};

using Stack = std::vector<std::unique_ptr<Screen>>;

std::unique_ptr<Screen> Page() { return std::make_unique<TestScreen>(false, false, true); }
std::unique_ptr<Screen> Dialog() { return std::make_unique<TestScreen>(true, true, false); }
std::unique_ptr<Screen> Editor() { return std::make_unique<TestScreen>(true, false, false); }

}

TEST(ScreenStack, aPageStaysInSightUnderAnyNumberOfDialogs)
{
    Stack stack;
    CHECK(!CoveredScreen(stack) && !HidesGame(stack));
    stack.push_back(Page());
    CHECK(!CoveredScreen(stack) && HidesGame(stack));
    stack.push_back(Page());
    CHECK(!CoveredScreen(stack));
    for (int dialogs = 0; dialogs < 3; dialogs++)
    {
        stack.push_back(Dialog());
        CHECK(CoveredScreen(stack) == stack[1].get() && HidesGame(stack));
    }
}

TEST(ScreenStack, theGameIsInSightUnderAnOverlayAndADialogAlone)
{
    Stack stack;
    stack.push_back(Dialog());
    CHECK(!CoveredScreen(stack) && !HidesGame(stack));
    stack.clear();
    stack.push_back(Page());
    stack.push_back(Editor());
    CHECK(!HidesGame(stack));
    // the editor's menu is over the editor, and the page under that stays out of sight
    stack.push_back(Dialog());
    stack.push_back(Dialog());
    CHECK(!CoveredScreen(stack) && !HidesGame(stack));
}
