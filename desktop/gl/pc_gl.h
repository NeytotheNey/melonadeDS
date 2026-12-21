// The core's GL header on PC (MELONDS_GL_HEADER): Android's GLES 3.2 headers with the functions loaded at run time, as Windows has no GLES library
#pragma once

#ifndef GL_GLES_PROTOTYPES
#define GL_GLES_PROTOTYPES 0
#endif
#include <GLES3/gl32.h>
#include <GLES2/gl2ext.h>

#include "pc_gl_loader.h"

// what GPU3D_ComputeStats.h looks its extension functions up with, in place of eglGetProcAddress
void* PcGl_GetProcAddress(const char* name);
#define MELONDS_GL_GET_PROC_ADDRESS PcGl_GetProcAddress
