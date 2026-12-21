package me.magnum.melonds.impl.dtos.rom

import androidx.core.net.toUri
import com.google.gson.annotations.SerializedName
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import java.util.Date
import kotlin.time.Duration.Companion.milliseconds

data class RomDto(
    @SerializedName("name")
    val name: String,
    @SerializedName("developerName")
    val developerName: String,
    @SerializedName("fileName")
    val fileName: String,
    @SerializedName("uri")
    val uri: String,
    @SerializedName("parentTreeUri")
    val parentTreeUri: String?,
    @SerializedName("config")
    var config: RomConfigDto,
    @SerializedName("lastPlayed")
    var lastPlayed: Date? = null,
    @SerializedName("isDsiWareTitle")
    val isDsiWareTitle: Boolean,
    @SerializedName("retroAchievementsHash")
    val retroAchievementsHash: String,
    @SerializedName("totalPlayTime")
    val totalPlayTime: Long = 0,
    // Null in entries saved before GBA support, which are all DS ROMs
    @SerializedName("system")
    val system: RomSystem? = null,
    // Null in entries saved before the scan kept them, which the next scan then reads once
    @SerializedName("fileSize")
    val fileSize: Long? = null,
    @SerializedName("fileLastModified")
    val fileLastModified: Long? = null,
) {

    companion object {
        fun fromModel(rom: Rom): RomDto {
            return RomDto(
                rom.name,
                rom.developerName,
                rom.fileName,
                rom.uri.toString(),
                rom.parentTreeUri?.toString(),
                RomConfigDto.fromModel(rom.config),
                rom.lastPlayed,
                rom.isDsiWareTitle,
                rom.retroAchievementsHash,
                rom.totalPlayTime.inWholeMilliseconds,
                rom.system,
                rom.fileSize,
                rom.fileLastModified,
            )
        }
    }

    fun toModel(): Rom {
        return Rom(
            name,
            developerName,
            fileName,
            uri.toUri(),
            parentTreeUri?.toUri(),
            config.toModel(),
            lastPlayed,
            isDsiWareTitle,
            retroAchievementsHash,
            totalPlayTime.milliseconds,
            romSystem(),
            fileSize,
            fileLastModified,
        )
    }

    fun romSystem(): RomSystem {
        return system ?: RomSystem.DS
    }
}
