// The pause menu's Multiplayer page: host a game, join one that was found or typed, and the players of a running session.
#include <algorithm>
#include <string>
#include <vector>

#include "FirmwareProfile.h"
#include "LanSession.h"
#include "Multiplayer.h"
#include "PauseMenu.h"
#include "Screens.h"
#include "Settings.h"
#include "SettingsRows.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

using Frontend::Multiplayer;
using MelonDSAndroid::LanGame;
using MelonDSAndroid::LanPlayer;
using MelonDSAndroid::LanSession;
using MelonDSAndroid::LanState;

constexpr float WIDTH = 560;
constexpr const char* ADDRESS_KEY = "desktop_multiplayer_address";
constexpr size_t ADDRESS_LENGTH = 15;

const char* ProblemText(Multiplayer::Problem problem)
{
    switch (problem)
    {
    case Multiplayer::Problem::HostFailed:
        return "Couldn't host a game. Another copy of melonadeDS or melonDS on this computer may be using UDP port 7064: close it and try again.";
    case Multiplayer::Problem::JoinFailed:
        return "Couldn't join the game. Check the IP address, that the other player hosts a game and that it isn't full. A firewall on the "
               "host's device must allow UDP ports 7063 and 7064.";
    case Multiplayer::Problem::Lost:
        return "The connection to the host was lost. The host left the game, or the network failed. If it happens again, check that a "
               "firewall on the host's device allows UDP ports 7063 and 7064.";
    case Multiplayer::Problem::None:
        break;
    }
    return "";
}

class MultiplayerScreen : public Screen
{
public:
    explicit MultiplayerScreen(App& app) : Play(*app.GetHost().Play)
    {
        Play.SetPageOpen(true);
        Address = app.GetHost().Settings->GetString(ADDRESS_KEY, "");
    }
    ~MultiplayerScreen() override { Play.SetPageOpen(false); }

    const char* Id() const override { return "pause/multiplayer"; }
    bool Overlay() const override { return true; }
    bool IsDialog() const override { return true; }
    // for the found games, the players and the end of a join
    bool IsWaiting() const override { return true; }

    void Draw(App& app) override
    {
        LanSession* session = Play.GetSession();
        if (!session)
        {
            app.Pop();
            return;
        }
        View view = Play.IsConnecting() ? View::Connecting : session->isLinked() ? View::InSession : View::Idle;
        if (view != Shown)
        {
            app.RefocusDefault();
            // looked up once, as it can only change with the network
            OwnAddress = view == View::InSession ? Frontend::OwnIpAddress() : "";
        }
        Shown = view;

        // the rows' height from the last frame (a guess on the first), the box no taller than the window
        Dialog dialog = DrawDialogBox(app, "Multiplayer", WIDTH, RowsHeight > 0 ? RowsHeight : app.Px(300), false);
        ImGui::SetCursorScreenPos(dialog.Content);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::BeginChild("##rows", ImVec2(dialog.ContentWidth, std::max(dialog.Bottom - dialog.Content.y, 1.f)), ImGuiChildFlags_NavFlattened);
        float top = ImGui::GetCursorPosY();
        IsFocusedRowThere = false;
        NewFocusedRow.clear();
        if (view == View::Connecting)
            DrawConnecting(app);
        else if (view == View::InSession)
            DrawSession(app, *session);
        else
            DrawIdle(app, *session);
        RowsHeight = ImGui::GetCursorPosY() - top;
        // the game or player that had the focus is gone
        if (!FocusedRow.empty() && !IsFocusedRowThere)
            app.RefocusDefault();
        FocusedRow = NewFocusedRow;
        ImGui::EndChild();
        ImGui::PopStyleVar();
    }

private:
    enum class View { None, Idle, Connecting, InSession };

    static std::string PlayerName(App& app) { return Frontend::ReadFirmwareProfile(*app.GetHost().Settings).Nickname; }

    // a row that can go at any time; true when chosen
    bool ListRow(App& app, const std::string& id, const FlatRowSpec& spec)
    {
        RowResult result = FlatRow(app, id.c_str(), spec);
        IsFocusedRowThere |= id == FocusedRow;
        if (result.Focused)
            NewFocusedRow = id;
        return result.Pressed;
    }

    void DrawIdle(App& app, LanSession& session)
    {
        if (Play.LastProblem() != Multiplayer::Problem::None)
            NoteText(app, ProblemText(Play.LastProblem()));
        FlatRowSpec host;
        host.Title = "Host a game";
        host.Summary = "Others on your network join you";
        if (FlatRow(app, "##host", host, true).Pressed)
            Play.Host(PlayerName(app));

        SectionLabel(app, "Games on your network");
        std::vector<LanGame> games = session.getGames();
        for (const LanGame& game : games)
        {
            FlatRowSpec row;
            row.Title = game.name;
            row.Capitals = false;
            row.Enabled = game.playerCount < game.maxPlayers;
            row.Summary = game.address + (row.Enabled ? ", players: " + std::to_string(game.playerCount) : ", full");
            if (ListRow(app, game.address, row))
                Play.Join(PlayerName(app), game.address);
        }
        if (games.empty())
            NoteText(app, Play.CanSearch() ? "Searching\xe2\x80\xa6 A game that doesn't show up can be joined by its IP address."
                                           : "The search can't start, as another program uses UDP port 7063. Join by the IP address instead.");

        SectionLabel(app, "Join by IP address");
        if (DetailRow(app, "##address", nullptr, "IP address", Address.empty() ? "The host's Multiplayer page shows it" : Address.c_str()))
            app.OpenKeyboard(&Address, "IP address", ADDRESS_LENGTH);
        FlatRowSpec join;
        join.Title = "Join";
        join.Enabled = !Address.empty();
        if (FlatRow(app, "##join", join).Pressed)
            JoinTyped(app);
        if (PanelButtons(app, {{"Close"}}) == 0)
            app.Pop();
    }

    void JoinTyped(App& app)
    {
        std::string address = Frontend::ReadIpAddress(Address);
        if (address.empty())
        {
            app.Toast("That isn't an IP address, such as 192.168.1.20");
            return;
        }
        app.GetHost().ChangeSetting(ADDRESS_KEY, picojson::value(address));
        Play.Join(PlayerName(app), address);
    }

    void DrawConnecting(App& app)
    {
        NoteText(app, "Connecting to " + Play.JoinAddress() + "\xe2\x80\xa6");
        if (PanelButtons(app, {{"Cancel", true}}) == 0)
            Play.Leave();
    }

    void DrawSession(App& app, LanSession& session)
    {
        if (session.getState() == LanState::Hosting)
            NoteText(app, OwnAddress.empty() ? "You host this game. Others find it on their Multiplayer page."
                                             : "You host this game. Others find it on their Multiplayer page, or join by your IP address: " + OwnAddress);
        SectionLabel(app, "Players");
        std::vector<LanPlayer> players = session.getPlayers();
        for (size_t i = 0; i < players.size(); i++)
        {
            const LanPlayer& player = players[i];
            FlatRowSpec row;
            row.Title = player.name.empty() ? "Player" : player.name;
            row.Capitals = false;
            row.Summary = player.isLocal ? (player.isHost ? "You, the host" : "You") : player.isHost ? "Host" : "";
            row.End = RowEnd::Value;
            row.Value = player.isConnecting ? "Connecting" : player.isLocal ? "" : std::to_string(player.pingMs) + " ms";
            (void)ListRow(app, "player " + std::to_string(i), row);
        }
        NoteText(app, "Now start the multiplayer mode in the game itself. Fast forward, rewind and loading states are off meanwhile.");
        int pressed = PanelButtons(app, {{"Leave", false, true}, {"Back to the game", true}});
        if (pressed == 0)
            Play.Leave();
        else if (pressed == 1)
            app.CloseAll();
    }

    Multiplayer& Play;
    std::string Address, OwnAddress;
    View Shown = View::None;
    // the list row that has the focus, as of the last frame and of this one
    std::string FocusedRow, NewFocusedRow;
    bool IsFocusedRowThere = false;
    float RowsHeight = 0;
};

}

std::unique_ptr<Screen> MakeMultiplayerScreen(App& app)
{
    return std::make_unique<MultiplayerScreen>(app);
}

}
