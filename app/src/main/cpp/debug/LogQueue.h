#ifndef LOGQUEUE_H
#define LOGQUEUE_H

#include <cstdarg>
#include "MelonLog.h"

/** Lock-free ring of logcat lines from many threads, written by one writer thread; tags must be string literals. */
namespace LogQueue
{

/** Starts the writer thread once; [reportCounts] runs on it about once a second when counts are pending. */
void start(void (*reportCounts)(), bool (*hasPendingCounts)());

/** While recording, each line gets " [tid .. at ..]" appended as a suffix so scripts matching the line start keep working. */
void setStampingEnabled(bool isEnabled);

void write(int priority, const char* tag, const char* text);

void print(int priority, const char* tag, const char* format, ...) __attribute__((format(MELONADE_PRINTF_FORMAT, 3, 4)));

void vprint(int priority, const char* tag, const char* format, va_list args);

/** Wakes the writer, if it sleeps, to look at the pending counts. */
void nudge();

/** Writes everything queued to logcat from the calling thread, for stop and exit; waits up to ~10 ms for in-flight lines. */
void flush();

}

/** LOG_INFO and friends through the queue, for anything that can log every frame or second. */
#define LOG_INFO_QUEUED(tag, message, ...) ::LogQueue::print(ANDROID_LOG_INFO, tag, message, ##__VA_ARGS__)
#define LOG_WARN_QUEUED(tag, message, ...) ::LogQueue::print(ANDROID_LOG_WARN, tag, message, ##__VA_ARGS__)
#define LOG_ERROR_QUEUED(tag, message, ...) ::LogQueue::print(ANDROID_LOG_ERROR, tag, message, ##__VA_ARGS__)

#endif //LOGQUEUE_H
