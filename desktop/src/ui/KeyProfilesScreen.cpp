// The key mapping profiles: a list to edit from the settings, and the same list to pick one for a game.
#include <string>

#include "Icons.h"
#include "Input.h"
#include "Library.h"
#include "PauseMenu.h"
#include "Screens.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

using Frontend::Input;
using Frontend::MappingSet;

constexpr const char* NOT_SAVED = "Couldn't save input_profiles.json; it holds until the app closes";

class KeyProfilesScreen : public Screen
{
public:
    KeyProfilesScreen(KeyProfilesFor mode, const Frontend::LibraryEntry* entry) : Mode(mode)
    {
        if (entry)
            Entry = *entry;
    }

    const char* Id() const override
    {
        return Mode == KeyProfilesFor::InGame ? "pause/key-mapping" : Mode == KeyProfilesFor::Game ? "library/key-mapping" : "input/profiles";
    }
    bool Overlay() const override { return Mode == KeyProfilesFor::InGame; }
    bool ShowsCovered() const override { return true; }

    void Draw(App& app) override
    {
        const TerminalColors& c = app.Terminal();
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        if (Overlay())
            ImGui::GetWindowDrawList()->AddRectFilled(win, ImVec2(win.x + size.x, win.y + size.y), WithAlpha(c.Ground, 0.94f));
        Input* input = app.GetHost().Input;
        if (ScreenHeader(app, "Key mapping", true) || !input)
        {
            app.Pop();
            return;
        }
        // a name typed, before the list is read, which storing it changes
        FinishKeyboard(app, *input);

        float width = std::min(size.x - 2 * app.Px(SCREEN_MARGIN), app.Px(760));
        float x = Snap(app, win.x + (size.x - width) / 2), top = win.y + app.Px(HEADER_HEIGHT);
        std::string note = Note(app);
        if (!note.empty())
        {
            TextAt(app, app.Mono, MONO_13, ImVec2(x + app.Px(TEXT_INSET), top), c.Dim,
                Ellipsize(app, app.Mono, MONO_13, note, width - 2 * app.Px(TEXT_INSET)).c_str());
            top += app.Px(28);
        }
        ImGui::SetCursorScreenPos(ImVec2(x, top));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::BeginChild("##profiles", ImVec2(width, win.y + size.y - FooterHeight(app) - top), ImGuiChildFlags_NavFlattened);
        DrawRows(app, *input);
        ImGui::Dummy(ImVec2(1, app.Px(24)));
        ImGui::EndChild();
        ImGui::PopStyleVar();
        FooterHints(app, {{"A|Enter", IsPicker() ? "Pick" : "Open"}, {"Right|Right", "Options", !input->Sets().empty()}, {"B|Esc", "Back"}},
            WithAlpha(c.Ground, 0.92f));
        OpenTyping(app);
    }

private:
    // the space the rows' texts keep at their start
    static constexpr float TEXT_INSET = 19;

    enum class Typing { None, New, Rename, Copy };

    bool IsPicker() const { return Mode != KeyProfilesFor::Settings; }

    bool IsForRun(App& app) const
    {
        Host& host = app.GetHost();
        return Mode == KeyProfilesFor::InGame && host.IsKeyMappingOfRun && host.IsKeyMappingOfRun();
    }

    // what a pick here changes, over the rows
    std::string Note(App& app) const
    {
        if (!IsPicker())
            return "";
        if (Mode == KeyProfilesFor::Game)
            return Entry.Name();
        return IsForRun(app) ? "Picking one changes this run's key mapping (--rom-config), which isn't saved"
                             : "Picking one changes this game's own key mapping";
    }

    void DrawRows(App& app, const Input& input)
    {
        // a game's profile that's gone shows as Default, as it plays
        std::string picked = IsPicker() ? CurrentId(app) : "";
        const MappingSet* pickedSet = input.FindSet(picked);
        std::string chosen, options;
        bool isChosen = false;

        FlatRowSpec spec;
        spec.End = IsPicker() ? RowEnd::Check : RowEnd::Arrow;
        spec.Title = "Default";
        spec.Summary = "For every game without a profile of its own";
        spec.On = IsPicker() && !pickedSet;
        if (FlatRow(app, "##default", spec, !pickedSet).Pressed)
            isChosen = true;
        spec.Summary.clear();
        spec.Action = OPTIONS;
        for (const MappingSet& set : input.Sets())
        {
            spec.Title = set.Name;
            spec.On = &set == pickedSet;
            RowResult row = FlatRow(app, ("##profile/" + set.Id).c_str(), spec, spec.On);
            if (row.Pressed)
            {
                isChosen = true;
                chosen = set.Id;
            }
            if (row.ActionPressed)
                options = set.Id;
        }
        spec = FlatRowSpec();
        spec.Title = "New profile";
        spec.Summary = "Starts as a copy of Default";
        if (FlatRow(app, "##new", spec).Pressed)
            StartTyping(Typing::New, "", "");

        // after the list, which these can change
        if (isChosen && IsPicker())
            Pick(app, chosen);
        else if (isChosen)
            app.Push(MakeInputScreen(chosen));
        else if (!options.empty())
            OpenOptions(app, options);
    }

    void OpenOptions(App& app, const std::string& id)
    {
        KeyProfilesScreen* self = this;
        app.Push(MakePanelScreen("input/profiles/options", app.GetHost().Input->SetName(id), "", [self, id](App& app)
        {
            const MappingSet* set = app.GetHost().Input->FindSet(id);
            if (!set)
            {
                app.Pop();
                return;
            }
            std::string name = set->Name;
            if (MenuRow(app, "##edit", Icon::Edit, "Edit", nullptr, true))
            {
                app.Pop();
                app.Push(MakeInputScreen(id));
            }
            else if (MenuRow(app, "##rename", Icon::Title, "Rename", nullptr))
            {
                app.Pop();
                self->StartTyping(Typing::Rename, id, name);
            }
            else if (MenuRow(app, "##duplicate", Icon::Layers, "Duplicate", "A new profile like this one, with a name of its own"))
            {
                app.Pop();
                self->StartTyping(Typing::Copy, id, name);
            }
            else if (MenuRow(app, "##delete", Icon::Delete, "Delete", nullptr))
            {
                app.Pop();
                AskDelete(app, id, name);
            }
        }));
    }

    static void AskDelete(App& app, const std::string& id, const std::string& name)
    {
        QuestionSpec question;
        question.Id = "input/profiles/delete";
        question.Title = "Delete \"" + name + "\"?";
        question.Body = "Games that use it play with Default again.";
        question.Yes = "Delete";
        question.No = "Cancel";
        question.IsYesDanger = true;
        question.Accept = [id, name](App& app)
        {
            bool isSaved = app.GetHost().Input->RemoveSet(id);
            app.Toast(isSaved ? "Profile \"" + name + "\" deleted" : NOT_SAVED);
        };
        app.Push(MakeQuestionScreen(std::move(question)));
    }

    // the keyboard opens once the list has its focus back from the options card (OpenTyping), so the row gets it again when it closes
    void StartTyping(Typing what, const std::string& id, const std::string& name)
    {
        TypingFor = what;
        TypingId = id;
        TypedText = name;
        IsTypingOpen = false;
    }

    void OpenTyping(App& app)
    {
        if (TypingFor == Typing::None || IsTypingOpen || WantFocus)
            return;
        IsTypingOpen = true;
        app.OpenKeyboard(&TypedText, TypingFor == Typing::Copy ? "Name of the copy" : "Profile name", Input::MAX_SET_NAME);
    }

    void FinishKeyboard(App& app, Input& input)
    {
        if (TypingFor == Typing::None || !IsTypingOpen || app.KeyboardOpen())
            return;
        Typing what = TypingFor;
        TypingFor = Typing::None;
        size_t start = TypedText.find_first_not_of(' ');
        // a blank name changes nothing
        if (start == std::string::npos)
            return;
        std::string name = TypedText.substr(start, TypedText.find_last_not_of(' ') - start + 1);
        if (what == Typing::Rename)
        {
            app.Toast(input.RenameSet(TypingId, name) ? "Renamed \"" + name + "\"" : NOT_SAVED);
            return;
        }
        std::string id;
        bool isSaved = input.AddSet(name, TypingId, id);
        if (id.empty())
            app.Toast("There are " + std::to_string(Input::MAX_SETS) + " profiles already, delete one first");
        else if (!isSaved)
            app.Toast(NOT_SAVED);
        else if (what == Typing::Copy)
            app.Toast("Copied as \"" + name + "\"");
        if (what == Typing::New && !id.empty())
            app.Push(MakeInputScreen(id));
    }

    Frontend::RomConfig CurrentConfig(App& app) const
    {
        Frontend::Library* lib = app.GetHost().Library;
        return lib ? lib->GetConfig(Frontend::Library::ConfigKey(Entry)) : Entry.Config;
    }

    std::string CurrentId(App& app) const
    {
        if (Mode == KeyProfilesFor::Game)
            return CurrentConfig(app).ControllerProfileId;
        Host& host = app.GetHost();
        return host.GameKeyMapping ? host.GameKeyMapping().value_or("") : "";
    }

    void Pick(App& app, const std::string& id)
    {
        Host& host = app.GetHost();
        bool isStored;
        if (Mode == KeyProfilesFor::Game)
        {
            Frontend::RomConfig config = CurrentConfig(app);
            config.ControllerProfileId = id;
            isStored = host.Library && host.Library->SetConfig(Frontend::Library::ConfigKey(Entry), config);
        }
        else
            isStored = host.PickGameKeyMapping && host.PickGameKeyMapping(id);
        app.Toast(isStored ? (IsForRun(app) ? "This run's key mapping: " : "This game's key mapping: ") + host.Input->SetName(id)
                           : "Couldn't save it in the library; it holds until the app closes");
        app.Pop();
    }

    KeyProfilesFor Mode;
    Frontend::LibraryEntry Entry;
    Typing TypingFor = Typing::None;
    bool IsTypingOpen = false;
    std::string TypingId, TypedText;
};

}

std::unique_ptr<Screen> MakeKeyProfilesScreen(KeyProfilesFor mode, const Frontend::LibraryEntry* entry)
{
    return std::make_unique<KeyProfilesScreen>(mode, entry);
}

}
