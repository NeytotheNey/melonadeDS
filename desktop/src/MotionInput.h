// The Motion Pak's acceleration and rotation: a controller's sensors, else the computer's own (Linux handhelds), else one lying at rest.
#pragma once

#include <memory>
#include <optional>
#include <utility>

#include "BuiltInMotion.h"
#include "MotionSample.h"

namespace Frontend
{

class Input;

class MotionInput
{
public:
    // [builtIn] null: the computer's own sensor is never read (a hidden run)
    MotionInput(Input& input, std::unique_ptr<BuiltInMotion> builtIn) : Pads(input), BuiltIn(std::move(builtIn)) {}

    // UI thread, each pass; [isWanted]: a running game has a Motion Pak, and no sensor is on or read without that. Gives the core's values.
    std::optional<MotionSample> Update(bool isWanted);

private:
    enum class Source { None, Rest, Controller, BuiltIn };

    Input& Pads;
    std::unique_ptr<BuiltInMotion> BuiltIn;
    Source Last = Source::None;
};

}
