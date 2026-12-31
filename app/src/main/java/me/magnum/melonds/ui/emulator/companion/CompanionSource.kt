package me.magnum.melonds.ui.emulator.companion

import android.graphics.Bitmap
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.flowOn
import me.magnum.melonds.MelonEmulator

private const val ASK_INTERVAL_MS = 100L

/** Each change while it is collected, which is also what makes the emulator read the game; off the main thread, as the emulator's lock and the pictures' drawing take time. */
internal fun <State : Any> CompanionGame<State>.observe(): Flow<State> = flow {
    val values = IntArray(valueCount)
    val reader = createReader()
    while (true) {
        if (MelonEmulator.askGbaCompanion(values)) {
            reader.read(values)?.let { emit(it) }
        }
        delay(ASK_INTERVAL_MS)
    }
}.distinctUntilChanged().flowOn(Dispatchers.Default)

/** A picture of the running game's companion; null when it has none like this, no longer has it or the game has ended. */
internal fun loadCompanionPicture(kind: Int, id: Int, width: Int, height: Int): Bitmap? {
    val pixels = IntArray(width * height)
    return if (MelonEmulator.drawGbaCompanionPicture(kind, id, pixels)) Bitmap.createBitmap(pixels, width, height, Bitmap.Config.ARGB_8888) else null
}
