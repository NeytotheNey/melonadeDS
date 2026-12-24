// The layout editor's panels and menus, as the app's; every change shows at once and can be undone.
#include "LayoutEditor.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <iterator>

#include "ControlsInternal.h"
#include "Gamescope.h"
#include "Settings.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"
#include "layout/Layouts.h"
#include "render/Backgrounds.h"

namespace Ui
{

using Frontend::EditorSpace;
using Frontend::IntRect;
using Frontend::LayoutComponent;
using Frontend::ScreenAspect;

namespace
{

const char* const TOP = "TOP_SCREEN";
const char* const BOTTOM = "BOTTOM_SCREEN";
// the app's default name for a new layout (custom_layout_default_name)
const char* const DEFAULT_NAME = "My Layout";
const char* const kModeLabels[] = {"Stretch", "Fit center", "Fit top", "Fit left", "Fit bottom", "Fit right"};
const char* const kOrientations[] = {"FOLLOW_SYSTEM", "PORTRAIT", "LANDSCAPE"};
const char* const kOrientationLabels[] = {"Follow system", "Portrait", "Landscape"};
const char* const kGridSizes[] = {"SMALL", "MEDIUM", "LARGE"};
const char* const kGridLabels[] = {"Small", "Medium", "Large"};

std::string Trimmed(const std::string& text)
{
    size_t start = text.find_first_not_of(" \t");
    if (start == std::string::npos)
        return "";
    return text.substr(start, text.find_last_not_of(" \t") - start + 1);
}

std::string Lower(std::string text)
{
    for (char& c : text)
        c = (char)std::tolower((unsigned char)c);
    return text;
}

int Cycle(int index, int change, int count)
{
    return ((index + change) % count + count) % count;
}

const char* AspectLabel(ScreenAspect aspect)
{
    switch (aspect)
    {
    case ScreenAspect::Ratio43: return "4:3";
    case ScreenAspect::Ratio169: return "16:9";
    case ScreenAspect::Wide: return "Wide";
    default: return "Free";
    }
}

// the rows of the editor's panel and menus, lower than a page's so that the panel fits its window
FlatRowSpec RowOf(const char* title, const std::string& summary, RowEnd end)
{
    FlatRowSpec spec;
    spec.Title = title;
    spec.Summary = summary;
    spec.End = end;
    spec.Height = summary.empty() ? 48 : 56;
    return spec;
}

bool ActionRow(App& app, const char* id, const char* title, const std::string& summary = "", bool isDefault = false, RowEnd end = RowEnd::None)
{
    return FlatRow(app, id, RowOf(title, summary, end), isDefault).Pressed;
}

bool SwitchRow(App& app, const char* id, const char* title, const std::string& summary, bool isOn)
{
    FlatRowSpec spec = RowOf(title, summary, RowEnd::Toggle);
    spec.On = isOn;
    spec.Height = 56;
    return FlatRow(app, id, spec).Pressed;
}

// A value between arrows: 1 or -1 for a step (confirm steps on), else 0
int StepRow(App& app, const char* id, const char* title, const std::string& value, const std::string& summary = "", bool isDefault = false,
    bool isEnabled = true)
{
    constexpr float WIDTH = 176, ARROW = 36;
    FlatRowSpec spec = RowOf(title, summary, RowEnd::Space);
    spec.EndWidth = WIDTH;
    spec.Enabled = isEnabled;
    RowResult row = FlatRow(app, id, spec, isDefault);
    RowInk ink(app.Terminal(), row.Active);
    ImVec2 min = row.End, max(min.x + app.Px(WIDTH), min.y + app.Px(spec.Height - 16));
    float arrow = app.Px(ARROW), alpha = isEnabled ? 1 : 0.4f;
    BoxAt(app, min, max, {0, WithAlpha(ink.Box, alpha)});
    auto centered = [&](const std::string& text, float size, float left, float right, ImU32 color)
    {
        ImVec2 extent = TextSize(app, app.Mono, size, text.c_str());
        TextAt(app, app.Mono, size, ImVec2((left + right - extent.x) / 2, (min.y + max.y - extent.y) / 2), WithAlpha(color, alpha), text.c_str());
    };
    centered(ARROW_BACK, MONO_16, min.x, min.x + arrow, ink.BoxText);
    centered(ARROW_NEXT, MONO_16, max.x - arrow, max.x, ink.BoxText);
    float room = max.x - min.x - 2 * arrow;
    centered(Ellipsize(app, app.Mono, MONO_13, UpperCase(value), room), MONO_13, min.x + arrow, max.x - arrow, ink.Value);
    if (row.Focused && !app.Busy && (PressedLeft() || PressedRight()))
        return PressedLeft() ? -1 : 1;
    if (!row.Pressed)
        return 0;
    float x = ImGui::GetIO().MousePos.x;
    return ImGui::IsMouseReleased(ImGuiMouseButton_Left) && x >= min.x && x < min.x + arrow ? -1 : 1;
}

class QuestionScreen : public Screen
{
public:
    QuestionScreen(std::string id, std::string title, std::string body, std::vector<DialogButton> buttons,
        std::function<void(App&, int)> picked, std::function<void(App&)> keep)
        : Name(std::move(id)), Title(std::move(title)), Body(std::move(body)), Buttons(std::move(buttons)), Picked(std::move(picked)),
          Keep(std::move(keep))
    {
    }

    const char* Id() const override { return Name.c_str(); }
    bool Overlay() const override { return true; }
    bool IsDialog() const override { return true; }

    void Draw(App& app) override
    {
        constexpr float WIDTH = 480;
        if (Keep)
            Keep(app);
        float padding = app.Px(DIALOG_PADDING);
        float width = std::min(ImGui::GetWindowSize().x - 2 * padding, app.Px(WIDTH)) - 2 * padding;
        float height = TextSize(app, app.Mono, MONO_14, Body.c_str(), width).y;
        Dialog dialog = DrawDialogBox(app, Title, WIDTH, height + app.Px(8), true);
        TextAt(app, app.Mono, MONO_14, ImVec2(dialog.Min.x + padding, dialog.Content.y), app.Terminal().Text, Body.c_str(), width);
        int button = DrawButtons(app, dialog);
        if (button < 0)
            return;
        app.Pop();
        Picked(app, button);
    }

private:
    // DialogButtons for a list that's kept
    int DrawButtons(App& app, const Dialog& dialog) const
    {
        switch (Buttons.size())
        {
        case 2: return DialogButtons(app, dialog, {Buttons[0], Buttons[1]});
        case 3: return DialogButtons(app, dialog, {Buttons[0], Buttons[1], Buttons[2]});
        default: return -1;
        }
    }

    std::string Name, Title, Body;
    std::vector<DialogButton> Buttons;
    std::function<void(App&, int)> Picked;
    std::function<void(App&)> Keep;
};

}

std::unique_ptr<Screen> MakeLayoutQuestion(const std::string& id, const std::string& title, const std::string& body,
    std::vector<DialogButton> buttons, std::function<void(App&, int)> picked, std::function<void(App&)> keep)
{
    return std::make_unique<QuestionScreen>(id, title, body, std::move(buttons), std::move(picked), std::move(keep));
}

void LayoutEditor::DrawPanel(App& app)
{
    const LayoutComponent* s = Selection();
    if (!s)
    {
        PanelOpen = false;
        return;
    }
    // a copy: a change below replaces the session's screens
    LayoutComponent screen = *s;
    const TerminalColors& c = app.Terminal();
    ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    float w = std::min(app.Px(420), size.x - app.Px(32));
    // docked on the side away from the screen (dockPanel docks on the half away from it)
    ImVec2 a = U((float)screen.Rect.X, (float)screen.Rect.Y), b = U((float)screen.Rect.Right(), (float)screen.Rect.Bottom());
    bool left = (a.x + b.x) / 2 > win.x + size.x / 2;
    float x0 = left ? win.x + app.Px(16) : win.x + size.x - w - app.Px(16);
    float y0 = win.y + app.Px(104), y1 = win.y + size.y - FooterHeight(app) - app.Px(8);
    PanelMin = Snap(app, ImVec2(x0, y0));
    PanelMax = Snap(app, ImVec2(x0 + w, std::max(y0 + app.Px(80), y1)));
    BoxAt(app, PanelMin, PanelMax, {WithAlpha(c.Ground, 0.96f), c.SegmentLine});
    BigLine title = FitBig(app, screen.IsTopScreen() ? "Top screen" : "Bottom screen", BIG_TITLE, w - app.Px(32));
    BigAt(app, title, ImVec2(PanelMin.x + app.Px(16), PanelMin.y + app.Px(14)), c.Ink);

    // the line around the panel stays clear of the rows' focus fill
    float line = LineWidth(app), top = PanelMin.y + app.Px(14 + 10) + title.Size.y;
    ImGui::SetCursorScreenPos(ImVec2(PanelMin.x + line, top));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::BeginChild("##panel", ImVec2(PanelMax.x - PanelMin.x - 2 * line, std::max(PanelMax.y - line - top, 1.f)), ImGuiChildFlags_NavFlattened);
    PanelRows(app, screen);
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void LayoutEditor::PanelRows(App& app, const LayoutComponent& screen)
{
    // the rows change a copy, stored once they're all drawn (a change replaces the session's screens)
    PanelEdit edit;
    edit.Screen = screen;
    EditorSpace space = Space(app, Selected);
    SizeRows(app, edit, space);
    ShapeRows(app, edit, space);
    ScaleRow(app, edit, space);
    PlaceRows(app, edit, space);
    FlatRowSpec remove = RowOf("Remove this screen", "Menu > Add puts it back", RowEnd::None);
    remove.Danger = true;
    edit.Remove = FlatRow(app, "##remove", remove).Pressed;
    edit.Done = ActionRow(app, "##done", "Done");
    ApplyPanel(edit, screen, space);
}

void LayoutEditor::SizeRows(App& app, PanelEdit& edit, const EditorSpace& space)
{
    // one row with the ratio locked, width and height when it's free (a pixel a step)
    IntRect& r = edit.Screen.Rect;
    char value[32];
    if (Aspect != ScreenAspect::Free)
    {
        snprintf(value, sizeof(value), "%d x %d", r.W, r.H);
        if (int ch = StepRow(app, "##size", "Size", value, "", true))
        {
            r = Frontend::ResizeTo(r, (float)(r.W + ch), (float)r.H, LockedRatio(), Anchor, space);
            edit.Kind = "size";
        }
        return;
    }
    snprintf(value, sizeof(value), "%d", r.W);
    if (int ch = StepRow(app, "##width", "Width", value, "", true))
    {
        r = Frontend::ResizeTo(r, (float)(r.W + ch), (float)r.H, std::nullopt, Anchor, space);
        edit.Kind = "size";
    }
    snprintf(value, sizeof(value), "%d", r.H);
    if (int ch = StepRow(app, "##height", "Height", value))
    {
        r = Frontend::ResizeTo(r, (float)r.W, (float)(r.H + ch), std::nullopt, Anchor, space);
        edit.Kind = "size";
    }
}

void LayoutEditor::ShapeRows(App& app, PanelEdit& edit, const EditorSpace& space)
{
    // the ratio it keeps: 4:3, 16:9 (in a wide variant the top screen's own ratio instead), free
    std::optional<float> wide = WideRatio(Selected);
    const std::optional<std::string>& wideKey = Session.Shown().WideAspect;
    const ScreenAspect aspects[3] = {ScreenAspect::Ratio43, wide ? ScreenAspect::Wide : ScreenAspect::Ratio169, ScreenAspect::Free};
    int aspectAt = (int)(std::find(aspects, aspects + 3, Aspect) - aspects);
    std::string aspectText = Aspect == ScreenAspect::Wide && wideKey ? "Wide (" + *wideKey + ")" : AspectLabel(Aspect);
    if (int ch = StepRow(app, "##aspect", "Aspect ratio", aspectText))
    {
        Aspect = aspects[Cycle(aspectAt % 3, ch, 3)];
        // the width kept, the height fixed to the new ratio
        if (std::optional<float> ratio = LockedRatio())
        {
            edit.Screen.Rect = Frontend::ResizeTo(edit.Screen.Rect, (float)edit.Screen.Rect.W, (float)edit.Screen.Rect.H, ratio, Anchor, space);
            edit.Kind = "aspect";
        }
    }
    // the variant's widescreen ratio, from its top screen (the app's Wide chip)
    if (!edit.Screen.IsTopScreen())
        return;
    const std::vector<std::string>& keys = Frontend::WidescreenAspectKeys();
    int at = wideKey ? (int)(std::find(keys.begin(), keys.end(), *wideKey) - keys.begin()) + 1 : 0;
    if (int ch = StepRow(app, "##wide", "Widescreen", wideKey ? *wideKey : "Off", "For WideMelon"))
    {
        int next = Cycle(std::min(at, (int)keys.size()), ch, (int)keys.size() + 1);
        edit.Wide = next == 0 ? std::optional<std::string>() : std::optional<std::string>(keys[next - 1]);
    }
}

void LayoutEditor::ScaleRow(App& app, PanelEdit& edit, const EditorSpace& space)
{
    // the DS screen at 1x, 2x and 3x where they fit, and as big as it fits (the app's scale shortcuts)
    IntRect& r = edit.Screen.Rect;
    std::optional<float> ratio = LockedRatio();
    std::vector<std::pair<std::string, std::pair<int, int>>> scales;
    for (int scale = 1; scale <= 3; scale++)
    {
        int w, h;
        Frontend::ScaleSize(scale, Aspect, ratio, w, h);
        if (w <= space.W && h <= space.H)
            scales.push_back({std::to_string(scale) + "x", {w, h}});
    }
    int fitW, fitH;
    Frontend::FitSize(r, ratio, space.W, space.H, fitW, fitH);
    scales.push_back({"Fit", {fitW, fitH}});
    int at = -1;
    for (size_t i = 0; i < scales.size() && at < 0; i++)
    {
        if (scales[i].second == std::make_pair(r.W, r.H))
            at = (int)i;
    }
    if (int ch = StepRow(app, "##scale", "Scale", at >= 0 ? scales[at].first : "Custom"))
    {
        int n = (int)scales.size();
        int next = at < 0 ? (ch > 0 ? 0 : n - 1) : Cycle(at, ch, n);
        r = Frontend::ResizeTo(r, (float)scales[next].second.first, (float)scales[next].second.second, ratio, Anchor, space);
        edit.Kind = "scale";
    }
}

void LayoutEditor::PlaceRows(App& app, PanelEdit& edit, const EditorSpace& space)
{
    LayoutComponent& c = edit.Screen;
    const LayoutComponent* other = Session.FindScreen(c.IsTopScreen() ? BOTTOM : TOP);
    int opacity = Frontend::RoundToInt(c.Alpha * 100);
    char value[16];
    snprintf(value, sizeof(value), "%d%%", opacity);
    if (int ch = StepRow(app, "##opacity", "Opacity", value))
    {
        c.Alpha = std::clamp(opacity + 5 * ch, 0, 100) / 100.f;
        edit.Kind = "opacity";
    }
    if (SwitchRow(app, "##ontop", "Above the other screen", "", c.OnTop))
    {
        c.OnTop = !c.OnTop;
        edit.Kind = "on top";
        // only one screen can be above the other
        if (c.OnTop && other && other->OnTop)
        {
            edit.Others.push_back(*other);
            edit.Others.back().OnTop = false;
        }
    }
    if (ActionRow(app, "##centerh", "Center horizontally"))
    {
        c.Rect.X = Frontend::CenteredStart(c.Rect.W, space.W);
        edit.Kind = "center";
    }
    if (ActionRow(app, "##centerv", "Center vertically"))
    {
        c.Rect.Y = Frontend::CenteredStart(c.Rect.H, space.H);
        edit.Kind = "center";
    }
    if (other && ActionRow(app, "##swap", c.IsTopScreen() ? "Swap places with the bottom screen" : "Swap places with the top screen"))
    {
        edit.Others.push_back(*other);
        edit.Others.back().Rect = c.Rect;
        c.Rect = other->Rect;
        edit.Kind = "swap";
    }
}

void LayoutEditor::ApplyPanel(const PanelEdit& edit, const LayoutComponent& before, const EditorSpace& space)
{
    if (edit.Wide)
    {
        Session.SetWideAspect(*edit.Wide);
        Changed();
        Select(Selected);
        Report("widescreen");
        return;
    }
    if (edit.Remove)
    {
        Session.RemoveScreen(before.Component);
        Changed();
        Report(("removed " + before.Component).c_str());
        Selected.clear();
        PanelOpen = false;
        return;
    }
    const LayoutComponent& c = edit.Screen;
    if (!(c.Rect == before.Rect) || c.Alpha != before.Alpha || c.OnTop != before.OnTop || !edit.Others.empty())
    {
        std::vector<LayoutComponent> changed = edit.Others;
        changed.push_back(c);
        Session.SetScreens(changed, Continues(edit.Kind.c_str()));
        Changed();
        if (edit.Kind == "center" || edit.Kind == "swap")
            Anchor = Frontend::NearestCorner(c.Rect, space.W, space.H);
        // the other screen's place has its own shape
        if (edit.Kind == "swap")
            Aspect = Frontend::GuessAspect(c.Rect, WideRatio(Selected));
        Report(edit.Kind.c_str());
    }
    if (edit.Done)
    {
        // as the app's Done: the controls close and the screen is let go
        PanelOpen = false;
        Selected.clear();
        Report("deselect");
    }
}

void LayoutEditor::OpenMenu(App& app)
{
    LayoutEditor* self = this;
    std::string body = StatusText();
    body[0] = (char)std::toupper((unsigned char)body[0]);
    app.Push(MakePanelScreen("layout-editor/menu", "Layout editor", body, [self](App& app) { self->MenuRows(app); }));
}

void LayoutEditor::MenuRows(App& app)
{
    Keep(app);
    Host& host = *HostRef;
    Frontend::Settings* settings = host.Settings;
    const Frontend::LayoutConfiguration& config = Session.Config();
    std::string name = config.Name && !config.Name->empty() ? *config.Name : "Not set";
    if (ActionRow(app, "##props", "Properties", name, true, RowEnd::Arrow))
    {
        app.Pop();
        OpenProperties(app);
        return;
    }
    const Frontend::ScreenLayout& shown = Session.Shown().Main;
    std::string background = (shown.BackgroundId && host.Backgrounds ? host.Backgrounds->NameOf(*shown.BackgroundId) : "None") + " \xc2\xb7 "
        + kModeLabels[(int)shown.GetMode()];
    if (ActionRow(app, "##background", "Background", background, false, RowEnd::Arrow))
    {
        app.Pop();
        OpenBackground(app);
        return;
    }
    bool snap = settings && settings->GetBool("layout_editor_snap_to_grid", false);
    if (settings && SwitchRow(app, "##snap", "Snap to grid", "To the grid, the edges and the other screen", snap))
        settings->Set("layout_editor_snap_to_grid", picojson::value(!snap));
    std::string grid = settings ? settings->GetString("layout_editor_grid_size", "MEDIUM") : "MEDIUM";
    int gridAt = grid == "SMALL" ? 0 : grid == "LARGE" ? 2 : 1;
    if (int ch = settings ? StepRow(app, "##grid", "Grid size", kGridLabels[gridAt]) : 0)
        settings->Set("layout_editor_grid_size", picojson::value(std::string(kGridSizes[Cycle(gridAt, ch, 3)])));
    for (const char* screen : {TOP, BOTTOM})
    {
        bool isTop = screen == TOP;
        if (Session.FindScreen(screen) || (Session.Target().Detached && isTop != Session.Target().TopScreen))
            continue;
        if (ActionRow(app, isTop ? "##addtop" : "##addbottom", isTop ? "Add the top screen" : "Add the bottom screen"))
        {
            app.Pop();
            // at 1x in the middle (the app adds a component at the top left at its default size)
            LayoutComponent c;
            c.Component = screen;
            int w, h;
            Frontend::ConstrainSize(Frontend::CONSOLE_ASPECT_RATIO, 256, 192, Session.Target().W, Session.Target().H, 1, w, h);
            c.Rect = {Frontend::CenteredStart(w, Session.Target().W), Frontend::CenteredStart(h, Session.Target().H), w, h};
            Session.SetScreens({c});
            Changed();
            Select(screen);
            Report("added");
            return;
        }
    }
    if (Session.CanUndo() && ActionRow(app, "##undo", "Undo", app.UsingPad() ? "X" : "Ctrl+Z"))
    {
        app.Pop();
        Clear(app);
        return;
    }
    if (Session.Target().Detached && ActionRow(app, "##other", "Edit the other window",
            Session.Target().TopScreen ? "The bottom screen's window" : "The top screen's window"))
    {
        app.Pop();
        Surface = 1 - Surface;
        Selected.clear();
        PanelOpen = false;
        return;
    }
    MenuSaveRows(app);
}

void LayoutEditor::MenuSaveRows(App& app)
{
    if (Session.Dirty() && ActionRow(app, "##revert", "Revert changes", "Back to the layout as it was saved"))
    {
        app.Pop();
        Session.Revert();
        Changed();
        Report("reverted");
        return;
    }
    if (ActionRow(app, "##reset", "Reset to default",
            Session.Target().Detached ? "No detached layouts: each window shows its screen at its fit" : "No sizes of its own: windows show the Default layout"))
    {
        app.Pop();
        Session.Reset();
        Changed();
        Report("reset");
        return;
    }
    if (ActionRow(app, "##save", "Save"))
    {
        app.Pop();
        Save(app, false);
        return;
    }
    if (ActionRow(app, "##saveexit", "Save and exit"))
    {
        app.Pop();
        Save(app, true);
        return;
    }
    if (ActionRow(app, "##exit", "Exit without saving"))
    {
        app.Pop();
        if (!Session.Dirty())
        {
            Exit(app);
            return;
        }
        LayoutEditor* self = this;
        app.Push(MakeLayoutQuestion("layout-editor/discard", "Discard changes?",
            "This layout has unsaved changes. They will be lost if you exit now.", {{"Cancel"}, {"Discard", true, true}},
            [self](App& app, int button)
            {
                if (button == 1)
                    self->Exit(app);
            },
            [self](App& app) { self->Keep(app); }));
    }
}

void LayoutEditor::OpenProperties(App& app)
{
    LayoutEditor* self = this;
    app.Push(MakePanelScreen("layout-editor/properties", "Properties",
        "Its name, and what the phone uses: the orientation it turns to, and its on-screen buttons' opacity (a window doesn't turn, and the "
        "desktop draws no buttons)",
        [self](App& app)
        {
            self->Keep(app);
            self->FinishNameEntry(app);
            const Frontend::LayoutConfiguration& config = self->Session.Config();
            if (ActionRow(app, "##name", "Name", config.Name && !config.Name->empty() ? *config.Name : "Not set", true, RowEnd::Arrow))
            {
                self->NameEntry = config.Name && !config.Name->empty() ? *config.Name : DEFAULT_NAME;
                self->PendingName = NameFor::Rename;
                app.OpenKeyboard(&self->NameEntry, "Layout name", 40);
            }
            int at = (int)(std::find_if(std::begin(kOrientations), std::end(kOrientations), [&](const char* o) { return config.Orientation == o; })
                - std::begin(kOrientations));
            if (int ch = StepRow(app, "##orientation", "Orientation", at < 3 ? kOrientationLabels[at] : config.Orientation))
                self->Session.SetProperties(kOrientations[Cycle(at % 3, ch, 3)], config.UseCustomOpacity, config.Opacity);
            if (SwitchRow(app, "##defaultopacity", "Use the default opacity", "For the phone's on-screen buttons", !config.UseCustomOpacity))
                self->Session.SetProperties(config.Orientation, !config.UseCustomOpacity, config.Opacity);
            char value[16];
            snprintf(value, sizeof(value), config.UseCustomOpacity ? "%d%%" : "Default", config.Opacity);
            int ch = StepRow(app, "##opacity", "Button opacity", value, "", false, config.UseCustomOpacity);
            if (ch && config.UseCustomOpacity)
                self->Session.SetProperties(config.Orientation, true, std::clamp(config.Opacity + 5 * ch, 0, 100));
            if (ActionRow(app, "##done", "Done"))
                app.Pop();
        }));
}

void LayoutEditor::OpenBackground(App& app)
{
    LayoutEditor* self = this;
    app.Push(MakePanelScreen("layout-editor/background", "Background", "Behind the screens, in this window's variant", [self](App& app)
    {
        self->Keep(app);
        Host& host = *self->HostRef;
        const Frontend::ScreenLayout& shown = self->Session.Shown().Main;
        std::string name = shown.BackgroundId && host.Backgrounds ? host.Backgrounds->NameOf(*shown.BackgroundId) : "None";
        if (ActionRow(app, "##pick", "Background", name, true, RowEnd::Arrow))
            self->OpenBackgroundList(app);
        int mode = (int)shown.GetMode();
        if (int ch = StepRow(app, "##mode", "Mode", kModeLabels[mode]))
        {
            self->Session.SetBackground(shown.BackgroundId, Frontend::BackgroundModeName((Frontend::BackgroundMode)Cycle(mode, ch, 6)));
            self->Changed();
            self->Report("background mode");
        }
        if (!host.Hidden && host.PickBackgroundFile && host.Backgrounds
            && ActionRow(app, "##file", "Add an image file", Frontend::IsUnderGamescope() ? "" : "The system's file dialog: needs a mouse or keyboard"))
        {
            // after the frame (the dialog is modal), as Open ROM; the editor may be gone by then
            std::weak_ptr<bool> alive = self->Alive;
            App* ui = &app;
            host.PickBackgroundFile([self, alive, ui](const std::string& file)
            {
                if (!alive.expired())
                    self->AddBackgroundFile(*ui, file);
            });
        }
        if (ActionRow(app, "##done", "Done"))
            app.Pop();
    }));
}

void LayoutEditor::AddBackgroundFile(App& app, const std::string& file)
{
    std::string error;
    std::optional<std::string> id = HostRef->Backgrounds->AddUserFile(Frontend::PathFromUtf8(file), error);
    if (!id)
    {
        app.Toast("Couldn't add it: " + error);
        return;
    }
    Session.SetBackground(id, Session.Shown().Main.Mode);
    Changed();
    Report("background");
}

void LayoutEditor::OpenBackgroundList(App& app)
{
    LayoutEditor* self = this;
    app.Push(MakePanelScreen("layout-editor/backgrounds", "Pick a background", "", [self](App& app)
    {
        self->Keep(app);
        Host& host = *self->HostRef;
        const Frontend::ScreenLayout& shown = self->Session.Shown().Main;
        std::string current = shown.BackgroundId ? Lower(*shown.BackgroundId) : "";
        std::optional<std::string> picked;
        bool chosen = false;
        FlatRowSpec row = RowOf("None", "", RowEnd::Check);
        row.On = current.empty();
        if (FlatRow(app, "##none", row, row.On).Pressed)
            chosen = true;
        if (host.Backgrounds)
        {
            for (const Frontend::Backgrounds::Entry& e : host.Backgrounds->All())
            {
                row = RowOf(e.Name.c_str(), e.BuiltIn ? "Built in" : "Yours", RowEnd::Check);
                row.On = Lower(e.Id) == current;
                if (FlatRow(app, ("##" + e.Id).c_str(), row, row.On).Pressed)
                {
                    picked = e.Id;
                    chosen = true;
                }
            }
        }
        if (chosen)
        {
            app.Pop();
            self->Session.SetBackground(picked, shown.Mode);
            self->Changed();
            self->Report("background");
        }
    }));
}

void LayoutEditor::FinishNameEntry(App& app)
{
    if (PendingName == NameFor::None || app.KeyboardOpen())
        return;
    NameFor what = PendingName;
    PendingName = NameFor::None;
    std::string name = Trimmed(NameEntry);
    if (name.empty())
    {
        if (what != NameFor::Rename)
            app.Toast("A layout needs a name to be saved");
        return;
    }
    if (!Session.Config().Name || *Session.Config().Name != name)
        Session.SetName(name);
    printf("layout editor: named \"%s\"\n", name.c_str());
    fflush(stdout);
    if (what != NameFor::Rename)
        Save(app, what == NameFor::SaveAndExit);
}

void LayoutEditor::Save(App& app, bool exitAfter)
{
    Host& host = *HostRef;
    const Frontend::LayoutConfiguration& config = Session.Config();
    if (!config.Name || Trimmed(*config.Name).empty())
    {
        // as the app asks for one before it saves
        NameEntry = DEFAULT_NAME;
        PendingName = exitAfter ? NameFor::SaveAndExit : NameFor::Save;
        app.OpenKeyboard(&NameEntry, "Layout name", 40);
        return;
    }
    if (!host.Layouts->CanSave())
    {
        app.Toast("layouts.json couldn't be read, so it isn't written over");
        return;
    }
    // a new layout from the one in use saved before any change: the screens it shows go into it, or it would be saved empty
    Session.StoreSeed();
    bool isNew = !config.Id;
    std::string id = isNew ? Frontend::Layouts::NewId() : *config.Id;
    Frontend::LayoutConfiguration toSave = config;
    toSave.Id = id;
    if (!host.Layouts->Put(toSave))
    {
        app.Toast("Couldn't save layouts.json");
        return;
    }
    Session.SetId(id);
    Session.MarkSaved();
    printf("layout editor: saved \"%s\" (%s)\n", toSave.Name->c_str(), id.c_str());
    fflush(stdout);
    app.Toast("Layout saved");
    if (host.LayoutsChanged)
        host.LayoutsChanged();
    if (PickAfterSave && isNew && host.PickLayoutInGame)
        host.PickLayoutInGame(id);
    PickAfterSave = false;
    if (exitAfter)
        Exit(app);
}

void LayoutEditor::AskExit(App& app)
{
    if (!Session.Dirty())
    {
        Exit(app);
        return;
    }
    LayoutEditor* self = this;
    printf("layout editor: unsaved changes, asking\n");
    fflush(stdout);
    app.Push(MakeLayoutQuestion("layout-editor/exit", "Save your changes?",
        "This layout has unsaved changes. They will be lost if you exit without saving.",
        {{"Keep editing"}, {"Discard", false, true}, {"Save", true}},
        [self](App& app, int button)
        {
            if (button == 2)
                self->Save(app, true);
            else if (button == 1)
                self->Exit(app);
        },
        [self](App& app) { self->Keep(app); }));
}

void LayoutEditor::Exit(App& app)
{
    if (HostRef && HostRef->SetLayoutPreview)
        HostRef->SetLayoutPreview(std::nullopt);
    printf("layout editor: closed%s\n", Session.Dirty() ? ", changes discarded" : "");
    fflush(stdout);
    app.Pop();
}

}
