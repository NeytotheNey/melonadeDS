package me.magnum.melonds.ui.emulator.render

import android.opengl.EGL14
import android.opengl.EGLConfig
import android.opengl.EGLDisplay
import android.opengl.EGLExt
import android.opengl.EGLSurface
import android.opengl.GLES30
import android.util.Log
import android.view.Surface
import me.magnum.melonds.common.opengl.unbindTexture

class GlContext(sharedEglContext: Long? = null) {

    private val display: EGLDisplay
    private val config: EGLConfig
    private val context: Long
    private val pbufferSurface: EGLSurface
    /** The window config picked, as a GLCONFIG log line; logged by the caller once debug switches such as logaserror are read. */
    val windowConfigDescription: String

    init {
        display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY)
        if (display == EGL14.EGL_NO_DISPLAY) {
            throw GlContextException("No display")
        }

        val version = IntArray(2)
        if (!EGL14.eglInitialize(display, version, 0, version, 1)) {
            throw GlContextException("Unable to initialize EGL")
        }

        // The presenter draws with no depth or stencil test, so its window surfaces need neither buffer
        val noDepthConfig = chooseNoDepthConfig()
        val noDepthContext = noDepthConfig?.let { createContext(display.nativeHandle, it.nativeHandle, sharedEglContext ?: 0) } ?: 0L
        if (noDepthConfig != null && noDepthContext != 0L) {
            config = noDepthConfig
            context = noDepthContext
            windowConfigDescription = "GLCONFIG: window surfaces have no depth or stencil buffer"
        } else {
            // A driver that won't share with a context of another depth gets the config this context had before
            windowConfigDescription = "GLCONFIG: no context without a depth buffer (config found ${noDepthConfig != null}, EGL error " +
                "0x${Integer.toHexString(EGL14.eglGetError())}), so window surfaces have depth 24 and stencil 8"
            config = chooseDepthConfig()
            context = createContext(display.nativeHandle, config.nativeHandle, sharedEglContext ?: 0)
            if (context == 0L) {
                throw GlContextException("Failed to create context: ${EGL14.eglGetError()}")
            }
        }

        // Pbuffer so the context can be made current to free GL objects without a window surface
        val pbufferAttributess = intArrayOf(
            EGL14.EGL_WIDTH, 1,
            EGL14.EGL_HEIGHT, 1,
            EGL14.EGL_NONE,
        )
        pbufferSurface = EGL14.eglCreatePbufferSurface(display, config, pbufferAttributess, 0)
        if (pbufferSurface == EGL14.EGL_NO_SURFACE) {
            throw GlContextException("Failed to create pbuffer surface: ${EGL14.eglGetError()}")
        }
    }

    fun useWithoutSurface() {
        if (!makeCurrent(display.nativeHandle, pbufferSurface.nativeHandle, context)) {
            throw GlContextException("Failed to make current on pbuffer: ${EGL14.eglGetError()}")
        }
    }

    fun use(surface: EGLSurface) {
        if (!makeCurrent(display.nativeHandle, surface.nativeHandle, context)) {
            throw GlContextException("Failed to make current: ${EGL14.eglGetError()}")
        }
    }

    /** Lets the current window surface swap without waiting for vsync; the setting stays with that surface. */
    fun disableSwapInterval() {
        EGL14.eglSwapInterval(display, 0)
    }

    /** False if the swap failed, so the surface may not show what was drawn. */
    fun swapBuffers(surface: EGLSurface): Boolean {
        return EGL14.eglSwapBuffers(display, surface)
    }

    /** Frees the context for another thread to use, called last on a thread that ends; false if EGL failed, so it can't be used again. */
    fun release(): Boolean {
        val isUsable = makeCurrent(display.nativeHandle, pbufferSurface.nativeHandle, context)
        if (isUsable) {
            // A deleted program or frame texture keeps its memory while it is in use here
            GLES30.glUseProgram(0)
            for (unit in GLES30.GL_TEXTURE0..GLES30.GL_TEXTURE2) {
                unbindTexture(unit)
            }
        } else {
            Log.w(TAG, "Failed to make the context current to clear it: ${EGL14.eglGetError()}")
        }
        val isReleased = EGL14.eglMakeCurrent(display, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT)
        EGL14.eglReleaseThread()
        return isUsable && isReleased
    }

    fun createWindowSurface(surface: Surface): EGLSurface {
        val eglSurface = EGL14.eglCreateWindowSurface(display, config, surface, intArrayOf(EGL14.EGL_NONE), 0)
        if (eglSurface == EGL14.EGL_NO_SURFACE) {
            throw GlContextException("Failed to create window surface: ${EGL14.eglGetError()}")
        }

        return eglSurface
    }

    fun destroyWindowSurface(eglSurface: EGLSurface) {
        EGL14.eglDestroySurface(display, eglSurface)
    }

    /** An RGBA8888 config with no depth or stencil buffer for windows and pbuffers, or null if the driver has none. */
    private fun chooseNoDepthConfig(): EGLConfig? {
        val attributeList = intArrayOf(
            EGL14.EGL_RENDERABLE_TYPE, EGLExt.EGL_OPENGL_ES3_BIT_KHR,
            EGL14.EGL_SURFACE_TYPE, EGL14.EGL_WINDOW_BIT or EGL14.EGL_PBUFFER_BIT,
            EGL14.EGL_RED_SIZE, 8,
            EGL14.EGL_GREEN_SIZE, 8,
            EGL14.EGL_BLUE_SIZE, 8,
            EGL14.EGL_ALPHA_SIZE, 8,
            EGL14.EGL_DEPTH_SIZE, 0,
            EGL14.EGL_STENCIL_SIZE, 0,
            EGL14.EGL_NONE,
        )

        val configs = arrayOfNulls<EGLConfig?>(MAX_CONFIGS)
        val numConfigs = IntArray(1)
        if (!EGL14.eglChooseConfig(display, attributeList, 0, configs, 0, configs.size, numConfigs, 0)) {
            return null
        }

        // The sizes asked for are minimums, so a wider color format or a depth buffer could still come first
        return configs.take(numConfigs[0]).firstOrNull {
            it != null && getConfigAttribute(it, EGL14.EGL_RED_SIZE) == 8 && getConfigAttribute(it, EGL14.EGL_GREEN_SIZE) == 8 &&
                getConfigAttribute(it, EGL14.EGL_BLUE_SIZE) == 8 && getConfigAttribute(it, EGL14.EGL_ALPHA_SIZE) == 8 &&
                getConfigAttribute(it, EGL14.EGL_DEPTH_SIZE) == 0 && getConfigAttribute(it, EGL14.EGL_STENCIL_SIZE) == 0
        }
    }

    private fun getConfigAttribute(config: EGLConfig, attribute: Int): Int {
        val value = IntArray(1)
        return if (EGL14.eglGetConfigAttrib(display, config, attribute, value, 0)) value[0] else -1
    }

    private fun chooseDepthConfig(): EGLConfig {
        val attributeList = intArrayOf(
            EGL14.EGL_RENDERABLE_TYPE, EGLExt.EGL_OPENGL_ES3_BIT_KHR,
            EGL14.EGL_RED_SIZE, 8,
            EGL14.EGL_GREEN_SIZE, 8,
            EGL14.EGL_BLUE_SIZE, 8,
            EGL14.EGL_ALPHA_SIZE, 8,
            EGL14.EGL_DEPTH_SIZE, 24,
            EGL14.EGL_STENCIL_SIZE, 8,
            EGL14.EGL_NONE,
        )

        val eglConfig = arrayOfNulls<EGLConfig?>(1)
        val numConfigs = IntArray(1)
        if (!EGL14.eglChooseConfig(display, attributeList, 0, eglConfig, 0, 1, numConfigs, 0)) {
            throw GlContextException("Unable to choose config")
        }

        return eglConfig[0]!!
    }

    // Context work is native because an EGLContext cannot be built from a native context instance

    private external fun createContext(display: Long, config: Long, sharedGlContext: Long): Long
    private external fun makeCurrent(display: Long, surface: Long, context: Long): Boolean

    class GlContextException(message: String) : Exception(message)

    private companion object {
        const val TAG = "GlContext"
        const val MAX_CONFIGS = 32
    }
}