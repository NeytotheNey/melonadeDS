// The sets of device mappings next to Default's (the menus call them profiles), and reading and writing the input mapping's files.
#include "Input.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "FileUtil.h"
#include "InputInternal.h"
#include "Settings.h"
#include "layout/Layouts.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

// a mapping of one device is about 5 KB, so a file past this isn't the input mapping's
constexpr uint64_t MAX_INPUT_FILE_BYTES = 32u << 20;

// [text] on one line, with at most MAX_SET_NAME letters
std::string CleanName(const std::string& text)
{
    std::string name;
    size_t letters = 0;
    for (char c : text)
    {
        bool isLetterStart = ((unsigned char)c & 0xC0) != 0x80;
        if ((isLetterStart && ++letters > Input::MAX_SET_NAME) || name.size() >= 4 * Input::MAX_SET_NAME)
            break;
        name += (unsigned char)c < 0x20 ? ' ' : c;
    }
    return name.empty() ? "Unnamed profile" : name;
}

MappingSet SetFromJson(const picojson::value& value, bool& isDamaged)
{
    MappingSet set;
    if (!value.is<picojson::object>())
        return set;
    if (value.get("id").is<std::string>())
        set.Id = value.get("id").get<std::string>();
    set.Name = CleanName(value.get("name").is<std::string>() ? value.get("name").get<std::string>() : "");
    set.Devices = DevicesFromJson(value.get("devices"), isDamaged);
    return set;
}

}

std::optional<picojson::value> ReadInputFile(const fs::path& file, bool& isDamaged)
{
    isDamaged = false;
    if (IsMissing(file))
        return std::nullopt;
    std::error_code ec;
    uint64_t size = FileSize(file, ec);
    std::ifstream in(file, std::ios::binary);
    std::string error;
    picojson::value root;
    if (ec || !in)
        error = "it can't be read";
    else if (size > MAX_INPUT_FILE_BYTES)
        error = "it's too big";
    else
    {
        std::stringstream text;
        text << in.rdbuf();
        error = in.bad() ? "it can't be read" : ParseJson(text.str(), root);
    }
    if (error.empty())
        return root;
    fprintf(stderr, "input: %s isn't used (%s)\n", PathToUtf8(file).c_str(), error.c_str());
    isDamaged = true;
    return std::nullopt;
}

bool WriteInputFile(const fs::path& file, const picojson::value& root, bool& isDamaged)
{
    if (file.empty())
        return false;
    if (isDamaged)
    {
        fs::path kept = file;
        kept += ".bad";
        std::error_code ec;
        fs::rename(file, kept, ec);
        if (ec && !IsMissing(file))
        {
            fprintf(stderr, "input: can't keep a copy of the damaged %s, so nothing is saved over it (%s)\n", PathToUtf8(file).c_str(),
                ec.message().c_str());
            return false;
        }
        isDamaged = false;
    }
    std::string text = root.serialize(true);
    if (!WriteFileAtomically(file, text.data(), text.size()))
    {
        fprintf(stderr, "input: can't write %s\n", PathToUtf8(file).c_str());
        return false;
    }
    return true;
}

void Input::LoadSets()
{
    MappingSets.clear();
    std::optional<picojson::value> root = ReadInputFile(SetsFile, AreSetsDamaged);
    if (!root)
        return;
    if (!root->is<picojson::array>())
        AreSetsDamaged = true;
    else
    {
        for (const picojson::value& item : root->get<picojson::array>())
        {
            MappingSet set = SetFromJson(item, AreSetsDamaged);
            // no game could mean this one
            if (set.Id.empty() || FindSet(set.Id) || MappingSets.size() >= MAX_SETS)
                AreSetsDamaged = true;
            else
                MappingSets.push_back(std::move(set));
        }
    }
    if (AreSetsDamaged)
        fprintf(stderr, "input: parts of %s aren't used, so the next change keeps it as a .bad file\n", PathToUtf8(SetsFile).c_str());
    printf("input: %d key mapping profiles\n", (int)MappingSets.size());
}

bool Input::SaveSets()
{
    picojson::array list;
    for (const MappingSet& set : MappingSets)
    {
        picojson::object entry;
        entry["id"] = picojson::value(set.Id);
        entry["name"] = picojson::value(set.Name);
        entry["devices"] = DevicesJson(set.Devices);
        list.emplace_back(std::move(entry));
    }
    return WriteInputFile(SetsFile, picojson::value(std::move(list)), AreSetsDamaged);
}

const MappingSet* Input::FindSet(const std::string& id) const
{
    auto found = std::find_if(MappingSets.begin(), MappingSets.end(), [&](const MappingSet& set) { return set.Id == id; });
    return found != MappingSets.end() ? &*found : nullptr;
}

std::string Input::SetName(const std::string& id) const
{
    const MappingSet* set = FindSet(id);
    return set ? set->Name : "Default";
}

bool Input::AddSet(const std::string& name, const std::string& from, std::string& id)
{
    id.clear();
    if (MappingSets.size() >= MAX_SETS)
        return false;
    const MappingSet* source = FindSet(from);
    MappingSet set {Layouts::NewId(), CleanName(name), source ? source->Devices : Profiles};
    id = set.Id;
    printf("input: new profile %s, a copy of %s\n", set.Name.c_str(), SetName(from).c_str());
    MappingSets.push_back(std::move(set));
    return SaveSets();
}

bool Input::RenameSet(const std::string& id, const std::string& name)
{
    for (MappingSet& set : MappingSets)
    {
        if (set.Id == id)
            set.Name = CleanName(name);
    }
    return SaveSets();
}

bool Input::RemoveSet(const std::string& id)
{
    // a copy, as [id] may be the removed set's own
    const std::string removed = id;
    if (PlayedSet == removed)
        PlaySet("");
    MappingSets.erase(std::remove_if(MappingSets.begin(), MappingSets.end(), [&](const MappingSet& set) { return set.Id == removed; }),
        MappingSets.end());
    return SaveSets();
}

bool Input::PlaySet(const std::string& id)
{
    std::string next = FindSet(id) ? id : std::string();
    if (next == PlayedSet)
        return false;
    ReleaseAll();
    PlayedSet = next;
    printf("input: the key mapping %s plays\n", SetName(PlayedSet).c_str());
    return true;
}

const DeviceProfile* Input::Mapping(const std::string& setId, const std::string& id) const
{
    const MappingSet* set = FindSet(setId);
    const DeviceProfile* own = set ? FindDevice(set->Devices, id) : nullptr;
    return own ? own : FindDevice(Profiles, id);
}

DeviceProfile* Input::EditMapping(const std::string& setId, const std::string& id)
{
    DeviceProfile* ofDefault = FindDevice(Profiles, id);
    if (setId.empty())
        return ofDefault;
    for (MappingSet& set : MappingSets)
    {
        if (set.Id != setId)
            continue;
        DeviceProfile* own = FindDevice(set.Devices, id);
        if (own || !ofDefault)
            return own;
        set.Devices.push_back(*ofDefault);
        return &set.Devices.back();
    }
    // (deleted since, and Default isn't changed in its place)
    return nullptr;
}

}
