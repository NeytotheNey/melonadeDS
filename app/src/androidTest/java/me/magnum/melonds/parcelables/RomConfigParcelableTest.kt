package me.magnum.melonds.parcelables

import android.os.Parcel
import androidx.test.ext.junit.runners.AndroidJUnit4
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.domain.model.rom.config.RomModsConfig
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith

@RunWith(AndroidJUnit4::class)
class RomConfigParcelableTest {

    @Test
    fun expand_survives_the_round_trip() {
        listOf(true, false).forEach { gbaExpand ->
            // The neighbors have the other value, so a read in the wrong order fails
            val config = RomConfig(mods = RomModsConfig(wideCameraZoomOnText = !gbaExpand, gbaExpand = gbaExpand), screensSwapped = !gbaExpand)

            assertEquals(config, roundTrip(config))
        }
    }

    @Test
    fun double_arm9_clock_survives_the_round_trip() {
        listOf(true, false).forEach { doubleArm9Clock ->
            val config = RomConfig(screensSwapped = !doubleArm9Clock, doubleArm9Clock = doubleArm9Clock)

            assertEquals(config, roundTrip(config))
        }
    }

    private fun roundTrip(config: RomConfig): RomConfig {
        val parcel = Parcel.obtain()
        try {
            RomConfigParcelable(config).writeToParcel(parcel, 0)
            parcel.setDataPosition(0)
            return RomConfigParcelable.createFromParcel(parcel).romConfig
        } finally {
            parcel.recycle()
        }
    }
}
