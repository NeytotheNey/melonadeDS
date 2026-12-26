// The cheats' lists, as the app's CheatsScreen.kt has them: the games, a game's folders, a folder's cheats, and the ones that are on.
#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "CheatScreens.h"
#include "PauseMenu.h"
#include "Screens.h"
#include "Settings.h"
#include "SettingsRows.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"
#include "cheats/Cheats.h"

namespace Ui
{

namespace
{

using Frontend::Cheat;
using Frontend::CheatDb;
using Frontend::CheatFolder;
using Frontend::CheatGame;
using Frontend::CheatRom;

constexpr float ROW_HEIGHT = 60;
constexpr float ACTION_HEIGHT = 44;
constexpr size_t NAME_BYTES = 200, TOAST_NAME_BYTES = 48, DESCRIPTION_BYTES = 600, FOLDER_NAME_LENGTH = 100;
constexpr const char* DEFAULT_FOLDER = "My cheats";

// A header, buttons under it, and rows read from the database, of which only the ones in sight are drawn.
class CheatRowsScreen : public Screen
{
public:
    explicit CheatRowsScreen(std::string subtitle) : Subtitle(OneLine(subtitle, NAME_BYTES)) {}

    bool ShowsCovered() const override { return true; }
    bool IsWaiting() const override { return !IsLoaded; }

    // a page of rows further
    void Tab(App&, int direction) override
    {
        int count = RowCount();
        if (count > 0)
            FocusOn(std::clamp(FocusedRow + direction * std::max(RowsInSight - 1, 1), 0, count - 1));
    }

    void Draw(App& app) override
    {
        if (IsGone && app.TopId() == Id())
        {
            app.Pop();
            app.Toast("These cheats were replaced or deleted");
            return;
        }
        Frontend::Cheats& cheats = *app.GetHost().Cheats;
        if (!AskedChange || (ReloadsOnChange() && *AskedChange != cheats.Changes()))
        {
            if (!AskedChange)
                AskedAt = app.Now();
            AskedChange = cheats.Changes();
            Load(cheats);
        }
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        if (ScreenHeader(app, Title(), true, Subtitle.c_str()))
            app.Pop();
        float width = std::min(size.x - 2 * app.Px(SCREEN_MARGIN), app.Px(760));
        float x = Snap(app, win.x + (size.x - width) / 2), top = win.y + app.Px(HEADER_HEIGHT);
        top += DrawNote(app, ImVec2(x, top), width);
        ImGui::SetCursorScreenPos(ImVec2(x, top));
        if (DrawActions(app))
            top += app.Px(ACTION_HEIGHT + 12);

        ImGui::SetCursorScreenPos(ImVec2(x, top));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        if (ResetScroll)
            ImGui::SetNextWindowScroll(ImVec2(0, 0));
        ResetScroll = false;
        ImGui::BeginChild("##rows", ImVec2(width, std::max(win.y + size.y - FooterHeight(app) - top, 1.f)), ImGuiChildFlags_NavFlattened);
        RowsInSight = (int)(ImGui::GetWindowSize().y / app.Px(ROW_HEIGHT));
        if (RowCount() > 0)
            DrawRows(app);
        else
            DrawEmpty(app);
        ImGui::EndChild();
        ImGui::PopStyleVar();
        DrawHints(app);
    }

protected:
    virtual const char* Title() const { return "Cheats"; }
    virtual void Load(Frontend::Cheats& cheats) = 0;
    // off where the rows would go away under the player
    virtual bool ReloadsOnChange() const { return true; }
    virtual int RowCount() const = 0;
    virtual int64_t RowId(int index) const = 0;
    virtual void DrawRow(App& app, int index, bool isDefault) = 0;
    // the buttons over the rows, with one of them the default when there are no rows; false without any
    virtual bool DrawActions(App&) { return false; }
    virtual const char* EmptyText() const = 0;
    virtual void DrawHints(App& app) = 0;

    // [ask] on the database's worker, then [take] here if this screen is still there and has asked for nothing newer
    template <class T>
    void AskFor(Frontend::Cheats& cheats, std::function<T(CheatDb&)> ask, std::function<void(T)> take)
    {
        cheats.Ask<T>(std::move(ask), [this, alive = std::weak_ptr<int>(Alive), turn = ++LoadTurn, take = std::move(take)](T rows)
        {
            if (alive.expired() || turn != LoadTurn)
                return;
            int before = IsLoaded ? RowCount() : -1;
            take(std::move(rows));
            IsLoaded = true;
            int count = RowCount();
            // a first load starts at the top, a new row is the last one, and a deleted one leaves its place to the next
            if (count != before)
                FocusOn(before < 0 ? 0 : count > before ? count - 1 : std::max(std::min(FocusedRow, count - 1), 0));
        });
    }
    // what the player just changed here isn't in an answer still on its way
    void DropAnswers() { LoadTurn++; }

    void FocusOn(int row)
    {
        FocusedRow = row;
        FocusId = 0;
        WantFocus = true;
    }

    // a row of buttons over the list; the one pressed, or -1
    int ActionButtons(App& app, std::initializer_list<const char*> texts)
    {
        int pressed = -1, index = 0;
        ImVec2 pos = ImGui::GetCursorScreenPos();
        for (const char* text : texts)
        {
            BoxButtonSpec spec;
            spec.Text = text;
            spec.Compact = true;
            ImGui::SetCursorScreenPos(pos);
            ImGui::PushID(text);
            if (BoxButton(app, "##action", spec, index == 0 && IsLoaded && RowCount() == 0))
                pressed = index;
            pos.x = ImGui::GetItemRectMax().x + app.Px(6);
            ImGui::PopID();
            index++;
        }
        return pressed;
    }

    int FocusedRow = 0;
    // what the screen is about isn't in the database any more, after an import: it closes
    bool IsGone = false;

private:
    void DrawRows(App& app)
    {
        ImGuiListClipper clipper;
        clipper.Begin(RowCount());
        if (WantFocus)
            clipper.IncludeItemsByIndex(FocusedRow, std::min(FocusedRow + 2, RowCount()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
            {
                ImGui::PushID((void*)(intptr_t)RowId(i));
                DrawRow(app, i, i == FocusedRow);
                ImGui::PopID();
            }
        }
    }

    // says why nothing happens in the game while the setting is off
    float DrawNote(App& app, ImVec2 pos, float width)
    {
        Host& host = app.GetHost();
        if (!host.Settings || host.Settings->GetBool("cheats_enabled", false))
            return 0;
        TextAt(app, app.Mono, MONO_13, pos, app.Terminal().Dim,
            Ellipsize(app, app.Mono, MONO_13, "Cheats are off. Settings > Cheats turns them on", width).c_str());
        return app.Px(30);
    }

    void DrawEmpty(App& app)
    {
        constexpr double SHOW_LOADING_AFTER = 0.2; // seconds
        ImVec2 min = ImGui::GetWindowPos(), size = ImGui::GetWindowSize(), max(min.x + size.x, min.y + size.y);
        if (IsLoaded)
            Message(app, min, max, "No cheats", EmptyText());
        else if (app.Now() - AskedAt > SHOW_LOADING_AFTER)
            Message(app, min, max, "Loading", nullptr);
    }

    std::string Subtitle;
    std::optional<uint32_t> AskedChange;
    double AskedAt = 0;
    std::shared_ptr<int> Alive = std::make_shared<int>(0);
    unsigned LoadTurn = 0;
    int RowsInSight = 1;
    bool IsLoaded = false, ResetScroll = true;
};

// Switches [cheat] in the list at once and then in the database.
void Toggle(App& app, Cheat& cheat)
{
    cheat.IsEnabled = !cheat.IsEnabled;
    App* ui = &app;
    app.GetHost().Cheats->Change([id = cheat.Id, isEnabled = cheat.IsEnabled](CheatDb& db) { return db.SetEnabled(id, isEnabled); },
        [ui](bool isOk)
        {
            if (!isOk)
                ui->Toast("Could not save cheat changes");
        });
    printf("ui: cheat \"%s\" %s\n", OneLine(cheat.Name, NAME_BYTES).c_str(), cheat.IsEnabled ? "on" : "off");
    fflush(stdout);
}

FlatRowSpec CheatRow(const Cheat& cheat)
{
    FlatRowSpec spec;
    spec.Title = OneLine(cheat.Name, NAME_BYTES);
    spec.Summary = OneLine(cheat.Description, NAME_BYTES);
    spec.End = RowEnd::Toggle;
    spec.On = cheat.IsEnabled;
    spec.Height = ROW_HEIGHT;
    return spec;
}

// The cheats of a game that are on. One switched off here stays in the list until it's left, as in the app.
class EnabledCheatsScreen : public CheatRowsScreen
{
public:
    EnabledCheatsScreen(int64_t gameId, const std::string& gameName) : CheatRowsScreen(gameName), GameId(gameId) {}

    const char* Id() const override { return "cheats/enabled"; }

protected:
    const char* Title() const override { return "Enabled cheats"; }
    bool ReloadsOnChange() const override { return false; }
    const char* EmptyText() const override { return "You haven't enabled any cheat for this ROM"; }
    int RowCount() const override { return (int)Rows.size(); }
    int64_t RowId(int index) const override { return Rows[index] >= 0 ? Shown[Rows[index]].Id : Rows[index]; }

    void Load(Frontend::Cheats& cheats) override
    {
        AskFor<std::vector<Cheat>>(cheats, [id = GameId](CheatDb& db) { return db.EnabledCheats(id); }, [this](std::vector<Cheat> found)
        {
            Shown = std::move(found);
            for (int i = 0; i < (int)Shown.size(); i++)
            {
                // a folder's label is a row of its own, whose number is below zero
                if (i == 0 || Shown[i].FolderName != Shown[i - 1].FolderName)
                    Rows.push_back(-1 - i);
                Rows.push_back(i);
            }
        });
    }

    void DrawRow(App& app, int index, bool isDefault) override
    {
        if (Rows[index] < 0)
        {
            ImVec2 pos = ImGui::GetCursorScreenPos();
            float height = app.Px(ROW_HEIGHT);
            ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + height - app.Px(32)));
            SectionLabel(app, OneLine(Shown[-1 - Rows[index]].FolderName, NAME_BYTES).c_str());
            ImGui::SetCursorScreenPos(pos);
            ImGui::Dummy(ImVec2(1, height));
            return;
        }
        Cheat& cheat = Shown[Rows[index]];
        RowResult row = FlatRow(app, "##cheat", CheatRow(cheat), isDefault || (index == FocusedRow + 1 && Rows[FocusedRow] < 0));
        if (row.Focused && !WantFocus)
            FocusedRow = index;
        if (row.Pressed)
            Toggle(app, cheat);
    }

    void DrawHints(App& app) override
    {
        FooterHints(app, {{"L/R|Q/W", "Page"}, {"A|Enter", "Switch"}, {"B|Esc", "Back"}}, app.Terminal().Ground);
    }

private:
    int64_t GameId;
    std::vector<Cheat> Shown;
    std::vector<int> Rows; // an index in Shown, or -1 less one for the label over it
};

// A folder's cheats, with a switch each, and the player's own to add, change and delete.
class FolderCheatsScreen : public CheatRowsScreen
{
public:
    FolderCheatsScreen(int64_t gameId, const std::string& gameName, bool isGba, const CheatFolder& folder)
        : CheatRowsScreen(folder.Name), GameId(gameId), GameName(gameName), IsGba(isGba), FolderId(folder.Id)
    {
    }

    const char* Id() const override { return "cheats/folder"; }

    void Clear(App& app) override
    {
        if (const Cheat* cheat = Focused())
            AskDelete(app, *cheat);
    }
    void Extra(App& app) override
    {
        if (const Cheat* cheat = Focused())
            OpenOptions(app, *cheat);
    }

protected:
    const char* EmptyText() const override { return "This folder is empty. Try adding your own cheat code"; }
    int RowCount() const override { return (int)Shown.size(); }
    int64_t RowId(int index) const override { return Shown[index].Id; }

    void Load(Frontend::Cheats& cheats) override
    {
        using Answer = std::pair<bool, std::vector<Cheat>>;
        AskFor<Answer>(cheats, [id = FolderId](CheatDb& db) { return Answer(db.HasFolder(id), db.CheatsIn(id)); }, [this](Answer answer)
        {
            IsGone = !answer.first;
            Shown = std::move(answer.second);
        });
    }

    bool DrawActions(App& app) override
    {
        int pressed = ActionButtons(app, {"New cheat", "Enabled cheats"});
        if (pressed == 0)
            app.Push(MakeCheatFormScreen(FolderId, {}, IsGba));
        else if (pressed == 1)
            app.Push(std::make_unique<EnabledCheatsScreen>(GameId, GameName));
        return true;
    }

    void DrawRow(App& app, int index, bool isDefault) override
    {
        Cheat& cheat = Shown[index];
        FlatRowSpec spec = CheatRow(cheat);
        spec.Action = OPTIONS;
        RowResult row = FlatRow(app, "##cheat", spec, isDefault);
        if ((row.Focused || row.ActionFocused) && !WantFocus)
        {
            FocusedRow = index;
            FocusedFrame = ImGui::GetFrameCount();
        }
        if (row.Pressed)
        {
            DropAnswers();
            Toggle(app, cheat);
        }
        if (row.ActionPressed)
            OpenOptions(app, cheat);
    }

    void DrawHints(App& app) override
    {
        bool isOnRow = Focused() != nullptr;
        FooterHints(app, {{"X|Del", "Delete", isOnRow}, {"Y|Y", "Options", isOnRow}, {"A|Enter", "Switch"}, {"B|Esc", "Back"}}, app.Terminal().Ground);
    }

private:
    // the cheat whose row has the focus, null while a button has it
    const Cheat* Focused() const
    {
        bool isNow = ImGui::GetFrameCount() - FocusedFrame <= 1;
        return isNow && FocusedRow < (int)Shown.size() ? &Shown[FocusedRow] : nullptr;
    }

    void OpenOptions(App& app, const Cheat& cheat)
    {
        // its whole description, which the row cuts
        std::string description = OneLine(cheat.Description, DESCRIPTION_BYTES);
        app.Push(MakePanelScreen("cheats/options", OneLine(cheat.Name, NAME_BYTES), description, [this, cheat](App& app)
        {
            if (MenuRow(app, "##edit", 0, "Edit", nullptr, true))
            {
                app.Pop();
                app.Push(MakeCheatFormScreen(FolderId, cheat, IsGba));
            }
            else if (MenuRow(app, "##delete", 0, "Delete", nullptr))
            {
                app.Pop();
                AskDelete(app, cheat);
            }
        }));
    }

    static void AskDelete(App& app, const Cheat& cheat)
    {
        QuestionSpec question;
        question.Id = "cheats/delete";
        question.Title = "Delete this cheat?";
        question.Body = OneLine(cheat.Name, NAME_BYTES);
        question.Yes = "Delete";
        question.No = "Cancel";
        question.IsYesDanger = true;
        question.Accept = [id = cheat.Id, name = OneLine(cheat.Name, TOAST_NAME_BYTES)](App& app)
        {
            App* ui = &app;
            app.GetHost().Cheats->Change([id](CheatDb& db) { return db.DeleteCheat(id); },
                [ui, name](bool isOk) { ui->Toast(isOk ? "Cheat \"" + name + "\" deleted" : "Couldn't delete the cheat"); });
        };
        app.Push(MakeQuestionScreen(std::move(question)));
    }

    int64_t GameId;
    std::string GameName;
    bool IsGba;
    int64_t FolderId;
    std::vector<Cheat> Shown;
    int FocusedFrame = -2;
};

// A new folder's name, "My cheats" unless something else is typed; it closes once [add] worked.
std::unique_ptr<Screen> MakeNewFolderPanel(std::function<bool(CheatDb& db, const std::string& name)> add)
{
    struct Form
    {
        std::string Name;
        bool IsSaving = false, IsSaved = false;
    };
    auto form = std::make_shared<Form>();
    return MakePanelScreen("cheats/new-folder", "Add cheat folder", "", [form, add = std::move(add)](App& app)
    {
        if (form->IsSaved)
        {
            app.Pop();
            return;
        }
        ImVec2 pos = ImGui::GetCursorScreenPos();
        float width = ImGui::GetContentRegionAvail().x, padding = app.Px(DIALOG_PADDING);
        ImGui::SetCursorScreenPos(ImVec2(pos.x + padding, pos.y));
        ImGui::BeginChild("##name", ImVec2(width - 2 * padding, app.Px(68)), ImGuiChildFlags_NavFlattened);
        TextFieldSpec field;
        field.Label = "Name";
        field.Value = OneLine(form->Name, NAME_BYTES);
        field.Placeholder = DEFAULT_FOLDER;
        if (TextField(app, "##field", field) && !form->IsSaving)
            app.OpenKeyboard(&form->Name, "Folder name", FOLDER_NAME_LENGTH);
        ImGui::EndChild();
        ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + app.Px(68 + 8)));
        int pressed = PanelButtons(app, {{"Cancel"}, {"Add", true}});
        if (pressed == 0)
            app.Pop();
        if (pressed != 1 || form->IsSaving)
            return;
        form->IsSaving = true;
        std::string name = form->Name.find_first_not_of(' ') == std::string::npos ? DEFAULT_FOLDER : form->Name;
        App* ui = &app;
        app.GetHost().Cheats->Change([add, name](CheatDb& db) { return add(db, name); }, [ui, form](bool isOk)
        {
            form->IsSaving = false;
            form->IsSaved = isOk;
            if (!isOk)
                ui->Toast("Couldn't add the folder");
        });
    });
}

// A game's folders: the running game's, which may have none in the database yet, or one from the list of games.
class FoldersScreen : public CheatRowsScreen
{
public:
    explicit FoldersScreen(const CheatRom& rom) : CheatRowsScreen(rom.Name), Rom(rom), GameName(rom.Name), IsGba(rom.IsGba) {}
    explicit FoldersScreen(const CheatGame& game) : CheatRowsScreen(game.Name), GameId(game.Id), GameName(game.Name), IsGba(game.IsGba) {}

    const char* Id() const override { return Rom ? "pause/cheats" : "cheats/game"; }

    void Clear(App& app) override
    {
        if (ImGui::GetFrameCount() - FocusedFrame <= 1 && FocusedRow < (int)Shown.size())
            AskDelete(app, Shown[FocusedRow]);
    }

protected:
    const char* EmptyText() const override
    {
        if (IsGba)
            return Rom ? "Import a cheat file for this game, or add a folder for your own cheats."
                : "Add a folder for your own cheats, or import a cheat file from the game's pause menu.";
        return "Could not find cheats for this game. Try importing a different cheat database.";
    }
    int RowCount() const override { return (int)Shown.size(); }
    int64_t RowId(int index) const override { return Shown[index].Id; }

    void Load(Frontend::Cheats& cheats) override
    {
        using Answer = std::pair<int64_t, std::vector<CheatFolder>>;
        AskFor<Answer>(cheats, [rom = Rom, id = GameId](CheatDb& db)
        {
            int64_t gameId = rom ? db.FindGame(*rom) : db.HasGame(id) ? id : 0;
            return Answer(gameId, db.Folders(gameId));
        }, [this](Answer answer)
        {
            GameId = answer.first;
            IsGone = !Rom && GameId == 0;
            Shown = std::move(answer.second);
        });
    }

    bool DrawActions(App& app) override
    {
        // a cheat file is for the running game
        int pressed = Rom && IsGba ? ActionButtons(app, {"Add cheat folder", "Enabled cheats", "Import cheat file"}) : ActionButtons(app, {"Add cheat folder", "Enabled cheats"});
        if (pressed == 0)
            app.Push(MakeNewFolderPanel([rom = Rom, id = GameId](CheatDb& db, const std::string& name)
            {
                return rom ? db.AddFolder(*rom, name) : db.AddFolder(id, name);
            }));
        else if (pressed == 1)
            app.Push(std::make_unique<EnabledCheatsScreen>(GameId, GameName));
        else if (pressed == 2)
            ImportGbaCheats(app, *Rom);
        return true;
    }

    void DrawRow(App& app, int index, bool isDefault) override
    {
        const CheatFolder& folder = Shown[index];
        FlatRowSpec spec;
        spec.Title = OneLine(folder.Name, NAME_BYTES);
        spec.Height = ROW_HEIGHT;
        spec.Action = CLEAR;
        RowResult row = FlatRow(app, "##folder", spec, isDefault);
        if ((row.Focused || row.ActionFocused) && !WantFocus)
        {
            FocusedRow = index;
            FocusedFrame = ImGui::GetFrameCount();
        }
        if (row.Pressed)
            app.Push(std::make_unique<FolderCheatsScreen>(GameId, GameName, IsGba, folder));
        if (row.ActionPressed)
            AskDelete(app, folder);
    }

    void DrawHints(App& app) override
    {
        bool isOnRow = ImGui::GetFrameCount() - FocusedFrame <= 1;
        FooterHints(app, {{"X|Del", "Delete", isOnRow}, {"L/R|Q/W", "Page"}, {"A|Enter", "Open"}, {"B|Esc", "Back"}}, app.Terminal().Ground);
    }

private:
    static void AskDelete(App& app, const CheatFolder& folder)
    {
        QuestionSpec question;
        question.Id = "cheats/delete-folder";
        question.Title = "Delete this folder?";
        question.Body = OneLine(folder.Name, NAME_BYTES) + ", with all cheats in it.";
        question.Yes = "Delete";
        question.No = "Cancel";
        question.IsYesDanger = true;
        question.Accept = [id = folder.Id, name = OneLine(folder.Name, TOAST_NAME_BYTES)](App& app)
        {
            App* ui = &app;
            app.GetHost().Cheats->Change([id](CheatDb& db) { return db.DeleteFolder(id); }, [ui, name](bool isOk)
            {
                ui->Toast(isOk ? "Folder \"" + name + "\" and its cheats deleted" : "Couldn't delete the folder");
            });
        };
        app.Push(MakeQuestionScreen(std::move(question)));
    }

    std::optional<CheatRom> Rom;
    int64_t GameId = 0;
    std::string GameName;
    bool IsGba = false;
    std::vector<CheatFolder> Shown;
    int FocusedFrame = -2;
};

class CheatGamesScreen : public CheatRowsScreen
{
public:
    CheatGamesScreen() : CheatRowsScreen("") {}

    const char* Id() const override { return "cheats"; }

protected:
    const char* EmptyText() const override { return "Import a cheat database first, or add your own cheats from a game's pause menu."; }
    int RowCount() const override { return (int)Shown.size(); }
    int64_t RowId(int index) const override { return Shown[index].Id; }

    void Load(Frontend::Cheats& cheats) override
    {
        AskFor<std::vector<CheatGame>>(cheats, [](CheatDb& db) { return db.Games(); }, [this](std::vector<CheatGame> found) { Shown = std::move(found); });
    }

    void DrawRow(App& app, int index, bool isDefault) override
    {
        FlatRowSpec spec;
        spec.Title = OneLine(Shown[index].Name, NAME_BYTES);
        spec.Summary = Shown[index].IsGba ? "Game Boy Advance" : "";
        spec.Height = ROW_HEIGHT;
        RowResult row = FlatRow(app, "##game", spec, isDefault);
        if (row.Focused && !WantFocus)
            FocusedRow = index;
        if (row.Pressed)
            app.Push(std::make_unique<FoldersScreen>(Shown[index]));
    }

    void DrawHints(App& app) override
    {
        FooterHints(app, {{"L/R|Q/W", "Page"}, {"A|Enter", "Open"}, {"B|Esc", "Back"}}, app.Terminal().Ground);
    }

private:
    std::vector<CheatGame> Shown;
};

}

std::string OneLine(const std::string& text, size_t maxBytes)
{
    std::string line = text.substr(0, maxBytes);
    if (text.size() > maxBytes)
    {
        while (!line.empty() && ((unsigned char)line.back() & 0xC0) == 0x80)
            line.pop_back();
        if (!line.empty())
            line.pop_back();
        line += "\xe2\x80\xa6";
    }
    for (char& c : line)
    {
        if ((unsigned char)c < 0x20 || c == 0x7F)
            c = ' ';
    }
    return line;
}

std::unique_ptr<Screen> MakeGameCheatsScreen(const CheatRom& rom)
{
    return std::make_unique<FoldersScreen>(rom);
}

std::unique_ptr<Screen> MakeCheatGamesScreen()
{
    return std::make_unique<CheatGamesScreen>();
}

}
