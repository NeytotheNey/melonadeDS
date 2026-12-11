#include "Http.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

#ifndef _WIN32
#include <curl/curl.h>
#include <strings.h>

// Linux: libcurl, as WinHTTP does it on Windows. Each request runs in a multi handle of its own, so Cancel can wake its wait
// (curl_multi_wakeup) and the request fails at once, as closing a WinHTTP handle makes it
namespace Frontend::Http
{

namespace
{

// the body as it comes, up to the cap: past it the write fails (CURLE_WRITE_ERROR) and the request is TooLarge
struct BodySink
{
    Response* Out;
    size_t MaxBytes;
    bool TooLarge = false;
};

size_t WriteBody(char* data, size_t size, size_t count, void* user)
{
    BodySink* sink = (BodySink*)user;
    size_t bytes = size * count;
    if (sink->Out->Body.size() + bytes > sink->MaxBytes)
    {
        sink->TooLarge = true;
        return 0;
    }
    sink->Out->Body.insert(sink->Out->Body.end(), (uint8_t*)data, (uint8_t*)data + bytes);
    return bytes;
}

bool StartsWithNoCase(const std::string& text, const char* prefix)
{
    return strncasecmp(text.c_str(), prefix, strlen(prefix)) == 0;
}

}

Client::Client(const std::string& userAgent) : UserAgent(userAgent)
{
    // once for the process, before any request (curl_global_init isn't thread-safe on every libcurl)
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

Client::~Client()
{
    Cancel();
}

void Client::Cancel()
{
    std::lock_guard guard(Lock);
    Stopped = true;
    // each request in flight wakes from its wait, sees Stopped and fails; its owner removes it from Active and frees it
    for (void* multi : Active)
        curl_multi_wakeup((CURLM*)multi);
}

void Client::Resume()
{
    std::lock_guard guard(Lock);
    Stopped = false;
}

Response Client::Send(const Request& request)
{
    Response r;
    bool post = request.Method == "POST";
    if (!post && request.Method != "GET")
    {
        r.Err = Response::Error::BadUrl;
        return r;
    }
    if (Stopped)
    {
        r.Err = Response::Error::Cancelled;
        return r;
    }
    // http and https only, as WinHttpCrackUrl's check
    if (!StartsWithNoCase(request.Url, "http://") && !StartsWithNoCase(request.Url, "https://"))
    {
        r.Err = Response::Error::BadUrl;
        return r;
    }
    CURL* easy = curl_easy_init();
    CURLM* multi = easy ? curl_multi_init() : nullptr;
    if (!multi)
    {
        if (easy)
            curl_easy_cleanup(easy);
        r.Err = Response::Error::Network;
        return r;
    }

    BodySink sink {&r, request.MaxBytes};
    // the request's headers: a POST's Content-Type (none when it's empty, as WinHTTP sends none) and no "Expect: 100-continue" wait
    curl_slist* headers = nullptr;
    if (post)
    {
        headers = curl_slist_append(headers, request.ContentType.empty() ? "Content-Type:" : ("Content-Type: " + request.ContentType).c_str());
        headers = curl_slist_append(headers, "Expect:");
    }
    curl_easy_setopt(easy, CURLOPT_URL, request.Url.c_str());
    curl_easy_setopt(easy, CURLOPT_USERAGENT, UserAgent.c_str());
    curl_easy_setopt(easy, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L);
    if (post)
    {
        curl_easy_setopt(easy, CURLOPT_POST, 1L);
        curl_easy_setopt(easy, CURLOPT_POSTFIELDS, request.Body.data());
        curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)request.Body.size());
    }
    curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers);
    // WinHTTP's redirects: at most 10, and never from https to http
    curl_easy_setopt(easy, CURLOPT_FOLLOWLOCATION, request.FollowRedirects ? 1L : 0L);
    curl_easy_setopt(easy, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(easy, CURLOPT_REDIR_PROTOCOLS_STR, StartsWithNoCase(request.Url, "https://") ? "https" : "http,https");
    // WinHTTP's timeouts: connecting (the name lookup in it) and each wait for data take TimeoutMs (no byte for that long, in
    // whole seconds), the whole request TotalTimeoutMs
    curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT_MS, (long)request.TimeoutMs);
    curl_easy_setopt(easy, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(easy, CURLOPT_LOW_SPEED_TIME, (long)std::max(1, (request.TimeoutMs + 999) / 1000));
    curl_easy_setopt(easy, CURLOPT_TIMEOUT_MS, (long)request.TotalTimeoutMs);
    // the encodings this libcurl can decode (gzip and deflate, as WinHTTP's, and any other it has)
    curl_easy_setopt(easy, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, WriteBody);
    curl_easy_setopt(easy, CURLOPT_WRITEDATA, &sink);
    CURLcode result = CURLE_OK;
    bool done = false, cancelled = false;
    // (it fails only out of memory, and so does the request, as a network error)
    if (curl_multi_add_handle(multi, easy) != CURLM_OK)
    {
        result = CURLE_OUT_OF_MEMORY;
        done = true;
    }

    {
        std::lock_guard guard(Lock);
        if (!Stopped)
            Active.insert(multi);
    }
    while (!done)
    {
        if (Stopped)
        {
            cancelled = true;
            break;
        }
        int running = 0;
        if (curl_multi_perform(multi, &running) != CURLM_OK)
        {
            result = CURLE_FAILED_INIT;
            break;
        }
        int queued = 0;
        while (CURLMsg* msg = curl_multi_info_read(multi, &queued))
        {
            if (msg->msg == CURLMSG_DONE)
            {
                result = msg->data.result;
                done = true;
            }
        }
        if (done)
            break;
        // curl's own timers wake it sooner when they're due
        if (curl_multi_poll(multi, nullptr, 0, 1000, nullptr) != CURLM_OK)
        {
            result = CURLE_FAILED_INIT;
            break;
        }
    }
    {
        std::lock_guard guard(Lock);
        Active.erase(multi);
    }

    if (cancelled)
        r.Err = Response::Error::Cancelled;
    else if (result == CURLE_OK)
    {
        long status = 0;
        curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &status);
        r.Status = (int)status;
        char* type = nullptr;
        if (curl_easy_getinfo(easy, CURLINFO_CONTENT_TYPE, &type) == CURLE_OK && type)
            r.ContentType = type;
    }
    else
    {
        r.Err = sink.TooLarge ? Response::Error::TooLarge
            : result == CURLE_OPERATION_TIMEDOUT ? Response::Error::Timeout
            : result == CURLE_URL_MALFORMAT || result == CURLE_UNSUPPORTED_PROTOCOL ? Response::Error::BadUrl : Response::Error::Network;
        r.SystemError = (unsigned long)result;
    }
    curl_multi_remove_handle(multi, easy);
    curl_multi_cleanup(multi);
    curl_easy_cleanup(easy);
    curl_slist_free_all(headers);
    if (r.Err != Response::Error::None)
        r.Body.clear();
    return r;
}

}
#else
#include <windows.h>
#include <winhttp.h>

// newer than some MinGW headers
#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
#ifndef WINHTTP_OPTION_DECOMPRESSION
#define WINHTTP_OPTION_DECOMPRESSION 118
#define WINHTTP_DECOMPRESSION_FLAG_GZIP 0x00000001
#define WINHTTP_DECOMPRESSION_FLAG_DEFLATE 0x00000002
#endif

namespace Frontend::Http
{

namespace
{

std::wstring Widen(const std::string& text)
{
    if (text.empty())
        return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), out.data(), n);
    return out;
}

std::string Narrow(const std::wstring& text)
{
    if (text.empty())
        return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), out.data(), n, nullptr, nullptr);
    return out;
}

}

Client::Client(const std::string& userAgent)
{
    // the system's proxy settings (Windows 8.1 and up), else WinHTTP's own
    Session = WinHttpOpen(Widen(userAgent).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!Session)
        Session = WinHttpOpen(Widen(userAgent).c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!Session)
        fprintf(stderr, "http: WinHttpOpen failed (%lu)\n", GetLastError());
}

Client::~Client()
{
    Cancel();
    if (Session)
        WinHttpCloseHandle(Session);
}

void Client::Cancel()
{
    std::lock_guard guard(Lock);
    Stopped = true;
    // Closing a request handle makes the waiting call return at once, so the owner must not close it again.
    for (void* h : Active)
        WinHttpCloseHandle(h);
    Active.clear();
}

void Client::Resume()
{
    std::lock_guard guard(Lock);
    Stopped = false;
}

Response Client::Send(const Request& request)
{
    Response r;
    bool post = request.Method == "POST";
    if (!post && request.Method != "GET")
    {
        r.Err = Response::Error::BadUrl;
        return r;
    }
    if (Stopped)
    {
        r.Err = Response::Error::Cancelled;
        return r;
    }
    if (!Session)
    {
        r.Err = Response::Error::Network;
        return r;
    }

    std::wstring url = Widen(request.Url);
    URL_COMPONENTS parts {};
    parts.dwStructSize = sizeof(parts);
    wchar_t host[256], path[4096], extra[4096];
    parts.lpszHostName = host;
    parts.dwHostNameLength = 256;
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = 4096;
    parts.lpszExtraInfo = extra;
    parts.dwExtraInfoLength = 4096;
    if (url.empty() || !WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &parts)
        || (parts.nScheme != INTERNET_SCHEME_HTTP && parts.nScheme != INTERNET_SCHEME_HTTPS))
    {
        r.Err = Response::Error::BadUrl;
        return r;
    }
    bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    std::wstring object = std::wstring(path, parts.dwUrlPathLength) + std::wstring(extra, parts.dwExtraInfoLength);
    if (object.empty())
        object = L"/";

    HINTERNET connect = WinHttpConnect(Session, std::wstring(host, parts.dwHostNameLength).c_str(), parts.nPort, 0);
    if (!connect)
    {
        r.Err = Response::Error::Network;
        r.SystemError = GetLastError();
        return r;
    }
    HINTERNET req = WinHttpOpenRequest(connect, post ? L"POST" : L"GET", object.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
        secure ? WINHTTP_FLAG_SECURE : 0);
    if (!req)
    {
        r.Err = Response::Error::Network;
        r.SystemError = GetLastError();
        WinHttpCloseHandle(connect);
        return r;
    }
    {
        std::lock_guard guard(Lock);
        if (Stopped)
        {
            WinHttpCloseHandle(req);
            WinHttpCloseHandle(connect);
            r.Err = Response::Error::Cancelled;
            return r;
        }
        Active.insert(req);
    }
    int t = request.TimeoutMs;
    WinHttpSetTimeouts(req, t, t, t, t);
    if (!request.FollowRedirects)
    {
        DWORD off = WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(req, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof(off));
    }
    // (Windows 8.1 and up; an older one just gets the body as it is)
    DWORD decompress = WINHTTP_DECOMPRESSION_FLAG_GZIP | WINHTTP_DECOMPRESSION_FLAG_DEFLATE;
    WinHttpSetOption(req, WINHTTP_OPTION_DECOMPRESSION, &decompress, sizeof(decompress));

    auto fail = [&](Response::Error error)
    {
        DWORD code = GetLastError();
        r.Err = Stopped || code == ERROR_WINHTTP_OPERATION_CANCELLED ? Response::Error::Cancelled
            : code == ERROR_WINHTTP_TIMEOUT ? Response::Error::Timeout : error;
        r.SystemError = code;
    };
    // a POST's body and its Content-Type (a GET sends neither, as before)
    std::wstring headers = !post || request.ContentType.empty() ? std::wstring() : L"Content-Type: " + Widen(request.ContentType) + L"\r\n";
    void* body = post && !request.Body.empty() ? (void*)request.Body.data() : WINHTTP_NO_REQUEST_DATA;
    DWORD bodySize = post ? (DWORD)request.Body.size() : 0;
    bool ok = WinHttpSendRequest(req, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(), headers.empty() ? 0 : (DWORD)-1L,
                  body, bodySize, bodySize, 0)
        && WinHttpReceiveResponse(req, nullptr);
    if (!ok)
        fail(Response::Error::Network);
    if (ok)
    {
        DWORD status = 0, size = sizeof(status);
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                WINHTTP_NO_HEADER_INDEX))
            r.Status = (int)status;
        wchar_t type[256];
        size = sizeof(type);
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_TYPE, WINHTTP_HEADER_NAME_BY_INDEX, type, &size, WINHTTP_NO_HEADER_INDEX))
            r.ContentType = Narrow(std::wstring(type, size / sizeof(wchar_t)));
        // the body, up to the cap and the deadline
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(request.TotalTimeoutMs);
        for (;;)
        {
            if (std::chrono::steady_clock::now() > deadline)
            {
                r.Err = Response::Error::Timeout;
                break;
            }
            DWORD available = 0;
            if (!WinHttpQueryDataAvailable(req, &available))
            {
                fail(Response::Error::Network);
                break;
            }
            if (available == 0)
                break;
            if (r.Body.size() + available > request.MaxBytes)
            {
                r.Err = Response::Error::TooLarge;
                break;
            }
            size_t at = r.Body.size();
            r.Body.resize(at + available);
            DWORD read = 0;
            if (!WinHttpReadData(req, r.Body.data() + at, available, &read))
            {
                r.Body.resize(at);
                fail(Response::Error::Network);
                break;
            }
            r.Body.resize(at + read);
            if (read == 0)
                break;
        }
    }
    {
        std::lock_guard guard(Lock);
        // still ours unless Cancel closed it
        if (Active.erase(req))
            WinHttpCloseHandle(req);
        else if (r.Err == Response::Error::None)
            r.Err = Response::Error::Cancelled;
    }
    WinHttpCloseHandle(connect);
    if (r.Err != Response::Error::None)
        r.Body.clear();
    return r;
}

}
#endif

namespace Frontend::Http
{

std::string UrlEncode(const std::string& text)
{
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : text)
    {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
            out += (char)c;
        else
        {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

std::string Describe(const Response& r)
{
    char text[64];
    switch (r.Err)
    {
    case Response::Error::None: snprintf(text, sizeof(text), "HTTP %d", r.Status); break;
    case Response::Error::BadUrl: return "a bad URL";
    case Response::Error::Network: snprintf(text, sizeof(text), "network error %lu", r.SystemError); break;
    case Response::Error::Timeout: return "timed out";
    case Response::Error::Cancelled: return "cancelled";
    case Response::Error::TooLarge: return "too large";
    }
    return text;
}

}
