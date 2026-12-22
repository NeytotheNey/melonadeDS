package me.magnum.melonds.utils

object BitmapUtils {
    /** The size a [width] x [height] picture is shown at once turned by [rotationDegrees], a multiple of 90. */
    fun displayedSize(width: Int, height: Int, rotationDegrees: Int): Pair<Int, Int> {
        return if (rotationDegrees % 180 == 0) width to height else height to width
    }

    fun calculateMinimumSampleSize(bitmapWidth: Int, bitmapHeight: Int, targetWidth: Int, targetHeight: Int): Int {
        var inSampleSize = 1
        if (bitmapHeight > targetHeight || bitmapWidth > targetWidth) {

            val halfHeight: Int = bitmapHeight / 2
            val halfWidth: Int = bitmapWidth / 2

            // Largest power-of-2 inSampleSize that keeps both sides above the requested size
            while (halfHeight / inSampleSize >= targetHeight && halfWidth / inSampleSize >= targetWidth) {
                inSampleSize *= 2
            }
        }

        return inSampleSize
    }
}