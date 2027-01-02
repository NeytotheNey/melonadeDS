// The key mapping profiles: their file, which one plays, and changes to one while another plays
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "FileUtil.h"
#include "Input.h"
#include "InputInternal.h"
#include "Test.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace
{

constexpr int BIT_A = 1 << (int)Action::A;
const std::string KEYBOARD = "keyboard";
// the pad of a button event without a controller
const std::string SCRIPT_PAD = "script";

// a profile folder of its own for each test, gone after it
struct TempProfile
{
    explicit TempProfile(const std::string& name) : Path(fs::temp_directory_path() / ("melonade-tests-input-" + name))
    {
        std::error_code error;
        RemoveTree(Path, error);
        fs::create_directories(Path, error);
    }
    ~TempProfile()
    {
        std::error_code error;
        RemoveTree(Path, error);
    }
    std::string Read(const std::string& file) const
    {
        std::ifstream in(Path / file, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    }
    void Write(const std::string& file, const std::string& text) const { std::ofstream(Path / file, std::ios::binary) << text; }

    fs::path Path;
};

Binding KeyBinding(SDL_Keycode key) { return {{{InputPart::Kind::Key, (int)key, 0}}}; }
Binding ButtonBinding(SDL_GameControllerButton button) { return {{{InputPart::Kind::Button, (int)button, 0}}}; }

void Send(Input& input, SDL_Keycode key, bool isDown)
{
    SDL_Event event {};
    event.type = isDown ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.keysym.sym = key;
    input.OnEvent(event);
}

void SendPad(Input& input, SDL_GameControllerButton button, bool isDown)
{
    SDL_Event event {};
    event.type = isDown ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
    event.cbutton.which = -1;
    event.cbutton.button = (Uint8)button;
    input.OnEvent(event);
}

// the DS buttons held while [key] alone is down
int MaskOf(Input& input, SDL_Keycode key)
{
    Send(input, key, true);
    int mask = (int)input.GameMask();
    Send(input, key, false);
    return mask;
}

const Binding& PrimaryA(const Input& input, const std::string& set, const std::string& device)
{
    return input.Mapping(set, device)->Map[(int)Action::A].Primary;
}

// a copy of Default whose A is on K
std::string AddSetWithK(Input& input)
{
    std::string id;
    (void)input.AddSet("With K", "", id);
    input.SetBinding(id, KEYBOARD, Action::A, false, KeyBinding(SDLK_k));
    return id;
}

}

TEST(InputSets, aProfileSurvivesSavingAndLoading)
{
    TempProfile profile("roundtrip");
    std::string id;
    {
        Input input;
        input.Load(profile.Path, true);
        CHECK(input.Sets().empty());
        CHECK(input.AddSet("Sp\xc3\xa9" "cial", "", id) && !id.empty());
        input.SetBinding(id, KEYBOARD, Action::A, false, KeyBinding(SDLK_k));
        // a change of a profile isn't one of Default
        CHECK(!fs::exists(profile.Path / "input.json"));
    }
    Input input;
    input.Load(profile.Path, true);
    CHECK(input.Sets().size() == 1 && input.Sets()[0].Id == id && input.Sets()[0].Name == "Sp\xc3\xa9" "cial");
    CHECK(PrimaryA(input, id, KEYBOARD) == KeyBinding(SDLK_k));
    CHECK(PrimaryA(input, "", KEYBOARD) == KeyBinding(SDLK_x));
    CHECK(input.Mapping(id, KEYBOARD)->Map[(int)Action::QuickSave].Primary == input.Mapping("", KEYBOARD)->Map[(int)Action::QuickSave].Primary);
    CHECK(!fs::exists(profile.Path / "input_profiles.json.bad"));
}

TEST(InputSets, aDamagedFileIsKeptBeforeItIsReplaced)
{
    for (const char* file : {"input_profiles.json", "input.json"})
    {
        for (const std::string& damaged : {std::string("[{\"id\": \"a\", \"na"), std::string("7"), std::string()})
        {
            TempProfile profile("damaged");
            profile.Write(file, damaged);
            Input input;
            input.Load(profile.Path, true);
            CHECK(input.Sets().empty());
            CHECK(PrimaryA(input, "", KEYBOARD) == KeyBinding(SDLK_x));
            // loading alone changes nothing
            CHECK(profile.Read(file) == damaged && !fs::exists(profile.Path / (std::string(file) + ".bad")));
            std::string id;
            CHECK(input.AddSet("New", "", id));
            CHECK(input.Save());
            CHECK(fs::exists(profile.Path / (std::string(file) + ".bad")));
            CHECK(profile.Read(std::string(file) + ".bad") == damaged);
            CHECK(profile.Read(file) != damaged);
        }
    }
}

TEST(InputSets, textAfterTheListIsKeptInACopy)
{
    for (const char* rest : {", {\"id\": \"b\", \"name\": \"Second\", \"devices\": {}}]", "x"})
    {
        TempProfile profile("rest");
        const std::string text = std::string("[{\"id\": \"a\", \"name\": \"First\", \"devices\": {}}]") + rest;
        profile.Write("input_profiles.json", text);
        Input input;
        input.Load(profile.Path, true);
        CHECK(input.Sets().size() == 1 && input.SetName("a") == "First");
        CHECK(input.RenameSet("a", "Renamed"));
        CHECK(profile.Read("input_profiles.json.bad") == text);
    }
    // a line break at the end is no damage
    TempProfile profile("linebreak");
    profile.Write("input_profiles.json", "[{\"id\": \"a\", \"name\": \"First\", \"devices\": {}}] \r\n\t");
    Input input;
    input.Load(profile.Path, true);
    CHECK(input.RenameSet("a", "Renamed"));
    CHECK(!fs::exists(profile.Path / "input_profiles.json.bad"));
}

TEST(InputSets, bindingsThatCantBeReadAreKeptInACopy)
{
    for (const char* bindings : {R"({"A": [["key:No such key"]]})", R"({"NEW_ACTION": [["key:K"]]})", R"({"A": "key:K"})", R"({"A": ["key:K"]})", "3",
             R"({"A": [["key:A", "key:B", "key:C", "key:D"]]})"})
    {
        TempProfile profile("bindings");
        const std::string text = std::string(R"({"devices": {"keyboard": {"bindings": )") + bindings + "}}}";
        profile.Write("input.json", text);
        Input input;
        input.Load(profile.Path, true);
        CHECK(input.Save());
        CHECK(profile.Read("input.json.bad") == text);
    }
    // what the app itself writes, and a file that names only some actions, are whole
    for (const char* text : {"", R"({"devices": {"keyboard": {"bindings": {"A": [["key:K"], []], "B": []}}, "pad": {}}})"})
    {
        TempProfile profile("whole");
        if (*text)
            profile.Write("input.json", text);
        for (int run = 0; run < 2; run++)
        {
            Input input;
            input.Load(profile.Path, true);
            SendPad(input, SDL_CONTROLLER_BUTTON_A, true);
            CHECK(input.Save());
        }
        CHECK(!fs::exists(profile.Path / "input.json.bad"));
    }
}

TEST(InputSets, aSaveThatFailsLeavesTheDamagedFileInPlace)
{
    TempProfile profile("failed");
    const std::string damaged = "[{\"id\": \"a\", ";
    profile.Write("input_profiles.json", damaged);
    // in the way of the file the write goes through
    fs::create_directories(profile.Path / "input_profiles.json.tmp");
    Input input;
    input.Load(profile.Path, true);
    std::string id;
    CHECK(!input.AddSet("New", "", id));
    CHECK(profile.Read("input_profiles.json") == damaged);
    CHECK(profile.Read("input_profiles.json.bad") == damaged);

    // one copy is enough for it
    std::error_code error;
    RemoveTree(profile.Path / "input_profiles.json.tmp", error);
    CHECK(input.RenameSet(id, "Renamed"));
    CHECK(profile.Read("input_profiles.json") != damaged);
    CHECK(!fs::exists(profile.Path / "input_profiles.json.bad2"));
}

TEST(InputSets, nothingIsSavedWithoutTheCopy)
{
    TempProfile profile("nocopy");
    // a folder in the file's place can't be copied as one
    fs::create_directories(profile.Path / "input_profiles.json" / "inside");
    Input input;
    input.Load(profile.Path, true);
    std::string id;
    CHECK(!input.AddSet("New", "", id) && !id.empty());
    CHECK(!input.RenameSet(id, "Renamed"));
    CHECK(fs::exists(profile.Path / "input_profiles.json" / "inside"));
    CHECK(!fs::exists(profile.Path / "input_profiles.json.bad"));
}

TEST(InputSets, anEarlierCopyIsNeverOverwritten)
{
    TempProfile profile("copies");
    for (const char* damaged : {"first", "second", "third"})
    {
        profile.Write("input_profiles.json", damaged);
        Input input;
        input.Load(profile.Path, true);
        std::string id;
        CHECK(input.AddSet("New", "", id));
    }
    CHECK(profile.Read("input_profiles.json.bad") == "first");
    CHECK(profile.Read("input_profiles.json.bad2") == "second");
    CHECK(profile.Read("input_profiles.json.bad3") == "third");
}

TEST(InputSets, theCommandLinesWordForDefaultIsNoId)
{
    TempProfile profile("default");
    const std::string text = R"([{"id": "default", "name": "Hand-written", "devices": {}}, {"id": "new", "name": "New", "devices": {}}])";
    profile.Write("input_profiles.json", text);
    Input input;
    input.Load(profile.Path, true);
    CHECK(input.Sets().size() == 1 && input.Sets()[0].Id == "new");
    CHECK(input.RenameSet("new", "Renamed"));
    CHECK(profile.Read("input_profiles.json.bad") == text);
}

TEST(InputSets, aKnownDeviceKeepsItsTypeWhenSdlDoesntKnowIt)
{
    DeviceProfile device;
    device.Name = "Old name";
    device.Type = SDL_CONTROLLER_TYPE_PS4;
    UpdateDevice(device, "New name", SDL_CONTROLLER_TYPE_UNKNOWN);
    CHECK(device.Name == "New name" && device.Type == SDL_CONTROLLER_TYPE_PS4);
    UpdateDevice(device, "", SDL_CONTROLLER_TYPE_PS5);
    CHECK(device.Name == "New name" && device.Type == SDL_CONTROLLER_TYPE_PS5);
}

TEST(InputSets, entriesThatCantBeUsedAreLeftOutAndKeptInACopy)
{
    TempProfile profile("entries");
    const std::string text = R"([null, 3, {"name": "No id", "devices": {}}, {"id": "", "name": "Empty id", "devices": {}},
        {"id": "a", "name": "First", "devices": {"keyboard": {"bindings": {"A": [["key:K"]]}}}},
        {"id": "a", "name": "Twice", "devices": {}},
        {"id": "b", "devices": {"pad": {"type": 1e300, "bindings": {"A": [["button:b", "button:b", "button:b", "button:b"]]}}, "other": 4}}])";
    profile.Write("input_profiles.json", text);
    Input input;
    input.Load(profile.Path, true);
    CHECK(input.Sets().size() == 2 && input.SetName("a") == "First" && input.SetName("b") == "Unnamed profile");
    CHECK(PrimaryA(input, "a", KEYBOARD) == KeyBinding(SDLK_k));
    CHECK(input.Mapping("b", "pad")->Type == SDL_CONTROLLER_TYPE_UNKNOWN);
    CHECK(PrimaryA(input, "b", "pad").Parts.size() == 3);
    CHECK(input.RenameSet("a", "Renamed"));
    CHECK(profile.Read("input_profiles.json.bad") == text);
}

TEST(InputSets, namesAndTheNumberOfProfilesHaveALimit)
{
    TempProfile profile("limits");
    std::string many = "[";
    for (size_t i = 0; i <= Input::MAX_SETS; i++)
        many += std::string(i ? "," : "") + "{\"id\":\"" + std::to_string(i) + "\",\"name\":\"" + std::string(500, 'n') + "\",\"devices\":{}}";
    profile.Write("input_profiles.json", many + "]");
    Input input;
    input.Load(profile.Path, true);
    CHECK(input.Sets().size() == Input::MAX_SETS);
    CHECK(input.Sets()[0].Name == std::string(Input::MAX_SET_NAME, 'n'));
    std::string id = "x";
    CHECK(!input.AddSet("One more", "", id) && id.empty());
    CHECK(input.Sets().size() == Input::MAX_SETS);
}

TEST(InputSets, theGamesProfilePlaysAndDefaultOtherwise)
{
    TempProfile profile("plays");
    Input input;
    input.Load(profile.Path, true);
    std::string id = AddSetWithK(input);
    CHECK_EQ(BIT_A, MaskOf(input, SDLK_x));
    CHECK_EQ(0, MaskOf(input, SDLK_k));
    CHECK(!input.TakesKey(SDLK_k, KMOD_NONE));

    CHECK(input.PlaySet(id));
    CHECK(!input.PlaySet(id));
    CHECK_EQ(0, MaskOf(input, SDLK_x));
    CHECK_EQ(BIT_A, MaskOf(input, SDLK_k));
    CHECK(input.TakesKey(SDLK_k, KMOD_NONE) && !input.TakesKey(SDLK_x, KMOD_NONE));

    CHECK(input.PlaySet("gone"));
    CHECK_EQ(BIT_A, MaskOf(input, SDLK_x));
    CHECK(!input.PlaySet(""));
}

TEST(InputSets, typedHotkeysFollowTheProfileThatPlays)
{
    TempProfile profile("hotkeys");
    Input input;
    input.Load(profile.Path, true);
    std::string id;
    CHECK(input.AddSet("Hotkey", "", id));
    input.SetBinding(id, KEYBOARD, Action::Screenshot, false, KeyBinding(SDLK_F4));
    std::vector<Action> fired;
    input.OnAction = [&](Action action, bool, SDL_JoystickID) { fired.push_back(action); };
    input.TypeKeyHotkeys(SDLK_F4, KMOD_NONE);
    CHECK(fired.empty());
    input.PlaySet(id);
    input.TypeKeyHotkeys(SDLK_F4, KMOD_NONE);
    input.TypeKeyHotkeys(SDLK_F12, KMOD_NONE);
    CHECK(fired == std::vector<Action>({Action::Screenshot}));
}

TEST(InputSets, aDeletedProfileFallsBackToDefault)
{
    TempProfile profile("deleted");
    Input input;
    input.Load(profile.Path, true);
    std::string id = AddSetWithK(input);
    input.PlaySet(id);
    Send(input, SDLK_k, true);
    CHECK_EQ(BIT_A, (int)input.GameMask());
    CHECK(input.RemoveSet(input.Sets()[0].Id));
    CHECK(input.Sets().empty() && input.SetName(id) == "Default");
    CHECK_EQ(0, (int)input.GameMask());
    CHECK_EQ(BIT_A, MaskOf(input, SDLK_x));
    CHECK(PrimaryA(input, id, KEYBOARD) == KeyBinding(SDLK_x));

    // a change meant for it doesn't reach Default
    input.SetBinding(id, KEYBOARD, Action::A, false, KeyBinding(SDLK_j));
    input.ResetDefaults(id, KEYBOARD);
    CHECK(PrimaryA(input, "", KEYBOARD) == KeyBinding(SDLK_x));
}

TEST(InputSets, nothingStaysHeldAcrossAChange)
{
    TempProfile profile("held");
    Input input;
    input.Load(profile.Path, true);
    std::string id = AddSetWithK(input);
    std::vector<std::pair<Action, bool>> events;
    input.OnAction = [&](Action action, bool isDown, SDL_JoystickID) { events.emplace_back(action, isDown); };
    Send(input, SDLK_x, true);
    Send(input, SDLK_TAB, true);
    events.clear();
    input.PlaySet(id);
    CHECK_EQ(0, (int)input.GameMask());
    CHECK(events == (std::vector<std::pair<Action, bool>>({{Action::A, false}, {Action::FastForwardHold, false}})));
    // the keys let go later do nothing any more
    Send(input, SDLK_x, false);
    Send(input, SDLK_TAB, false);
    CHECK(events.size() == 2);
    CHECK_EQ(BIT_A, MaskOf(input, SDLK_k));
}

TEST(InputSets, aDeviceTheProfileLacksPlaysWithDefaultUntilItsFirstChange)
{
    TempProfile profile("device");
    Input input;
    input.Load(profile.Path, true);
    std::string id;
    CHECK(input.AddSet("Before the pad", "", id));
    input.PlaySet(id);
    // the pad comes after the profile
    SendPad(input, SDL_CONTROLLER_BUTTON_A, true);
    CHECK_EQ(BIT_A, (int)input.GameMask());
    SendPad(input, SDL_CONTROLLER_BUTTON_A, false);
    CHECK(input.Sets()[0].Devices.size() == 1);
    input.SetBinding("", SCRIPT_PAD, Action::B, false, ButtonBinding(SDL_CONTROLLER_BUTTON_PADDLE1));
    // what it has already isn't a change
    input.SetLayout(id, SCRIPT_PAD, FaceLayout::Positional);
    CHECK(input.Sets()[0].Devices.size() == 1);

    input.SetBinding(id, SCRIPT_PAD, Action::A, false, ButtonBinding(SDL_CONTROLLER_BUTTON_Y));
    CHECK(input.Sets()[0].Devices.size() == 2);
    CHECK(PrimaryA(input, id, SCRIPT_PAD) == ButtonBinding(SDL_CONTROLLER_BUTTON_Y));
    CHECK(PrimaryA(input, "", SCRIPT_PAD) == ButtonBinding(SDL_CONTROLLER_BUTTON_A));
    CHECK(input.Mapping(id, SCRIPT_PAD)->Map[(int)Action::B].Primary == ButtonBinding(SDL_CONTROLLER_BUTTON_PADDLE1));
    // and from then on Default's changes stay out of it
    input.SetBinding("", SCRIPT_PAD, Action::B, false, ButtonBinding(SDL_CONTROLLER_BUTTON_B));
    CHECK(input.Mapping(id, SCRIPT_PAD)->Map[(int)Action::B].Primary == ButtonBinding(SDL_CONTROLLER_BUTTON_PADDLE1));
}

TEST(InputSets, aCaptureBindsInTheProfileThatIsEdited)
{
    TempProfile profile("capture");
    Input input;
    input.Load(profile.Path, true);
    std::string played = AddSetWithK(input), edited;
    CHECK(input.AddSet("Edited", played, edited));
    input.PlaySet(played);
    input.BeginCapture(edited, KEYBOARD, Action::A, false);
    for (Uint32 type : {SDL_KEYDOWN, SDL_KEYUP})
    {
        SDL_Event event {};
        event.type = type;
        event.key.keysym.sym = SDLK_j;
        CHECK(input.CaptureEvent(event));
    }
    CHECK(input.TakeCaptureResult() == Input::CaptureResult::Bound);
    CHECK(PrimaryA(input, edited, KEYBOARD) == KeyBinding(SDLK_j));
    CHECK(PrimaryA(input, played, KEYBOARD) == KeyBinding(SDLK_k));
    CHECK(PrimaryA(input, "", KEYBOARD) == KeyBinding(SDLK_x));
    CHECK_EQ(BIT_A, MaskOf(input, SDLK_k));
}

TEST(InputSets, aFolderThatCantBeWrittenToKeepsTheChangesForTheRun)
{
    TempProfile profile("readonly");
    // no folder can be made where a file is
    profile.Write("file", "x");
    Input input;
    input.Load(profile.Path / "file", true);
    std::string id;
    CHECK(!input.AddSet("Not stored", "", id) && !id.empty());
    input.SetBinding(id, KEYBOARD, Action::A, false, KeyBinding(SDLK_k));
    CHECK(!input.Save());
    CHECK(input.PlaySet(id));
    CHECK_EQ(BIT_A, MaskOf(input, SDLK_k));
    CHECK(!input.RenameSet(id, "Other") && input.SetName(id) == "Other");
    CHECK(!input.RemoveSet(id) && input.Sets().empty());
}
