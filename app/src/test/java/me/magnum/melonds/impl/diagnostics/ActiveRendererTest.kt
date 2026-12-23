package me.magnum.melonds.impl.diagnostics

import me.magnum.melonds.domain.model.VideoRenderer
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class ActiveRendererTest {

    private val startNs = 1_000_000_000L

    @Test
    fun theSettingWithoutAFailure() {
        assertEquals("VULKAN", activeRenderer("VULKAN", null, startNs))
        assertNull(activeRenderer(null, null, startNs))
    }

    @Test
    fun vulkanThatDidntStartNeverDrew() {
        val failure = VulkanFailure(wasRunning = false, fallback = VideoRenderer.OPENGL, timestampNs = startNs + 100_000_000)
        assertEquals("OPENGL (VULKAN failed)", activeRenderer("VULKAN", failure, startNs))
    }

    @Test
    fun aFailureInTheSessionKeepsVulkansPart() {
        val failure = VulkanFailure(wasRunning = true, fallback = VideoRenderer.OPENGL, timestampNs = startNs + 12_340_000_000)
        assertEquals("VULKAN until 12.34 s, then OPENGL (VULKAN failed)", activeRenderer("VULKAN", failure, startNs))
    }

    // Logging turned on after the failure
    @Test
    fun aFailureBeforeTheSessionLeavesOnlyTheFallback() {
        val failure = VulkanFailure(wasRunning = true, fallback = VideoRenderer.SOFTWARE, timestampNs = startNs - 1)
        assertEquals("SOFTWARE (VULKAN failed)", activeRenderer("VULKAN", failure, startNs))
    }

    @Test
    fun anotherRendererIgnoresAnOldFailure() {
        val failure = VulkanFailure(wasRunning = false, fallback = VideoRenderer.OPENGL, timestampNs = startNs - 1)
        assertEquals("COMPUTE", activeRenderer("COMPUTE", failure, startNs))
    }
}
