package me.magnum.melonds.ui.emulator.companion

import android.graphics.Bitmap

/** The running game's map and where the top left corner of its screen is on it, in game pixels; no [bitmap] before the first map. */
internal data class CompanionMap(val bitmap: Bitmap?, val placeX: Int, val placeY: Int)

/** Draws a map of the running game when it is a new one and keeps it. */
internal class MapReader(private val pictureKind: Int) {
    private var bitmap: Bitmap? = null
    private var mapId = 0

    /** Null when the game went on to another map before this one was drawn, as the place has to wait for its map. */
    fun read(newMapId: Int, width: Int, height: Int, placeX: Int, placeY: Int): CompanionMap? {
        if (newMapId != mapId) {
            bitmap = loadCompanionPicture(pictureKind, newMapId, width, height) ?: return null
            mapId = newMapId
        }
        return CompanionMap(bitmap, placeX, placeY)
    }
}
