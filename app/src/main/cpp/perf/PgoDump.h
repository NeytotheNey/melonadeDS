#ifndef PGODUMP_H
#define PGODUMP_H

#include <jni.h>

namespace PgoDump
{
    /** Picks the dump directory: pgoDumpDirectory (external files dir) or the internal files dir. */
    [[gnu::noinline]] void onSetup(JNIEnv* env, jobject emulatorConfiguration);

    /** On the emulator thread when it pauses, between frames. */
    [[gnu::noinline]] void onPause();

    /** After the emulator thread has ended. */
    [[gnu::noinline]] void onStop();
}

#endif //PGODUMP_H
