package me.magnum.melonds.ui.romdetails.model

import android.net.Uri
import me.magnum.melonds.domain.model.rom.config.RuntimeConsoleType
import me.magnum.melonds.domain.model.rom.config.RuntimeMicSource
import java.util.UUID

sealed class RomConfigUpdateEvent {
    data class RuntimeConsoleUpdate(val newRuntimeConsole: RuntimeConsoleType) : RomConfigUpdateEvent()
    data class DoubleArm9ClockUpdate(val enabled: Boolean) : RomConfigUpdateEvent()
    data class RuntimeMicSourceUpdate(val newRuntimeMicSource: RuntimeMicSource) : RomConfigUpdateEvent()
    data class LayoutUpdate(val newLayoutId: UUID?) : RomConfigUpdateEvent()
    /** The game's key mapping profile, or null for the default mapping. */
    data class ControllerProfileUpdate(val newProfileId: UUID?) : RomConfigUpdateEvent()
    data class GbaSlotTypeUpdated(val type: RomGbaSlotConfigUiModel.Type) : RomConfigUpdateEvent()
    data class GbaRomPathUpdate(val gbaRomPath: Uri?) : RomConfigUpdateEvent()
    data class GbaSavePathUpdate(val gbaSavePath: Uri?) : RomConfigUpdateEvent()
    data class CustomNameUpdate(val customName: String?) : RomConfigUpdateEvent()
    /** The game's own widescreen width, or null to switch widescreen off for the game. */
    data class WideViewWidthUpdate(val newWideViewWidth: Int?) : RomConfigUpdateEvent()
    /** The game's wide layout, or null for automatic. */
    data class WideLayoutUpdate(val newWideLayoutId: UUID?) : RomConfigUpdateEvent()
    data class WideCameraUpdate(val enabled: Boolean) : RomConfigUpdateEvent()
    /** The widest the camera zooms out to, in DS pixels. */
    data class WideCameraMaxWidthUpdate(val maxWidth: Int) : RomConfigUpdateEvent()
    data class WideCameraReturnToCenterUpdate(val enabled: Boolean) : RomConfigUpdateEvent()
    data class WideCameraZoomOnTextUpdate(val enabled: Boolean) : RomConfigUpdateEvent()
    /** EXPAND for a GBA game. */
    data class GbaExpandUpdate(val enabled: Boolean) : RomConfigUpdateEvent()
    data class LuaScriptToggle(val fileName: String, val enabled: Boolean) : RomConfigUpdateEvent()
    /** Links a picked folder as the game's script folder, or unlinks it if [folderUri] is null. */
    data class LuaScriptFolderUpdate(val folderUri: Uri?) : RomConfigUpdateEvent()
    /** A new [value] for option [key] of script [fileName], as LuaScriptOption.resolve() gives it. */
    data class LuaScriptOptionUpdate(val fileName: String, val key: String, val value: String) : RomConfigUpdateEvent()
    /** Deletes what script [fileName] saved with melon.storage for this game. */
    data class LuaScriptDataClear(val fileName: String) : RomConfigUpdateEvent()
    /** The save backups list was opened, so it is read again. */
    data object SaveBackupsShown : RomConfigUpdateEvent()
    /** Restores the backup [fileName] over the game's save. */
    data class SaveBackupRestore(val fileName: String) : RomConfigUpdateEvent()
}
