#include "Portal.h"

#include <fcntl.h>
#include <systemd/sd-bus.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <memory>

namespace Frontend::Portal
{

namespace
{

const char* const DESTINATION = "org.freedesktop.portal.Desktop";
const char* const OBJECT_PATH = "/org/freedesktop/portal/desktop";
// each call has its own connection, so its unique name alone keeps the request path unique
const char* const HANDLE_TOKEN = "melonade";
constexpr uint64_t WAIT_STEP_USEC = 16000;
// every method call answers at once (OpenFile's Response is a signal, not a reply), and they run on the UI thread
constexpr uint64_t CALL_TIMEOUT_USEC = 3000000;
// sooner than this after the call, nobody has seen the dialog and closed it
constexpr auto MIN_DIALOG_TIME = std::chrono::seconds(1);

struct BusClose
{
    void operator()(sd_bus* bus) const { sd_bus_flush_close_unref(bus); }
};
struct MessageUnref
{
    void operator()(sd_bus_message* message) const { sd_bus_message_unref(message); }
};
struct SlotUnref
{
    void operator()(sd_bus_slot* slot) const { sd_bus_slot_unref(slot); }
};
using Bus = std::unique_ptr<sd_bus, BusClose>;
using Message = std::unique_ptr<sd_bus_message, MessageUnref>;
using Slot = std::unique_ptr<sd_bus_slot, SlotUnref>;

struct Error
{
    sd_bus_error Value = SD_BUS_ERROR_NULL;
    ~Error() { sd_bus_error_free(&Value); }
};

Bus OpenBus()
{
    sd_bus* bus = nullptr;
    int r = sd_bus_open_user(&bus);
    if (r < 0)
    {
        fprintf(stderr, "portal: no session bus (%s)\n", strerror(-r));
        return nullptr;
    }
    (void)sd_bus_set_method_call_timeout(bus, CALL_TIMEOUT_USEC); // fails only for a NULL bus
    return Bus(bus);
}

void LogFailure(const char* call, int r, const Error& error)
{
    fprintf(stderr, "portal: %s failed: %s\n", call, error.Value.message ? error.Value.message : r < 0 ? strerror(-r) : "unexpected reply");
}

// a u in a variant; Settings.Read wraps it in a second variant
bool ReadVariantUint(sd_bus_message* message, uint32_t& value)
{
    for (int depth = 0; depth < 2; depth++)
    {
        char type = 0;
        const char* contents = nullptr;
        if (sd_bus_message_peek_type(message, &type, &contents) <= 0 || type != 'v'
            || sd_bus_message_enter_container(message, 'v', contents) < 0)
            return false;
        if (strcmp(contents, "u") == 0)
            return sd_bus_message_read(message, "u", &value) > 0;
    }
    return false;
}

bool AppendFilter(sd_bus_message* message, const FileFilter& filter)
{
    if (sd_bus_message_open_container(message, 'r', "sa(us)") < 0 || sd_bus_message_append(message, "s", filter.Name.c_str()) < 0
        || sd_bus_message_open_container(message, 'a', "(us)") < 0)
        return false;
    for (const std::string& glob : filter.Globs)
    {
        if (sd_bus_message_append(message, "(us)", 0u, glob.c_str()) < 0)
            return false;
    }
    return sd_bus_message_close_container(message) >= 0 && sd_bus_message_close_container(message) >= 0;
}

bool AppendFilters(sd_bus_message* message, const std::vector<FileFilter>& filters)
{
    if (sd_bus_message_open_container(message, 'e', "sv") < 0 || sd_bus_message_append(message, "s", "filters") < 0
        || sd_bus_message_open_container(message, 'v', "a(sa(us))") < 0 || sd_bus_message_open_container(message, 'a', "(sa(us))") < 0)
        return false;
    for (const FileFilter& filter : filters)
    {
        if (!AppendFilter(message, filter))
            return false;
    }
    if (sd_bus_message_close_container(message) < 0 || sd_bus_message_close_container(message) < 0
        || sd_bus_message_close_container(message) < 0)
        return false;
    return sd_bus_message_open_container(message, 'e', "sv") >= 0 && sd_bus_message_append(message, "s", "current_filter") >= 0
        && sd_bus_message_open_container(message, 'v', "(sa(us))") >= 0 && AppendFilter(message, filters[0])
        && sd_bus_message_close_container(message) >= 0 && sd_bus_message_close_container(message) >= 0;
}

// current_folder is a byte string with its NUL
bool AppendCurrentFolder(sd_bus_message* message, const std::string& folder)
{
    return sd_bus_message_open_container(message, 'e', "sv") >= 0 && sd_bus_message_append(message, "s", "current_folder") >= 0
        && sd_bus_message_open_container(message, 'v', "ay") >= 0
        && sd_bus_message_append_array(message, 'y', folder.c_str(), folder.size() + 1) >= 0
        && sd_bus_message_close_container(message) >= 0 && sd_bus_message_close_container(message) >= 0;
}

bool AppendOpenFileArguments(sd_bus_message* message, const OpenFileOptions& options)
{
    if (sd_bus_message_append(message, "ss", options.ParentWindow.c_str(), options.Title.c_str()) < 0
        || sd_bus_message_open_container(message, 'a', "{sv}") < 0
        || sd_bus_message_append(message, "{sv}", "handle_token", "s", HANDLE_TOKEN) < 0
        || sd_bus_message_append(message, "{sv}", "directory", "b", options.Directory ? 1 : 0) < 0)
        return false;
    if (!options.Filters.empty() && !AppendFilters(message, options.Filters))
        return false;
    if (!options.CurrentFolder.empty() && !AppendCurrentFolder(message, options.CurrentFolder))
        return false;
    return sd_bus_message_close_container(message) >= 0;
}

// where the portal puts the Request: /org/freedesktop/portal/desktop/request/SENDER/TOKEN, SENDER the unique name without ':' and with '_' for '.'
std::string RequestPath(sd_bus* bus)
{
    const char* unique = nullptr;
    if (sd_bus_get_unique_name(bus, &unique) < 0 || !unique || unique[0] != ':')
        return "";
    std::string sender = unique + 1;
    for (char& c : sender)
    {
        if (c == '.')
            c = '_';
    }
    return std::string(OBJECT_PATH) + "/request/" + sender + "/" + HANDLE_TOKEN;
}

struct Response
{
    bool Done = false;
    bool HasFailed = false; // it won't come, or says that no dialog opened
    std::chrono::steady_clock::time_point Called;
    std::optional<std::string> Path;
};

// the first of the results' uris, as a path
std::optional<std::string> FirstUriPath(sd_bus_message* message)
{
    if (sd_bus_message_enter_container(message, 'a', "{sv}") < 0)
        return std::nullopt;
    while (sd_bus_message_enter_container(message, 'e', "sv") > 0)
    {
        const char* key = nullptr;
        if (sd_bus_message_read(message, "s", &key) < 0)
            return std::nullopt;
        if (strcmp(key, "uris") == 0)
        {
            const char* uri = nullptr;
            if (sd_bus_message_enter_container(message, 'v', "as") < 0 || sd_bus_message_enter_container(message, 'a', "s") < 0
                || sd_bus_message_read(message, "s", &uri) <= 0)
                return std::nullopt;
            std::string path = PathFromFileUri(uri);
            if (path.empty())
                fprintf(stderr, "portal: the file dialog gave a URI that isn't a local file: %s\n", uri);
            return path.empty() ? std::nullopt : std::optional<std::string>(path);
        }
        if (sd_bus_message_skip(message, "v") < 0 || sd_bus_message_exit_container(message) < 0)
            return std::nullopt;
    }
    return std::nullopt;
}

int OnResponse(sd_bus_message* message, void* userdata, sd_bus_error* error)
{
    Response* response = static_cast<Response*>(userdata);
    response->Done = true;
    // 0 is a pick, 1 cancelled, 2 ended another way
    uint32_t code = 2;
    if (sd_bus_message_read(message, "u", &code) > 0 && code == 0)
        response->Path = FirstUriPath(message);
    response->HasFailed = IsFailedResponse(code, std::chrono::steady_clock::now() - response->Called);
    if (response->HasFailed)
        fprintf(stderr, "portal: the file dialog didn't open (response %u)\n", code);
    return 0;
}

// the portal left the bus (it crashed or was stopped): its Response won't come
int OnOwnerChanged(sd_bus_message* message, void* userdata, sd_bus_error* error)
{
    const char* name = nullptr;
    const char* oldOwner = nullptr;
    const char* newOwner = nullptr;
    if (sd_bus_message_read(message, "sss", &name, &oldOwner, &newOwner) > 0 && newOwner[0] == '\0')
    {
        fprintf(stderr, "portal: the portal left the bus while the file dialog was open\n");
        Response* response = static_cast<Response*>(userdata);
        response->Done = response->HasFailed = true;
    }
    return 0;
}

// the Response on [path] from the portal; [slot] keeps the match
bool ListenForResponse(sd_bus* bus, const char* path, Response& response, Slot& slot)
{
    sd_bus_slot* added = nullptr;
    if (sd_bus_match_signal(bus, &added, DESTINATION, path, "org.freedesktop.portal.Request", "Response", OnResponse, &response) < 0)
        return false;
    slot.reset(added);
    return true;
}

// until the Response, the portal leaving the bus, or [keepWaiting] giving up
void WaitForResponse(sd_bus* bus, Response& response, const std::function<bool()>& keepWaiting)
{
    while (!response.Done)
    {
        int r = sd_bus_process(bus, nullptr);
        if (r < 0)
        {
            fprintf(stderr, "portal: the bus failed while the file dialog was open (%s)\n", strerror(-r));
            response.HasFailed = true;
            return;
        }
        if (r > 0)
            continue;
        if (!keepWaiting())
        {
            fprintf(stderr, "portal: stopped waiting for the file dialog (the app is quitting)\n");
            return;
        }
        (void)sd_bus_wait(bus, WAIT_STEP_USEC); // a failed wait shows as a failed process next pass
    }
}

int HexDigit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

}

std::string PathFromFileUri(const std::string& uri)
{
    const std::string scheme = "file://";
    if (uri.compare(0, scheme.size(), scheme) != 0)
        return "";
    size_t start = uri.find('/', scheme.size());
    if (start == std::string::npos)
        return "";
    std::string host = uri.substr(scheme.size(), start - scheme.size());
    if (!host.empty() && host != "localhost")
        return "";
    std::string path;
    for (size_t i = start; i < uri.size(); i++)
    {
        int high = uri[i] == '%' && i + 2 < uri.size() ? HexDigit(uri[i + 1]) : -1;
        int low = high >= 0 ? HexDigit(uri[i + 2]) : -1;
        if (low < 0)
        {
            path += uri[i];
            continue;
        }
        path += (char)(high * 16 + low);
        i += 2;
    }
    // a NUL can't be in a path
    return path.find('\0') == std::string::npos ? path : "";
}

bool IsFailedResponse(uint32_t code, std::chrono::steady_clock::duration sinceCall)
{
    return code > 1 && sinceCall < MIN_DIALOG_TIME;
}

bool OpenFile(const OpenFileOptions& options, const std::function<bool()>& keepWaiting, std::optional<std::string>& path)
{
    Bus bus = OpenBus();
    if (!bus)
        return false;
    // listen on the Request's path before the call, so a quick Response can't come before the match
    Response response;
    std::string requestPath = RequestPath(bus.get());
    Slot match, ownerMatch;
    sd_bus_slot* added = nullptr;
    if (requestPath.empty() || !ListenForResponse(bus.get(), requestPath.c_str(), response, match)
        || sd_bus_add_match(bus.get(), &added, "type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',"
               "member='NameOwnerChanged',arg0='org.freedesktop.portal.Desktop'", OnOwnerChanged, &response) < 0)
    {
        fprintf(stderr, "portal: can't listen for the file dialog's answer\n");
        return false;
    }
    ownerMatch.reset(added);

    sd_bus_message* call = nullptr;
    if (sd_bus_message_new_method_call(bus.get(), &call, DESTINATION, OBJECT_PATH, "org.freedesktop.portal.FileChooser", "OpenFile") < 0)
        return false;
    Message request(call);
    if (!AppendOpenFileArguments(call, options))
    {
        fprintf(stderr, "portal: can't build the file dialog's call\n");
        return false;
    }
    Error error;
    sd_bus_message* reply = nullptr;
    int r = sd_bus_call(bus.get(), call, 0, &error.Value, &reply);
    Message replyOwner(reply);
    response.Called = std::chrono::steady_clock::now();
    const char* handle = nullptr;
    if (r < 0 || sd_bus_message_read(reply, "o", &handle) <= 0)
    {
        LogFailure("FileChooser.OpenFile", r, error);
        return false;
    }
    // portals before 0.9 ignore handle_token and name their own path
    if (requestPath != handle && !ListenForResponse(bus.get(), handle, response, match))
        return false;
    WaitForResponse(bus.get(), response, keepWaiting);
    path = response.Path;
    return !response.HasFailed;
}

std::optional<uint32_t> ColorScheme()
{
    Bus bus = OpenBus();
    if (!bus)
        return std::nullopt;
    Error error;
    sd_bus_message* reply = nullptr;
    int r = sd_bus_call_method(bus.get(), DESTINATION, OBJECT_PATH, "org.freedesktop.portal.Settings", "ReadOne", &error.Value, &reply, "ss",
        "org.freedesktop.appearance", "color-scheme");
    if (r < 0 && sd_bus_error_has_name(&error.Value, SD_BUS_ERROR_UNKNOWN_METHOD))
    {
        // portals before 1.15 have only Read
        sd_bus_error_free(&error.Value);
        r = sd_bus_call_method(bus.get(), DESTINATION, OBJECT_PATH, "org.freedesktop.portal.Settings", "Read", &error.Value, &reply, "ss",
            "org.freedesktop.appearance", "color-scheme");
    }
    Message replyOwner(reply);
    uint32_t value = 0;
    if (r < 0 || !ReadVariantUint(reply, value))
    {
        LogFailure("Settings color-scheme", r, error);
        return std::nullopt;
    }
    return value;
}

bool TrashFile(const std::string& path)
{
    Bus bus = OpenBus();
    if (!bus)
        return false;
    // the portal trashes only a file opened for writing
    int fd = open(path.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0)
    {
        fprintf(stderr, "portal: can't open %s for the trash (%s)\n", path.c_str(), strerror(errno));
        return false;
    }
    Error error;
    sd_bus_message* reply = nullptr;
    // sd-bus sends a copy of the descriptor
    int r = sd_bus_call_method(bus.get(), DESTINATION, OBJECT_PATH, "org.freedesktop.portal.Trash", "TrashFile", &error.Value, &reply, "h", fd);
    close(fd);
    Message replyOwner(reply);
    uint32_t result = 0;
    if (r < 0 || sd_bus_message_read(reply, "u", &result) <= 0)
    {
        LogFailure("Trash.TrashFile", r, error);
        return false;
    }
    return result == 1;
}

}
