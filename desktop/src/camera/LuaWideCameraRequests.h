// Script requests for the WideMelon camera; the most recent asker wins per axis, and 1x holds while any script holds.
#pragma once

#include <set>
#include <utility>
#include <vector>

#include "camera/WideCamera.h"

namespace Frontend
{

class LuaWideCameraRequests
{
public:
    // what the scripts ask for now, an empty request for nothing
    WideCameraRequest Request() const;

    // returns what the scripts ask for now
    WideCameraRequest OnScriptRequest(int scriptId, const WideCameraRequest& request);
    WideCameraRequest OnScriptStopped(int scriptId);
    void OnScriptStarted(int scriptId);
    WideCameraRequest OnSessionEnded();

private:
    // ordered from oldest to most recent request, one per script
    std::vector<std::pair<int, WideCameraRequest>> Requests;
    // a request still on its way from a stopped script is ignored
    std::set<int> StoppedScripts;

    void Remove(int scriptId);
};

}
