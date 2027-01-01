package me.magnum.melonds.impl.dtos.rom

import com.google.gson.annotations.SerializedName
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.domain.model.rom.config.RomModsConfig
import me.magnum.melonds.domain.model.rom.config.RuntimeConsoleType
import me.magnum.melonds.domain.model.rom.config.RuntimeMicSource
import java.util.UUID

/** Nullable fields here and in [RomModsConfigDto] are missing in configs saved before their feature; Gson leaves them null. */
data class RomConfigDto(
    @SerializedName("runtimeConsoleType")
    val runtimeConsoleType: RuntimeConsoleType,
    @SerializedName("runtimeMicSource")
    val runtimeMicSource: RuntimeMicSource,
    @SerializedName("layoutId")
    val layoutId: String?,
    @SerializedName("gbaSlotConfig")
    val gbaSlotConfig: RomGbaSlotConfigDto,
    @SerializedName("customName")
    val customName: String? = null,
    @SerializedName("mods")
    val mods: RomModsConfigDto? = null,
    @SerializedName("screensSwapped")
    val screensSwapped: Boolean? = null,
    @SerializedName("doubleArm9Clock")
    val doubleArm9Clock: Boolean? = null,
    @SerializedName("controllerProfileId")
    val controllerProfileId: String? = null,
) {

    companion object {
        fun fromModel(romConfig: RomConfig): RomConfigDto {
            return RomConfigDto(
                romConfig.runtimeConsoleType,
                romConfig.runtimeMicSource,
                romConfig.layoutId?.toString(),
                RomGbaSlotConfigDto.fromModel(romConfig.gbaSlotConfig),
                romConfig.customName,
                RomModsConfigDto.fromModel(romConfig.mods),
                romConfig.screensSwapped,
                romConfig.doubleArm9Clock,
                romConfig.controllerProfileId?.toString(),
            )
        }
    }

    fun toModel(): RomConfig {
        return RomConfig(
            runtimeConsoleType,
            runtimeMicSource,
            layoutId?.let { UUID.fromString(it) },
            gbaSlotConfig.toModel(),
            customName = customName,
            mods = mods?.toModel() ?: RomModsConfig(),
            screensSwapped = screensSwapped == true,
            doubleArm9Clock = doubleArm9Clock == true,
            // An ID that can't be read counts as the default mapping instead of failing the whole library
            controllerProfileId = controllerProfileId?.let { runCatching { UUID.fromString(it) }.getOrNull() },
        )
    }
}