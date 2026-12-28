package me.magnum.melonds.impl.emulator

import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.os.MessageQueue
import android.os.ParcelFileDescriptor
import java.io.FileInputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.CountDownLatch

class EmulatorMessageQueue(private val eventHandler: EventHandler) {

    fun interface EventHandler {
        /** [type] is the event kind; [data] holds optional data and is valid only during the call. */
        fun onEmulatorEvent(type: EmulatorEventType, data: ByteBuffer)
    }

    companion object {
        private const val EVENT_SIZE_BYTES = 8 // 2 ints (type, data length)
        private const val DATA_SIZE_BYTES = 512 // Must match MAX_DATA_LENGTH in EmulatorMessageQueueJNI.cpp (checked in start())

        /** Initializes the native message pipe and returns its read file descriptor, or -1 on error. */
        @JvmStatic
        private external fun initMessagePipe(): Int

        @JvmStatic
        private external fun closeMessagePipe()

        /** The largest event data size the native side writes, for the check against [DATA_SIZE_BYTES]. */
        @JvmStatic
        private external fun getMaxDataSize(): Int
    }

    private val handlerThread = HandlerThread("EmulatorMessageQueue").apply { start() }
    private val handler = Handler(handlerThread.looper)

    private var messagesFileDescriptor: ParcelFileDescriptor? = null
    private var inputStream: FileInputStream? = null
    private var isRunning = false
    private val eventBuffer = ByteBuffer.allocateDirect(EVENT_SIZE_BYTES).order(ByteOrder.nativeOrder())
    private val dataBuffer = ByteBuffer.allocateDirect(DATA_SIZE_BYTES).order(ByteOrder.nativeOrder())

    /** Opens the pipe and starts reading events, blocking until open so early events aren't dropped; not from the queue's thread. */
    fun start() {
        check(getMaxDataSize() == DATA_SIZE_BYTES) { "DATA_SIZE_BYTES doesn't match EmulatorMessageQueueJNI.cpp" }
        val pipeReady = CountDownLatch(1)
        val isPosted = handler.post {
            try {
                startOnQueueThread()
            } finally {
                pipeReady.countDown()
            }
        }

        if (isPosted) {
            pipeReady.await()
        }
    }

    private fun startOnQueueThread() {
        if (isRunning) {
            return
        }

        val looper = Looper.myLooper() ?: throw IllegalStateException("Current thread does not have a Looper")

        val readPipeFd = initMessagePipe()
        if (readPipeFd < 0) {
            throw RuntimeException("Failed to initialize native pipe")
        }

        val fileDescriptor = ParcelFileDescriptor.fromFd(readPipeFd)
        if (fileDescriptor == null) {
            throw RuntimeException("Failed to create ParcelFileDescriptor")
        }

        messagesFileDescriptor = fileDescriptor
        isRunning = true
        inputStream = FileInputStream(fileDescriptor.fileDescriptor)

        looper.queue.addOnFileDescriptorEventListener(fileDescriptor.fileDescriptor, MessageQueue.OnFileDescriptorEventListener.EVENT_INPUT) { _, _ ->
            if (isRunning) {
                try {
                    readEvents()
                } catch (e: Exception) {
                    e.printStackTrace()
                }
            }

            MessageQueue.OnFileDescriptorEventListener.EVENT_INPUT
        }
    }

    /** [onStopped] runs on the queue's thread after the last event, unless the queue wasn't running. */
    fun stop(onStopped: () -> Unit = {}) {
        handler.post {
            if (!isRunning) {
                return@post
            }

            isRunning = false

            messagesFileDescriptor?.let { fd ->
                Looper.myLooper()?.queue?.removeOnFileDescriptorEventListener(fd.fileDescriptor)
                fd.close()
            }

            inputStream = null
            messagesFileDescriptor = null
            closeMessagePipe()
            onStopped()
        }
    }

    fun cleanup() {
        stop()
        handlerThread.quitSafely()
    }

    private fun readEvents() {
        val currentInputStream = inputStream ?: return

        eventBuffer.clear()
        var bytesRead = currentInputStream.channel.read(eventBuffer)
        eventBuffer.position(0)

        if (bytesRead < EVENT_SIZE_BYTES) {
            return
        }

        val type = eventBuffer.int
        val dataLength = eventBuffer.int

        if (dataLength > 0) {
            dataBuffer.position(0)
            dataBuffer.limit(dataLength)
            bytesRead = currentInputStream.channel.read(dataBuffer)
            dataBuffer.position(0)

            if (bytesRead < dataLength) {
                return
            }
        }

        EmulatorEventType.entries.firstOrNull { it.event == type }?.let {
            eventHandler.onEmulatorEvent(it, dataBuffer)
        }
    }
}