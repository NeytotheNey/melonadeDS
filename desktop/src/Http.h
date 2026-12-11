// Synchronous HTTP client for worker threads (WinHTTP on Windows, libcurl on Linux); it never logs URLs or bodies because they can hold keys.
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace Frontend::Http
{

struct Request
{
    std::string Url;               // UTF-8, already encoded (UrlEncode for the parts that need it)
    std::string Method = "GET";    // "GET" or "POST"
    std::string Body;              // sent as it is (a POST's form fields); empty for a GET
    std::string ContentType;       // the body's Content-Type header ("application/x-www-form-urlencoded"); none when empty
    bool FollowRedirects = true;   // false: a 3xx comes back as it is (the RetroAchievements Web API, whose URLs hold the key)
    size_t MaxBytes = 16u << 20;   // a longer body fails with TooLarge
    int TimeoutMs = 20000;         // connecting, sending and each wait for data
    int TotalTimeoutMs = 120000;   // the whole request, so a server sending a byte at a time can't hold it for ever
};

struct Response
{
    enum class Error { None, BadUrl, Network, Timeout, Cancelled, TooLarge };
    Error Err = Error::None;
    int Status = 0;                // the HTTP status, 0 without a response
    std::string ContentType;       // as sent ("image/png", "text/html; charset=utf-8")
    std::vector<uint8_t> Body;
    unsigned long SystemError = 0; // the WinHTTP error (Linux: the CURLcode) behind Network or Timeout, for the log
    bool Ok() const { return Err == Error::None && Status == 200; }
    std::string BodyText() const { return std::string(Body.begin(), Body.end()); }
};

class Client
{
public:
    explicit Client(const std::string& userAgent);
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    // [request] as its Method says (Get() is the same, for the callers that only ever GET)
    Response Send(const Request& request);
    Response Get(const Request& request) { return Send(request); }

    // Every request in flight fails at once with Cancelled (their handles closed), and so does every later one until Resume
    void Cancel();
    void Resume();
    bool Cancelled() const { return Stopped.load(); }

private:
#ifdef _WIN32
    void* Session = nullptr; // HINTERNET
#else
    std::string UserAgent;
#endif
    std::atomic<bool> Stopped = false;
    std::mutex Lock;
    std::set<void*> Active;  // the requests in flight (HINTERNET, which Cancel closes; Linux: CURLM, which Cancel wakes)
};

// Percent-encodes [text] for a path segment or query value.
std::string UrlEncode(const std::string& text);
// "Network error 12007", "Timed out", "HTTP 404", ... for the log (never the URL)
std::string Describe(const Response& response);

}
