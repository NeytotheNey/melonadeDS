package me.magnum.melonds.parcelables

import android.os.Parcelable
import kotlinx.parcelize.Parcelize
import me.magnum.melonds.domain.model.RomInfo
import me.magnum.melonds.domain.model.rom.RomSystem

@Parcelize
class RomInfoParcelable(
    private val gameCode: String,
    private val headerChecksum: Int,
    private val gameTitle: String,
    private val gameName: String,
    private val system: RomSystem,
) : Parcelable {
    companion object {
        fun fromRomInfo(romInfo: RomInfo): RomInfoParcelable {
            return RomInfoParcelable(romInfo.gameCode, romInfo.headerChecksum.toInt(), romInfo.gameTitle, romInfo.gameName, romInfo.system)
        }
    }

    fun toRomInfo(): RomInfo {
        return RomInfo(gameCode, headerChecksum.toUInt(), gameTitle, gameName, system)
    }
}