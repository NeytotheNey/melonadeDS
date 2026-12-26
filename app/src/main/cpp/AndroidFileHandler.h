#ifndef MELONDS_ANDROID_ANDROIDFILEHANDLER_H
#define MELONDS_ANDROID_ANDROIDFILEHANDLER_H

#include <stdio.h>
#include <Platform.h>

namespace MelonDSAndroid
{
    class AndroidFileHandler {
    public:
        virtual FILE* open(const char* path, melonDS::Platform::FileMode mode) = 0;
        /** Replaces a save so that a kill or a full disk leaves the old or the new one (SaveFileWriter.kt); false when it isn't written. */
        virtual bool writeSave(const char* path, const melonDS::u8* data, melonDS::u32 length) = 0;
        virtual ~AndroidFileHandler() {};
    };
}

#endif //MELONDS_ANDROID_ANDROIDFILEHANDLER_H
