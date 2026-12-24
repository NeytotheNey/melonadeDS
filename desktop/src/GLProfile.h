// The GL contexts the app asks for: OpenGL ES 3.2, or desktop OpenGL where Steam has to draw its overlay, which it can't over ES.
#pragma once

namespace Frontend
{

// Has SDL make ES 3.2 contexts, or desktop ones that run the same `#version 320 es` shaders.
void SetGLAttributes(bool desktop);

// Whether this driver makes such a desktop context, tried with a hidden window; logs why not.
bool CanUseDesktopGL();

}
