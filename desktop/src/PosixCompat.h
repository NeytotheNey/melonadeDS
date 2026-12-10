// The few Microsoft C runtime functions the desktop calls, for Linux builds; on Windows this is empty
#pragma once

#ifndef _WIN32
#include <stdlib.h>
#include <strings.h>
#include <time.h>

inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int _strnicmp(const char* a, const char* b, size_t n) { return strncasecmp(a, b, n); }
inline long long _atoi64(const char* text) { return strtoll(text, nullptr, 10); }
// the Microsoft argument order and result (0 on success)
inline int localtime_s(struct tm* out, const time_t* when) { return localtime_r(when, out) ? 0 : 1; }
#endif
