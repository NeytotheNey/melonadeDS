#ifndef THREADPLACEMENT_H
#define THREADPLACEMENT_H

#include <sys/types.h>

/** Raises the thread [tid] over the app's other threads and keeps it off a phone's small cores; threads it creates later inherit the cores, not always the priority. */
void placeFrameThread(pid_t tid);

#endif //THREADPLACEMENT_H
