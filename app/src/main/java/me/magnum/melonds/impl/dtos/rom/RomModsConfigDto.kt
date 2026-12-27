package me.magnum.melonds.impl.dtos.rom

import androidx.core.net.toUri
import com.google.gson.annotations.SerializedName
import me.magnum.melonds.domain.model.rom.config.RomLuaScript
import me.magnum.melonds.domain.model.rom.config.RomModsConfig
import java.util.UUID

data class RomModsConfigDto(
    @SerializedName("wideViewWidth")
    val wideViewWidth: Int?,
    @SerializedName("luaScriptFolder")
    val luaScriptFolder: String?,
    @SerializedName("luaScripts")
    val luaScripts: List<LuaScriptDto?>?,
    @SerializedName("wideLayoutId")
    val wideLayoutId: String? = null,
    // Missing in configs saved before the camera, which then get its defaults
    @SerializedName("wideCamera")
    val wideCamera: Boolean? = null,
    @SerializedName("wideCameraMaxWidth")
    val wideCameraMaxWidth: Int? = null,
    @SerializedName("wideCameraReturnToCenter")
    val wideCameraReturnToCenter: Boolean? = null,
    @SerializedName("wideCameraZoom")
    val wideCameraZoom: Float? = null,
    // Missing in configs saved before it, which then get it on
    @SerializedName("wideCameraZoomOnText")
    val wideCameraZoomOnText: Boolean? = null,
    // Missing in configs saved before the global widescreen default, which then follow it when they have no width
    @SerializedName("wideOff")
    val wideOff: Boolean? = null,
    // Stored only when on
    @SerializedName("gbaExpand")
    val gbaExpand: Boolean? = null,
) {

    data class LuaScriptDto(
        @SerializedName("fileName")
        val fileName: String?,
        @SerializedName("enabled")
        val enabled: Boolean?,
        @SerializedName("options")
        val options: Map<String, String?>?,
    )

    fun toModel(): RomModsConfig {
        return RomModsConfig(
            wideViewWidth = wideViewWidth,
            luaScriptFolder = luaScriptFolder?.toUri(),
            // Gson can leave the list, an entry or its file name null, and entries without a file name are dropped
            luaScripts = luaScripts?.mapNotNull { script ->
                script?.fileName?.let { fileName ->
                    val options = script.options.orEmpty().mapNotNull { (key, value) -> value?.let { key to it } }.toMap()
                    RomLuaScript(fileName, script.enabled == true, options)
                }
            }.orEmpty(),
            // An ID that can't be read counts as automatic instead of failing the whole config
            wideLayoutId = wideLayoutId?.let { runCatching { UUID.fromString(it) }.getOrNull() },
            wideCamera = wideCamera ?: false,
            wideCameraMaxWidth = wideCameraMaxWidth,
            wideCameraReturnToCenter = wideCameraReturnToCenter ?: true,
            wideCameraZoom = wideCameraZoom,
            wideCameraZoomOnText = wideCameraZoomOnText ?: true,
            wideOff = wideOff ?: false,
            gbaExpand = gbaExpand ?: false,
        )
    }

    companion object {
        fun fromModel(romModsConfig: RomModsConfig): RomModsConfigDto {
            return RomModsConfigDto(
                wideViewWidth = romModsConfig.wideViewWidth,
                luaScriptFolder = romModsConfig.luaScriptFolder?.toString(),
                luaScripts = romModsConfig.luaScripts.map { LuaScriptDto(it.fileName, it.enabled, it.options) },
                wideLayoutId = romModsConfig.wideLayoutId?.toString(),
                wideCamera = romModsConfig.wideCamera,
                wideCameraMaxWidth = romModsConfig.wideCameraMaxWidth,
                wideCameraReturnToCenter = romModsConfig.wideCameraReturnToCenter,
                wideCameraZoom = romModsConfig.wideCameraZoom,
                wideCameraZoomOnText = romModsConfig.wideCameraZoomOnText,
                wideOff = romModsConfig.wideOff,
                gbaExpand = romModsConfig.gbaExpand.takeIf { it },
            )
        }
    }
}
