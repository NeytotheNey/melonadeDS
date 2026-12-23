#ifndef THREADPLACEMENT_H
#define THREADPLACEMENT_H

/** Raises the calling thread over the app's other threads and keeps it off a phone's small cores; threads it creates later inherit both. */
void placeFrameThread();

#endif //THREADPLACEMENT_H
