// A motion sensor's reading and the Motion Pak's axes; plain values, tested alone.
#pragma once

#include <array>

namespace Frontend
{

// x, y, z in m/s2 and rad/s; gravity counts, so what lies still has 9.81 on the axis that points up
struct MotionSample
{
    std::array<float, 3> Acceleration {0, 0, 0};
    std::array<float, 3> Rotation {0, 0, 0};
    bool operator==(const MotionSample& other) const { return Acceleration == other.Acceleration && Rotation == other.Rotation; }
};

// the DS lying flat, which the core starts with too
constexpr MotionSample MOTION_AT_REST {{0, 0, 9.80665f}, {0, 0, 0}};

// SDL's controller axes (right, up out of the pad, to the player) as the DS's, the map of docs/code-notes.md
constexpr MotionSample DsMotionFromController(const MotionSample& pad)
{
    const auto& [ax, ay, az] = pad.Acceleration;
    const auto& [rx, ry, rz] = pad.Rotation;
    return {{ax, -az, ay}, {rx, -rz, ry}};
}

}
