#include "GpuMemoryTracker.h"

#include <atomic>
#include <mutex>
#include <unordered_map>
#include <GLES3/gl32.h>
#include "GPU3D_Vulkan.h"
#include "GpuMemorySizes.h"
#include "MelonLog.h"

// The __real_ functions are the GL library's; every call the app's native code makes to these goes through the __wrap_ ones below
extern "C"
{
void GL_APIENTRY __real_glActiveTexture(GLenum texture);
void GL_APIENTRY __real_glBindTexture(GLenum target, GLuint texture);
void GL_APIENTRY __real_glDeleteTextures(GLsizei n, const GLuint* textures);
void GL_APIENTRY __real_glTexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void* pixels);
void GL_APIENTRY __real_glTexStorage2D(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height);
void GL_APIENTRY __real_glTexStorage3D(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth);
void GL_APIENTRY __real_glBindBuffer(GLenum target, GLuint buffer);
void GL_APIENTRY __real_glBindBufferBase(GLenum target, GLuint index, GLuint buffer);
void GL_APIENTRY __real_glBindBufferRange(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size);
void GL_APIENTRY __real_glBindVertexArray(GLuint array);
void GL_APIENTRY __real_glDeleteBuffers(GLsizei n, const GLuint* buffers);
void GL_APIENTRY __real_glBufferData(GLenum target, GLsizeiptr size, const void* data, GLenum usage);
void GL_APIENTRY __real_glBindRenderbuffer(GLenum target, GLuint renderbuffer);
void GL_APIENTRY __real_glDeleteRenderbuffers(GLsizei n, const GLuint* renderbuffers);
void GL_APIENTRY __real_glRenderbufferStorage(GLenum target, GLenum internalformat, GLsizei width, GLsizei height);
}

namespace GpuMemoryTracker
{

namespace
{

// Units past this aren't tracked, so allocations on them aren't counted
const GLuint MAX_TEXTURE_UNITS = 64;
const int TEXTURE_TARGETS = 4;
const int BUFFER_TARGETS = 12;
const int MAX_TRACKED_LEVELS = 32;
const int CUBE_FACES = 6;
// Formats missing from GpuMemorySizes are counted at this size, and the first few are logged once
const int64_t UNKNOWN_FORMAT_BYTES_PER_TEXEL = 4;
const int MAX_LOGGED_UNKNOWN_FORMATS = 8;
const size_t RESERVED_OBJECTS = 4096;

enum ObjectKind : uint64_t
{
    TEXTURE = 1,
    BUFFER = 2,
    RENDERBUFFER = 3,
};

// GL binding state is per context, and each thread has one context current, so each thread tracks its own
struct ThreadBindings
{
    GLuint activeUnit = 0;
    GLuint textures[MAX_TEXTURE_UNITS][TEXTURE_TARGETS] = {};
    GLuint buffers[BUFFER_TARGETS] = {};
    GLuint renderbuffer = 0;
};

constinit thread_local ThreadBindings bindings;

// Object sizes and their total, shared by every thread's context (they share objects); behind objectsMutex
// Allocated once and never freed, like LogQueue's statics, as GL threads can still run while Runtime.exit() runs static destructors
std::mutex& objectsMutex = *new std::mutex();
constinit std::unordered_map<uint64_t, int64_t>* objectBytes = nullptr;
constinit std::atomic<int64_t> trackedBytes = 0;
constinit std::atomic<int64_t> kotlinBytes = 0;
// The highest texture level given an image so far, so a delete knows which levels to forget
constinit std::atomic_int maxTextureLevel = 0;
std::atomic<GLenum> loggedUnknownFormats[MAX_LOGGED_UNKNOWN_FORMATS] = {};

int textureTargetIndex(GLenum target)
{
    switch (target)
    {
        case GL_TEXTURE_2D: return 0;
        case GL_TEXTURE_2D_ARRAY: return 1;
        case GL_TEXTURE_3D: return 2;
        case GL_TEXTURE_CUBE_MAP:
        case GL_TEXTURE_CUBE_MAP_POSITIVE_X:
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_X:
        case GL_TEXTURE_CUBE_MAP_POSITIVE_Y:
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_Y:
        case GL_TEXTURE_CUBE_MAP_POSITIVE_Z:
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_Z:
            return 3;
        default: return -1;
    }
}

int cubeFace(GLenum target)
{
    return target >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && target <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z ? (int) (target - GL_TEXTURE_CUBE_MAP_POSITIVE_X) : 0;
}

int bufferTargetIndex(GLenum target)
{
    switch (target)
    {
        case GL_ARRAY_BUFFER: return 0;
        case GL_ELEMENT_ARRAY_BUFFER: return 1;
        case GL_COPY_READ_BUFFER: return 2;
        case GL_COPY_WRITE_BUFFER: return 3;
        case GL_PIXEL_PACK_BUFFER: return 4;
        case GL_PIXEL_UNPACK_BUFFER: return 5;
        case GL_UNIFORM_BUFFER: return 6;
        case GL_SHADER_STORAGE_BUFFER: return 7;
        case GL_TRANSFORM_FEEDBACK_BUFFER: return 8;
        case GL_DRAW_INDIRECT_BUFFER: return 9;
        case GL_DISPATCH_INDIRECT_BUFFER: return 10;
        case GL_TEXTURE_BUFFER: return 11;
        default: return -1;
    }
}

uint64_t objectKey(ObjectKind kind, GLuint name, int part)
{
    return ((uint64_t) kind << 56) | ((uint64_t) name << 16) | (uint64_t) part;
}

/** The texture bound to [target] on this thread's active unit, or 0 if unknown. */
GLuint boundTexture(GLenum target)
{
    int targetIndex = textureTargetIndex(target);
    if (targetIndex < 0 || bindings.activeUnit >= MAX_TEXTURE_UNITS)
        return 0;
    return bindings.textures[bindings.activeUnit][targetIndex];
}

/** Records [bytes] for an object part, replacing what it had; no allocation once the part is known. */
void setObjectBytes(uint64_t key, int64_t bytes)
{
    std::lock_guard<std::mutex> lock(objectsMutex);
    if (objectBytes == nullptr)
    {
        objectBytes = new std::unordered_map<uint64_t, int64_t>();
        objectBytes->reserve(RESERVED_OBJECTS);
    }
    auto [entry, isNew] = objectBytes->try_emplace(key, bytes);
    int64_t previous = isNew ? 0 : entry->second;
    entry->second = bytes;
    trackedBytes.fetch_add(bytes - previous, std::memory_order_relaxed);
}

void forgetObjects(ObjectKind kind, GLsizei n, const GLuint* names, int parts)
{
    if (n <= 0 || names == nullptr)
        return;

    std::lock_guard<std::mutex> lock(objectsMutex);
    if (objectBytes == nullptr)
        return;
    for (GLsizei i = 0; i < n; i++)
    {
        for (int part = 0; part < parts; part++)
        {
            auto entry = objectBytes->find(objectKey(kind, names[i], part));
            if (entry != objectBytes->end())
            {
                trackedBytes.fetch_sub(entry->second, std::memory_order_relaxed);
                objectBytes->erase(entry);
            }
        }
    }
}

int64_t bytesPerTexelOrGuess(GLenum internalFormat, GLenum format, GLenum type)
{
    int64_t bytes = GpuMemorySizes::bytesPerTexel(internalFormat, format, type);
    if (bytes > 0)
        return bytes;

    for (auto& logged : loggedUnknownFormats)
    {
        GLenum seen = logged.load(std::memory_order_relaxed);
        if (seen == internalFormat)
            break;
        if (seen == 0 && logged.compare_exchange_strong(seen, internalFormat))
        {
            LOG_WARN(LOG_TAG_GL, "GPU memory: unknown internal format 0x%X (format 0x%X, type 0x%X), counted at %lld bytes per texel",
                     internalFormat, format, type, (long long) UNKNOWN_FORMAT_BYTES_PER_TEXEL);
            break;
        }
    }
    return UNKNOWN_FORMAT_BYTES_PER_TEXEL;
}

/** GL unbinds a deleted object from the current context, so this thread's bindings of [name] go back to 0 too. */
void unbind(GLuint* bound, int count, GLuint name)
{
    for (int i = 0; i < count; i++)
    {
        if (bound[i] == name)
            bound[i] = 0;
    }
}

void bindBuffer(GLenum target, GLuint buffer)
{
    int targetIndex = bufferTargetIndex(target);
    if (targetIndex >= 0)
        bindings.buffers[targetIndex] = buffer;
}

}

int64_t getTotalBytes()
{
    int64_t vulkanBytes = 0;
#ifdef VKRENDERER_ENABLED
    // The images shared with OpenGL are only in here, as they reach GL through an eglGetProcAddress pointer
    vulkanBytes = (int64_t) melonDS::VulkanRenderer::GetGpuMemoryBytes();
#endif
    return trackedBytes.load(std::memory_order_relaxed) + kotlinBytes.load(std::memory_order_relaxed) + vulkanBytes;
}

void addKotlinBytes(int64_t deltaBytes)
{
    kotlinBytes.fetch_add(deltaBytes, std::memory_order_relaxed);
}

}

using namespace GpuMemoryTracker;

extern "C"
{

void GL_APIENTRY __wrap_glActiveTexture(GLenum texture)
{
    __real_glActiveTexture(texture);
    bindings.activeUnit = texture - GL_TEXTURE0;
}

void GL_APIENTRY __wrap_glBindTexture(GLenum target, GLuint texture)
{
    __real_glBindTexture(target, texture);
    int targetIndex = textureTargetIndex(target);
    if (targetIndex >= 0 && bindings.activeUnit < MAX_TEXTURE_UNITS)
        bindings.textures[bindings.activeUnit][targetIndex] = texture;
}

void GL_APIENTRY __wrap_glDeleteTextures(GLsizei n, const GLuint* textures)
{
    forgetObjects(TEXTURE, n, textures, (maxTextureLevel.load(std::memory_order_relaxed) + 1) * CUBE_FACES);
    __real_glDeleteTextures(n, textures);
    for (GLsizei i = 0; textures != nullptr && i < n; i++)
    {
        for (auto& unit : bindings.textures)
            unbind(unit, TEXTURE_TARGETS, textures[i]);
    }
}

void GL_APIENTRY __wrap_glTexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void* pixels)
{
    __real_glTexImage2D(target, level, internalformat, width, height, border, format, type, pixels);
    GLuint texture = boundTexture(target);
    if (texture == 0 || level < 0 || level >= MAX_TRACKED_LEVELS)
        return;

    int previousMax = maxTextureLevel.load(std::memory_order_relaxed);
    while (level > previousMax && !maxTextureLevel.compare_exchange_weak(previousMax, level)) {}
    int64_t texelBytes = bytesPerTexelOrGuess((GLenum) internalformat, format, type);
    setObjectBytes(objectKey(TEXTURE, texture, level * CUBE_FACES + cubeFace(target)), GpuMemorySizes::textureBytes(texelBytes, width, height, 1, 1, false));
}

void GL_APIENTRY __wrap_glTexStorage2D(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height)
{
    __real_glTexStorage2D(target, levels, internalformat, width, height);
    GLuint texture = boundTexture(target);
    if (texture == 0)
        return;

    int64_t faces = target == GL_TEXTURE_CUBE_MAP ? CUBE_FACES : 1;
    int64_t texelBytes = bytesPerTexelOrGuess(internalformat, GL_NONE, GL_NONE);
    setObjectBytes(objectKey(TEXTURE, texture, 0), faces * GpuMemorySizes::textureBytes(texelBytes, width, height, 1, levels, false));
}

void GL_APIENTRY __wrap_glTexStorage3D(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth)
{
    __real_glTexStorage3D(target, levels, internalformat, width, height, depth);
    GLuint texture = boundTexture(target);
    if (texture == 0)
        return;

    // Array layers stay as many at every level; a 3D texture's depth halves like its width and height
    int64_t texelBytes = bytesPerTexelOrGuess(internalformat, GL_NONE, GL_NONE);
    setObjectBytes(objectKey(TEXTURE, texture, 0), GpuMemorySizes::textureBytes(texelBytes, width, height, depth, levels, target == GL_TEXTURE_3D));
}

void GL_APIENTRY __wrap_glBindBuffer(GLenum target, GLuint buffer)
{
    __real_glBindBuffer(target, buffer);
    bindBuffer(target, buffer);
}

void GL_APIENTRY __wrap_glBindBufferBase(GLenum target, GLuint index, GLuint buffer)
{
    // Also binds the target's general binding point, which glBufferData uses
    __real_glBindBufferBase(target, index, buffer);
    bindBuffer(target, buffer);
}

void GL_APIENTRY __wrap_glBindBufferRange(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size)
{
    __real_glBindBufferRange(target, index, buffer, offset, size);
    bindBuffer(target, buffer);
}

void GL_APIENTRY __wrap_glBindVertexArray(GLuint array)
{
    // The element array binding belongs to the vertex array, so it's unknown until it's bound again
    __real_glBindVertexArray(array);
    bindings.buffers[bufferTargetIndex(GL_ELEMENT_ARRAY_BUFFER)] = 0;
}

void GL_APIENTRY __wrap_glDeleteBuffers(GLsizei n, const GLuint* buffers)
{
    forgetObjects(BUFFER, n, buffers, 1);
    __real_glDeleteBuffers(n, buffers);
    for (GLsizei i = 0; buffers != nullptr && i < n; i++)
        unbind(bindings.buffers, BUFFER_TARGETS, buffers[i]);
}

void GL_APIENTRY __wrap_glBufferData(GLenum target, GLsizeiptr size, const void* data, GLenum usage)
{
    __real_glBufferData(target, size, data, usage);
    int targetIndex = bufferTargetIndex(target);
    GLuint buffer = targetIndex >= 0 ? bindings.buffers[targetIndex] : 0;
    if (buffer != 0 && size >= 0)
        setObjectBytes(objectKey(BUFFER, buffer, 0), size);
}

void GL_APIENTRY __wrap_glBindRenderbuffer(GLenum target, GLuint renderbuffer)
{
    __real_glBindRenderbuffer(target, renderbuffer);
    bindings.renderbuffer = renderbuffer;
}

void GL_APIENTRY __wrap_glDeleteRenderbuffers(GLsizei n, const GLuint* renderbuffers)
{
    forgetObjects(RENDERBUFFER, n, renderbuffers, 1);
    __real_glDeleteRenderbuffers(n, renderbuffers);
    for (GLsizei i = 0; renderbuffers != nullptr && i < n; i++)
        unbind(&bindings.renderbuffer, 1, renderbuffers[i]);
}

void GL_APIENTRY __wrap_glRenderbufferStorage(GLenum target, GLenum internalformat, GLsizei width, GLsizei height)
{
    __real_glRenderbufferStorage(target, internalformat, width, height);
    if (bindings.renderbuffer == 0)
        return;

    int64_t texelBytes = bytesPerTexelOrGuess(internalformat, GL_NONE, GL_NONE);
    setObjectBytes(objectKey(RENDERBUFFER, bindings.renderbuffer, 0), GpuMemorySizes::textureBytes(texelBytes, width, height, 1, 1, false));
}

}
