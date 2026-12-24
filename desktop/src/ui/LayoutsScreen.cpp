// The layouts list, as the app's layout list; three entry points and a custom layout's options button.
#include <string>

#include "Icons.h"
#include "LayoutEditor.h"
#include "Library.h"
#include "Screens.h"
#include "Settings.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"
#include "layout/Layouts.h"

namespace Ui
{

namespace
{

using Frontend::LayoutChoice;

// The global layout without a game: input_layout_id, else desktop_layout, else Default.
const LayoutChoice& GlobalLayout(const Frontend::Layouts& layouts, const Frontend::Settings& settings)
{
    std::string id = settings.GetString("input_layout_id", "");
    if (const LayoutChoice* c = id.empty() ? nullptr : layouts.Find(id))
        return *c;
    if (id.empty() && settings.Find("desktop_layout"))
    {
        if (const LayoutChoice* c = layouts.FindByName(settings.GetString("desktop_layout", "")))
            return *c;
    }
    return layouts.Default();
}

// what a row says about a layout under its name
std::string Kind(const LayoutChoice& c)
{
    if (c.BuiltIn != Frontend::BuiltInLayout::None)
        return "Built in";
    size_t sizes = c.Config.Variants.size();
    std::string kind = sizes == 1 ? "1 size" : std::to_string(sizes) + " sizes";
    if (c.Config.Detached)
        kind += ", detached windows";
    return kind;
}

class LayoutsScreen : public Screen
{
public:
    LayoutsScreen(LayoutsFor mode, const Frontend::LibraryEntry* entry) : Mode(mode)
    {
        if (entry)
            Entry = *entry;
    }

    const char* Id() const override { return Mode == LayoutsFor::InGame ? "pause/layout" : Mode == LayoutsFor::Game ? "library/layout" : "layouts"; }
    bool Overlay() const override { return Mode == LayoutsFor::InGame; }
    bool ShowsCovered() const override { return true; }

    void Draw(App& app) override
    {
        const TerminalColors& c = app.Terminal();
        Host& host = app.GetHost();
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        if (Mode == LayoutsFor::InGame)
            ImGui::GetWindowDrawList()->AddRectFilled(win, ImVec2(win.x + size.x, win.y + size.y), WithAlpha(c.Ground, 0.94f));

        if (ScreenHeader(app, Mode == LayoutsFor::Game ? "Game layout" : "Layout", true))
        {
            app.Pop();
            return;
        }
        if (!host.Layouts || !host.Settings)
            return;
        // a rename or a copy's name typed, before the list's layouts are read (storing it rebuilds them)
        FinishKeyboard(app);
        const Frontend::Layouts& layouts = *host.Layouts;
        const LayoutChoice& global = GlobalLayout(layouts, *host.Settings);

        // the one picked now
        std::string picked;
        if (Mode == LayoutsFor::Global)
            picked = global.Id();
        else if (Mode == LayoutsFor::Game)
            picked = CurrentConfig(app).LayoutId;
        else if (host.LayoutInUse)
            picked = host.LayoutInUse();
        // a game's layout that's gone shows as the global one, as it plays
        if (Mode == LayoutsFor::Game && !picked.empty() && !layouts.Find(picked))
            picked.clear();

        float width = std::min(size.x - 2 * app.Px(SCREEN_MARGIN), app.Px(760));
        float x = Snap(app, win.x + (size.x - width) / 2), top = win.y + app.Px(HEADER_HEIGHT);
        std::string note = Note(host);
        if (!note.empty())
        {
            TextAt(app, app.Mono, MONO_13, ImVec2(x + app.Px(TEXT_INSET), top), c.Dim,
                Ellipsize(app, app.Mono, MONO_13, note, width - 2 * app.Px(TEXT_INSET)).c_str());
            top += app.Px(28);
        }
        ImGui::SetCursorScreenPos(ImVec2(x, top));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::BeginChild("##layouts", ImVec2(width, win.y + size.y - FooterHeight(app) - top), ImGuiChildFlags_NavFlattened);

        // as the app's list: a new layout starts from the Default
        FlatRowSpec spec;
        spec.Title = "New layout";
        spec.Summary = "Starts from the Default";
        if (FlatRow(app, "##new", spec).Pressed)
            app.Push(MakeLayoutEditorScreen({LayoutEditorOpen::What::New, ""}));
        spec.End = RowEnd::Check;
        if (Mode == LayoutsFor::Game)
        {
            spec.Title = "Use global layout";
            spec.Summary = "Now " + global.DisplayName;
            spec.On = picked.empty();
            if (FlatRow(app, "##global", spec, spec.On).Pressed)
                Pick(app, "", "Use global layout");
        }
        DrawRows(app, layouts, picked);
        if (layouts.CustomCount() == 0)
            DrawNoneNote(app, width);
        ImGui::Dummy(ImVec2(1, app.Px(24)));
        ImGui::EndChild();
        ImGui::PopStyleVar();
        FooterHints(app, {{"A|Enter", "Pick"}, {"Right|Right", "Options", layouts.CustomCount() > 0}, {"B|Esc", "Back"}}, WithAlpha(c.Ground, 0.92f));
        OpenTyping(app);
    }

private:
    // the space the rows' texts keep at their start
    static constexpr float TEXT_INSET = 19;

    // what a pick here changes, over the rows
    std::string Note(const Host& host) const
    {
        if (Mode == LayoutsFor::Game)
            return Entry.Name();
        if (Mode == LayoutsFor::Global || !host.LayoutSource)
            return "";
        std::string source = host.LayoutSource();
        return source == "game" ? "Picking one changes this game's own layout"
            : source == "run"  ? "Picking one changes this run's layout (--layout), which isn't saved"
                               : "Picking one changes the global layout";
    }

    static void DrawNoneNote(App& app, float width)
    {
        ImVec2 at = ImGui::GetCursorScreenPos();
        float line = FontPx(app, app.Mono, MONO_13), y = at.y + app.Px(16);
        for (const std::string& text : WrapLines(app, app.Mono, MONO_13,
                 "Layouts made on the phone show here once its layouts.json is in the profile folder", width - 2 * app.Px(TEXT_INSET), 4))
        {
            TextAt(app, app.Mono, MONO_13, ImVec2(at.x + app.Px(TEXT_INSET), y), app.Terminal().Dim, text.c_str());
            y += line;
        }
        ImGui::Dummy(ImVec2(1, y - at.y));
    }

    // the layouts, each a row that picks it, with a custom one's options behind the button at its end
    void DrawRows(App& app, const Frontend::Layouts& layouts, const std::string& picked)
    {
        std::string options;
        for (const LayoutChoice& choice : layouts.All())
        {
            FlatRowSpec spec;
            spec.Title = choice.DisplayName;
            spec.End = RowEnd::Check;
            spec.On = choice.Id() == picked;
            spec.Summary = (Mode == LayoutsFor::Global && spec.On ? "Global \xc2\xb7 " : "") + Kind(choice);
            // the app's built-in Default has no options; nor have the desktop's arrangements
            spec.Action = choice.BuiltIn == Frontend::BuiltInLayout::None ? OPTIONS : nullptr;
            RowResult row = FlatRow(app, ("##" + choice.Id()).c_str(), spec, spec.On);
            if (row.Pressed)
                Pick(app, choice.Id(), choice.DisplayName);
            if (row.ActionPressed)
                options = choice.Id();
        }
        // after the list, which opening them can't change any more
        if (!options.empty())
            OpenOptions(app, options);
    }

    // a custom layout's options as in the app's row menu: edit, copy (asking a name), delete, plus rename (the app renames in the editor)
    void OpenOptions(App& app, const std::string& id)
    {
        const LayoutChoice* c = app.GetHost().Layouts->Find(id);
        if (!c)
            return;
        LayoutsScreen* self = this;
        app.Push(MakePanelScreen("layouts/options", c->DisplayName, "", [self, id](App& app)
        {
            const Frontend::LayoutConfiguration* config = app.GetHost().Layouts->FindCustom(id);
            if (!config)
            {
                app.Pop();
                return;
            }
            std::string name = config->Name.value_or("");
            if (MenuRow(app, "##edit", Icon::Edit, "Edit", nullptr, true))
            {
                app.Pop();
                app.Push(MakeLayoutEditorScreen({LayoutEditorOpen::What::Layout, id}));
            }
            else if (MenuRow(app, "##rename", Icon::Title, "Rename", nullptr))
            {
                app.Pop();
                self->StartTyping(app, Typing::Rename, id, name);
            }
            else if (MenuRow(app, "##copy", Icon::Layers, "Copy", "A new layout like this one, with a name of its own"))
            {
                app.Pop();
                self->StartTyping(app, Typing::Copy, id, name);
            }
            else if (MenuRow(app, "##delete", Icon::Delete, "Delete", nullptr))
            {
                app.Pop();
                self->AskDelete(app, id, name);
            }
        }));
    }

    void AskDelete(App& app, const std::string& id, const std::string& name)
    {
        LayoutsScreen* self = this;
        std::string body = "It goes from layouts.json for good. Games that use it use the global layout again; if it's the global layout, the "
                           "Default takes its place.";
        app.Push(MakeLayoutQuestion("layouts/delete", "Delete \"" + (name.empty() ? std::string("Unnamed layout") : name) + "\"?", body,
            {{"Cancel", true}, {"Delete", false, true}}, [self, id, name](App& app, int button)
            {
                if (button == 1)
                    self->Delete(app, id, name);
            }));
    }

    void Delete(App& app, const std::string& id, const std::string& name)
    {
        Host& host = app.GetHost();
        bool wasGlobal = host.Settings && host.Settings->GetString("input_layout_id", "") == id;
        if (!host.Layouts->Remove(id))
        {
            app.Toast("Couldn't save layouts.json");
            return;
        }
        // first: the list was made again, so the frontend's own pointers into it go stale until this
        if (host.LayoutsChanged)
            host.LayoutsChanged();
        // the app's fallback when the selected layout goes (LayoutsViewModel.applyFallbackLayout)
        if (wasGlobal && host.ChangeSetting)
            host.ChangeSetting("input_layout_id", picojson::value(std::string(Frontend::Layouts::DEFAULT_ID)));
        app.Toast("Layout \"" + name + "\" deleted");
    }

    enum class Typing { None, Rename, Copy };

    // the keyboard opens once the list has its focus back from the options card (OpenTyping), so the row gets it again when it closes
    void StartTyping(App& app, Typing what, const std::string& id, const std::string& name)
    {
        (void)app;
        TypingFor = what;
        TypingId = id;
        TypedText = name;
        TypingOpen = false;
    }

    void OpenTyping(App& app)
    {
        if (TypingFor == Typing::None || TypingOpen || WantFocus)
            return;
        TypingOpen = true;
        app.OpenKeyboard(&TypedText, TypingFor == Typing::Rename ? "Layout name" : "Name of the copy", 40);
    }

    void FinishKeyboard(App& app)
    {
        if (TypingFor == Typing::None || !TypingOpen || app.KeyboardOpen())
            return;
        Typing what = TypingFor;
        TypingFor = Typing::None;
        Host& host = app.GetHost();
        const Frontend::LayoutConfiguration* config = host.Layouts->FindCustom(TypingId);
        size_t start = TypedText.find_first_not_of(' ');
        std::string name = start == std::string::npos ? "" : TypedText.substr(start, TypedText.find_last_not_of(' ') - start + 1);
        // a blank name changes nothing, as the app's rename keeps the old one
        if (!config || name.empty())
            return;
        Frontend::LayoutConfiguration changed = *config;
        changed.Name = name;
        // the app's copyLayout: the same layout without its id, which saving gives a new one
        if (what == Typing::Copy)
            changed.Id = Frontend::Layouts::NewId();
        if (!host.Layouts->Put(changed))
        {
            app.Toast("Couldn't save layouts.json");
            return;
        }
        if (host.LayoutsChanged)
            host.LayoutsChanged();
        app.Toast(what == Typing::Copy ? "Copied as \"" + name + "\"" : "Renamed \"" + name + "\"");
    }

    Typing TypingFor = Typing::None;
    bool TypingOpen = false;
    std::string TypingId, TypedText;

    Frontend::RomConfig CurrentConfig(App& app) const
    {
        Frontend::Library* lib = app.GetHost().Library;
        return lib ? lib->GetConfig(Frontend::Library::ConfigKey(Entry)) : Entry.Config;
    }

    void Pick(App& app, const std::string& id, const std::string& name)
    {
        Host& host = app.GetHost();
        if (Mode == LayoutsFor::Global)
        {
            if (host.ChangeSetting)
                host.ChangeSetting("input_layout_id", picojson::value(id));
            app.Toast("Layout: " + name);
        }
        else if (Mode == LayoutsFor::Game)
        {
            Frontend::RomConfig config = CurrentConfig(app);
            config.LayoutId = id;
            Frontend::Library* lib = host.Library;
            if (lib && !lib->SetConfig(Frontend::Library::ConfigKey(Entry), config))
                app.Toast("Couldn't save it in the library; it holds until the app closes");
            else
                app.Toast(id.empty() ? "This game uses the global layout" : "This game's layout: " + name);
        }
        else
        {
            std::string source = host.LayoutSource ? host.LayoutSource() : "global";
            if (host.PickLayoutInGame)
                host.PickLayoutInGame(id);
            app.Toast((source == "game" ? "This game's layout: " : source == "run" ? "This run's layout: " : "Layout: ") + name);
        }
        app.Pop();
    }

    LayoutsFor Mode;
    Frontend::LibraryEntry Entry;
};

}

std::unique_ptr<Screen> MakeLayoutsScreen(LayoutsFor mode, const Frontend::LibraryEntry* entry)
{
    return std::make_unique<LayoutsScreen>(mode, entry);
}

}
