package me.magnum.melonds.ui.emulator.gbamascot

import android.graphics.Bitmap
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.flowOn
import me.magnum.melonds.MelonEmulator

/** What the running GBA game's companion knows now, in game pixels; no map before the first one, and a [maxHp] of 0 and no [folder] while HP, zenny and the folder are unknown. */
internal data class GbaCompanionFrame(
    val map: Bitmap?,
    val placeX: Int,
    val placeY: Int,
    val hp: Int,
    val maxHp: Int,
    val zenny: Long,
    val folder: GbaCompanionFolder?,
    val isInBattle: Boolean,
)

/** Reads the running GBA game's companion through [MelonEmulator]. */
internal object GbaCompanionSource {
    private const val ASK_INTERVAL_MS = 100L

    // The order of BattleNetworkCompanion.h, as the pictures and texts below
    private const val MAP_ID = 0
    private const val MAP_WIDTH = 1
    private const val MAP_HEIGHT = 2
    private const val PLACE_X = 3
    private const val PLACE_Y = 4
    private const val HP = 5
    private const val MAX_HP = 6
    private const val ZENNY = 7
    private const val USED_SLOTS = 8
    private const val IS_IN_BATTLE = 9
    private const val FOLDER = 10
    private const val STATUS_SIZE = FOLDER + GbaCompanionFolder.SIZE

    private const val PICTURE_MAP = 0
    private const val PICTURE_CHIP_ICON = 1
    private const val PICTURE_CHIP = 2

    private const val TEXT_NAME = 0
    private const val TEXT_DESCRIPTION = 1
    private const val TEXT_DAMAGE = 2

    /** Each change while it is collected, which is also what makes the emulator read the game; off the main thread, as the emulator's lock and the map's drawing take time. */
    fun observe(): Flow<GbaCompanionFrame> = flow {
        val status = IntArray(STATUS_SIZE)
        val folderReader = GbaCompanionFolderReader(::loadChip)
        var map: Bitmap? = null
        var mapId = 0
        while (true) {
            val isRead = MelonEmulator.askGbaCompanion(status)
            if (isRead && status[MAP_ID] != mapId) {
                drawMap(status)?.let {
                    map = it
                    mapId = status[MAP_ID]
                }
            }
            // A place on a map that isn't drawn yet has to wait for it
            if (isRead && status[MAP_ID] == mapId) {
                val folder = if (status[MAX_HP] > 0) folderReader.read(status.copyOfRange(FOLDER, STATUS_SIZE), status[USED_SLOTS]) else null
                emit(
                    GbaCompanionFrame(
                        map,
                        status[PLACE_X],
                        status[PLACE_Y],
                        status[HP],
                        status[MAX_HP],
                        status[ZENNY].toUInt().toLong(),
                        folder,
                        isInBattle = status[IS_IN_BATTLE] != 0,
                    )
                )
            }
            delay(ASK_INTERVAL_MS)
        }
    }.distinctUntilChanged().flowOn(Dispatchers.Default)

    /** Null when the game went on to another map, whose status comes next. */
    private fun drawMap(status: IntArray): Bitmap? {
        val width = status[MAP_WIDTH]
        val height = status[MAP_HEIGHT]
        val pixels = IntArray(width * height)
        if (!MelonEmulator.drawGbaCompanionPicture(PICTURE_MAP, status[MAP_ID], pixels)) {
            return null
        }
        return Bitmap.createBitmap(pixels, width, height, Bitmap.Config.ARGB_8888)
    }

    /** Null for an ID that is no chip's, or when the game has ended. */
    private fun loadChip(id: Int): GbaCompanionChip? {
        return GbaCompanionChip(
            MelonEmulator.getGbaCompanionText(TEXT_NAME, id) ?: return null,
            MelonEmulator.getGbaCompanionText(TEXT_DESCRIPTION, id) ?: return null,
            MelonEmulator.getGbaCompanionText(TEXT_DAMAGE, id) ?: return null,
            loadPicture(PICTURE_CHIP_ICON, id, GbaCompanionLayout.ICON_SIZE, GbaCompanionLayout.ICON_SIZE) ?: return null,
            loadPicture(PICTURE_CHIP, id, GbaCompanionLayout.PICTURE_WIDTH, GbaCompanionLayout.PICTURE_HEIGHT) ?: return null,
        )
    }

    private fun loadPicture(kind: Int, id: Int, width: Int, height: Int): Bitmap? {
        val pixels = IntArray(width * height)
        return if (MelonEmulator.drawGbaCompanionPicture(kind, id, pixels)) Bitmap.createBitmap(pixels, width, height, Bitmap.Config.ARGB_8888) else null
    }
}
