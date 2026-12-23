package me.magnum.melonds.impl.emulator

import me.magnum.melonds.domain.model.VideoRenderer
import me.magnum.melonds.domain.model.emulator.EmulatorEvent
import org.junit.Assert.assertEquals
import org.junit.Test
import java.nio.ByteBuffer

class EmulatorEventDecoderTest {

    private fun vulkanFailed(wasRunning: Int, isOpenGlUsed: Int): EmulatorEvent? {
        val data = ByteBuffer.allocate(8).putInt(wasRunning).putInt(isOpenGlUsed).apply { flip() }
        return EmulatorEventDecoder.decodeEmulatorEvent(EmulatorEventType.EventVulkanFailed, data)
    }

    @Test
    fun vulkanFailureSaysWhatDrawsNow() {
        assertEquals(EmulatorEvent.VulkanFailed(wasRunning = false, fallback = VideoRenderer.OPENGL), vulkanFailed(0, 1))
        assertEquals(EmulatorEvent.VulkanFailed(wasRunning = true, fallback = VideoRenderer.SOFTWARE), vulkanFailed(1, 0))
    }
}
