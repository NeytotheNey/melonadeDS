#ifndef RENDERER_H
#define RENDERER_H

namespace MelonDSAndroid
{

enum class Renderer {
    Software = 0,
    OpenGl = 1,
    Compute = 2,
    // 3 is the setting's SporkGL, a mode of Compute
    // Falls back to OpenGL when it fails (MelonInstance::noteVulkanFailure)
    Vulkan = 4
};

}

#endif //RENDERER_H
