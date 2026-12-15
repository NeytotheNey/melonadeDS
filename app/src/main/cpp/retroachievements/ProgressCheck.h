#ifndef PROGRESSCHECK_H
#define PROGRESSCHECK_H

#include <cstddef>
#include <cstdint>

namespace MelonDSAndroid
{
namespace RetroAchievements
{

/** Whether [data] has the chunk framing rcheevos' progress reader assumes, ending in a DONE chunk whose MD5 matches; outside data goes through this first. */
bool isProgressWellFormed(const uint8_t* data, size_t size);

}
}

#endif //PROGRESSCHECK_H
