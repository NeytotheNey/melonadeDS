package me.magnum.melonds.utils

import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.flow.MutableSharedFlow

/** Creates a [MutableSharedFlow] that holds a single value and has no initial value. */
@Suppress("FunctionName")
fun <T> SubjectSharedFlow() = MutableSharedFlow<T>(replay = 1, onBufferOverflow = BufferOverflow.DROP_OLDEST)

/** Creates a [MutableSharedFlow] that holds no value, for event flows. */
@Suppress("FunctionName")
fun <T> EventSharedFlow() = MutableSharedFlow<T>(extraBufferCapacity = 1, onBufferOverflow = BufferOverflow.DROP_OLDEST)