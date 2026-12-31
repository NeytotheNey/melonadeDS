package me.magnum.melonds.ui.romdetails.ui

import android.app.Activity
import android.content.Intent
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.focusable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringArrayResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.onClick
import androidx.compose.ui.semantics.role
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.common.Permission
import me.magnum.melonds.common.contracts.DirectoryPickerContract
import me.magnum.melonds.domain.model.emulator.LuaLayoutChoice
import me.magnum.melonds.domain.model.emulator.LuaScriptHeader
import me.magnum.melonds.domain.model.emulator.LuaScriptOption
import me.magnum.melonds.domain.model.emulator.sectionHeadingBefore
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.WidescreenAspect
import me.magnum.melonds.domain.model.rom.config.RomLuaScript
import me.magnum.melonds.domain.model.rom.config.RomModsConfig
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.TerminalLoading
import me.magnum.melonds.ui.common.component.LuaScriptOptionControl
import me.magnum.melonds.ui.common.component.LuaScriptOptionSectionHeading
import me.magnum.melonds.ui.common.component.dialog.ConfirmDialog
import me.magnum.melonds.ui.common.layoutDisplayName
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.preference.ActionLauncherItem
import me.magnum.melonds.ui.common.preference.SETTING_ROW_PADDING
import me.magnum.melonds.ui.common.preference.SettingGroupLabel
import me.magnum.melonds.ui.common.preference.SettingRow
import me.magnum.melonds.ui.common.preference.SingleChoiceItem
import me.magnum.melonds.ui.common.preference.SwitchItem
import me.magnum.melonds.ui.common.terminal.TERMINAL_CLEAR
import me.magnum.melonds.ui.common.terminal.TerminalBoxButton
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.layouts.LayoutSelectorActivity
import me.magnum.melonds.ui.romdetails.model.RomConfigUiModel
import me.magnum.melonds.ui.romdetails.model.RomConfigUiState
import me.magnum.melonds.ui.romdetails.model.RomConfigUpdateEvent
import me.magnum.melonds.ui.romdetails.model.RomLuaScriptsUiModel
import me.magnum.melonds.ui.romdetails.model.RomModsUiModel
import me.magnum.melonds.ui.theme.MelonTheme
import java.util.UUID

@Composable
fun RomModsUi(
    modifier: Modifier,
    contentPadding: PaddingValues,
    romConfigUiState: RomConfigUiState,
    // False for a GBA game: WideMelon is a DS renderer feature, and a GBA game has EXPAND instead
    isWidescreenShown: Boolean,
    onConfigUpdate: (RomConfigUpdateEvent) -> Unit,
) {
    when (romConfigUiState) {
        is RomConfigUiState.Loading -> TerminalLoading(modifier.padding(contentPadding).focusable())
        is RomConfigUiState.Ready -> Content(
            modifier = modifier,
            contentPadding = contentPadding,
            romConfig = romConfigUiState.romConfigUiModel,
            romMods = romConfigUiState.romModsUiModel,
            isWidescreenShown = isWidescreenShown,
            onConfigUpdate = onConfigUpdate,
        )
    }
}

@Composable
private fun Content(
    modifier: Modifier,
    contentPadding: PaddingValues,
    romConfig: RomConfigUiModel,
    romMods: RomModsUiModel,
    isWidescreenShown: Boolean,
    onConfigUpdate: (RomConfigUpdateEvent) -> Unit,
) {
    DetailsPage(modifier, contentPadding) {
        if (isWidescreenShown) {
            WidescreenSection(romConfig, romMods, onConfigUpdate)
        } else if (romMods.isExpandKnown) {
            ExpandSection(romConfig.mods, onConfigUpdate)
        }
        LuaScriptsSection(romConfig, onConfigUpdate)
    }
}

@Composable
private fun WidescreenSection(
    romConfig: RomConfigUiModel,
    romMods: RomModsUiModel,
    onConfigUpdate: (RomConfigUpdateEvent) -> Unit,
) {
    // The game's own choice, or the global default when it has none
    val wideViewWidth = romConfig.mods.getEffectiveWideViewWidth(romMods.defaultWideAspect)
    // Switching on picks the global default's ratio, or 16:9 while that is off
    val onWidth = (romMods.defaultWideAspect ?: WidescreenAspect.DEFAULT).viewWidth

    SettingGroupLabel(stringResource(id = R.string.widescreen))

    // The width is still kept, for when the renderer is switched to one that can draw it
    if (!romMods.isWidescreenSupported) {
        SectionNote(stringResource(id = R.string.widescreen_needs_hardware_renderer))
    }

    SwitchItem(
        name = stringResource(id = R.string.widescreen_enable),
        caption = stringResource(id = R.string.widescreen_description),
        isOn = wideViewWidth != null,
        onToggle = { isOn -> onConfigUpdate(RomConfigUpdateEvent.WideViewWidthUpdate(if (isOn) onWidth else null)) },
    )

    if (wideViewWidth != null) {
        val aspectOptions = stringArrayResource(id = R.array.widescreen_aspect_options)
        // A layout that was deleted or isn't marked wide anymore counts as automatic, like at launch
        val wideLayout = romMods.wideLayouts?.firstOrNull { it.id != null && it.id == romConfig.mods.wideLayoutId }
        val automaticAspect = WidescreenAspect.fromViewWidth(wideViewWidth)
        WideLayoutItem(
            romConfig = romConfig,
            wideLayouts = romMods.wideLayouts,
            wideLayout = wideLayout,
            newLayoutWideAspect = wideLayout?.commonWideAspect ?: automaticAspect,
            onConfigUpdate = onConfigUpdate,
        )

        if (wideLayout != null) {
            // Each of the layout's variants has its own ratio
            ActionLauncherItem(
                name = stringResource(id = R.string.widescreen_aspect_ratio),
                value = stringResource(id = R.string.wide_layout_aspect_ratio),
                onLaunchAction = null,
            )
        } else {
            SingleChoiceItem(
                name = stringResource(id = R.string.widescreen_aspect_ratio),
                value = aspectOptions[automaticAspect.ordinal],
                items = aspectOptions.toList(),
                selectedItemIndex = automaticAspect.ordinal,
                onItemSelected = { onConfigUpdate(RomConfigUpdateEvent.WideViewWidthUpdate(WidescreenAspect.entries[it].viewWidth)) },
            )
        }

        // The width the game is shown at: the picked layout's when all its variants share one, else the tab's own (null when it varies)
        val shownWidth = if (wideLayout != null) wideLayout.commonWideAspect?.viewWidth else wideViewWidth
        WideCameraItems(romConfig.mods, shownWidth, onConfigUpdate)
    }
}

/** EXPAND for a GBA game that it knows, with the camera options it shares with WideMelon; its widest view follows the layout. */
@Composable
private fun ExpandSection(mods: RomModsConfig, onConfigUpdate: (RomConfigUpdateEvent) -> Unit) {
    SettingGroupLabel(stringResource(id = R.string.widescreen))
    SwitchItem(
        name = stringResource(id = R.string.gba_expand),
        caption = stringResource(id = R.string.gba_expand_description),
        isOn = mods.gbaExpand,
        onToggle = { onConfigUpdate(RomConfigUpdateEvent.GbaExpandUpdate(it)) },
    )
    if (mods.gbaExpand) {
        SwitchItem(
            name = stringResource(id = R.string.wide_camera),
            caption = stringResource(id = R.string.gba_expand_camera_description),
            isOn = mods.wideCamera,
            onToggle = { onConfigUpdate(RomConfigUpdateEvent.WideCameraUpdate(it)) },
        )
        if (mods.wideCamera) {
            CameraMoveItems(mods, stringResource(id = R.string.gba_expand_camera_zoom_on_text_description), onConfigUpdate)
        }
    }
}

@Composable
private fun WideCameraItems(mods: RomModsConfig, shownWidth: Int?, onConfigUpdate: (RomConfigUpdateEvent) -> Unit) {
    SwitchItem(
        name = stringResource(id = R.string.wide_camera),
        caption = stringResource(id = R.string.wide_camera_description),
        isOn = mods.wideCamera,
        onToggle = { onConfigUpdate(RomConfigUpdateEvent.WideCameraUpdate(it)) },
    )

    if (mods.wideCamera) {
        // Only widths past the shown one zoom out at all
        val widths = RomModsConfig.WIDE_CAMERA_MAX_WIDTHS.filter { shownWidth == null || it > shownWidth }
        val widthOptions = widths.map { stringResource(id = R.string.wide_camera_width_pixels, it) }
        val maxWidth = mods.validWideCameraMaxWidth
        // A stored width that isn't one of the choices shows as it is, with nothing picked in the list
        val selectedIndex = widths.indexOf(maxWidth)
        SingleChoiceItem(
            name = stringResource(id = R.string.wide_camera_max_width),
            value = stringResource(id = R.string.wide_camera_width_pixels, maxWidth),
            items = widthOptions,
            selectedItemIndex = selectedIndex,
            onItemSelected = { onConfigUpdate(RomConfigUpdateEvent.WideCameraMaxWidthUpdate(widths[it])) },
        )
        if (shownWidth != null && maxWidth <= shownWidth) {
            SectionNote(stringResource(id = R.string.wide_camera_no_zoom_out))
        }
        CameraMoveItems(mods, stringResource(id = R.string.wide_camera_zoom_on_text_description), onConfigUpdate)
    }
}

@Composable
private fun CameraMoveItems(mods: RomModsConfig, zoomOnTextCaption: String, onConfigUpdate: (RomConfigUpdateEvent) -> Unit) {
    SwitchItem(
        name = stringResource(id = R.string.wide_camera_return_to_center),
        caption = stringResource(id = R.string.wide_camera_return_to_center_description),
        isOn = mods.wideCameraReturnToCenter,
        onToggle = { onConfigUpdate(RomConfigUpdateEvent.WideCameraReturnToCenterUpdate(it)) },
    )
    SwitchItem(
        name = stringResource(id = R.string.wide_camera_zoom_on_text),
        caption = zoomOnTextCaption,
        isOn = mods.wideCameraZoomOnText,
        onToggle = { onConfigUpdate(RomConfigUpdateEvent.WideCameraZoomOnTextUpdate(it)) },
    )
}

@Composable
private fun WideLayoutItem(
    romConfig: RomConfigUiModel,
    wideLayouts: List<LayoutConfiguration>?,
    wideLayout: LayoutConfiguration?,
    newLayoutWideAspect: WidescreenAspect,
    onConfigUpdate: (RomConfigUpdateEvent) -> Unit,
) {
    val context = LocalContext.current
    val layoutSelectorLauncher = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) { result ->
        if (result.resultCode == Activity.RESULT_OK) {
            val layoutId = result.data?.getStringExtra(LayoutSelectorActivity.KEY_SELECTED_LAYOUT_ID)?.let { UUID.fromString(it) }
            onConfigUpdate(RomConfigUpdateEvent.WideLayoutUpdate(layoutId))
        }
    }
    ActionLauncherItem(
        name = stringResource(id = R.string.wide_layout),
        value = if (wideLayout == null) stringResource(id = R.string.wide_layout_automatic) else layoutDisplayName(wideLayout.name),
        // Until the layouts are read it isn't known which one is picked
        enabled = wideLayouts != null,
        onLaunchAction = {
            // The stored pick, so that backing out keeps it
            val intent = Intent(context, LayoutSelectorActivity::class.java).apply {
                putExtra(LayoutSelectorActivity.KEY_SELECTED_LAYOUT_ID, romConfig.mods.wideLayoutId?.toString())
                putExtra(LayoutSelectorActivity.KEY_WIDE_LAYOUTS_ONLY, true)
                // New layouts made from the picker start at the game's current ratio
                putExtra(LayoutSelectorActivity.KEY_NEW_LAYOUT_WIDE_ASPECT, newLayoutWideAspect.key)
            }
            layoutSelectorLauncher.launch(intent)
        },
    )

    if (wideLayouts?.isEmpty() == true) {
        SectionNote(stringResource(id = R.string.wide_layout_none))
    }
}

@Composable
private fun LuaScriptsSection(
    romConfig: RomConfigUiModel,
    onConfigUpdate: (RomConfigUpdateEvent) -> Unit,
) {
    val luaScripts = romConfig.mods.luaScripts
    val scriptsUiModel = romConfig.luaScripts
    val areScriptsBlocked = scriptsUiModel.areScriptsBlockedByHardcore

    SettingGroupLabel(stringResource(id = R.string.lua_scripts))

    if (areScriptsBlocked) {
        SectionNote(stringResource(id = R.string.lua_scripts_off_in_hardcore))
    }

    val folderPickerLauncher = rememberLauncherForActivityResult(DirectoryPickerContract(Permission.READ)) { uri ->
        if (uri != null) {
            onConfigUpdate(RomConfigUpdateEvent.LuaScriptFolderUpdate(uri))
        }
    }
    val folderPath = scriptsUiModel.folderPath
    val (folderFocusRequester, removeFocusRequester) = remember { FocusRequester.createRefs() }
    ActionLauncherItem(
        name = stringResource(id = R.string.lua_script_folder),
        value = folderPath ?: stringResource(id = R.string.lua_script_folder_not_set),
        modifier = Modifier
            .focusRequester(folderFocusRequester)
            .focusProperties { end = if (folderPath != null) removeFocusRequester else FocusRequester.Default },
        onLaunchAction = { folderPickerLauncher.launch(romConfig.mods.luaScriptFolder) },
        valueMaxLines = 2,
        trailingContent = {
            if (folderPath != null) {
                val removeModifier = Modifier.focusRequester(removeFocusRequester).focusProperties { start = folderFocusRequester }
                RemoveBox(stringResource(id = R.string.lua_script_folder_remove), removeModifier) { onConfigUpdate(RomConfigUpdateEvent.LuaScriptFolderUpdate(null)) }
            }
        },
    )

    val folderMessage = when {
        scriptsUiModel.isFolderMissing -> R.string.lua_script_folder_not_found
        scriptsUiModel.isFolderEmpty -> R.string.lua_script_folder_empty
        else -> null
    }
    if (folderMessage != null) {
        SectionNote(stringResource(id = folderMessage))
    }

    luaScripts.forEach { script ->
        val header = scriptsUiModel.headers[script.fileName]
        SwitchItem(
            name = script.fileName,
            caption = header?.description,
            captionMaxLines = 1,
            isOn = script.enabled,
            enabled = !areScriptsBlocked,
            onToggle = { isOn -> onConfigUpdate(RomConfigUpdateEvent.LuaScriptToggle(script.fileName, isOn)) },
        )
        if (header != null && (header.options.isNotEmpty() || header.unreadableOptionCount > 0)) {
            LuaScriptOptionsSection(
                script = script,
                header = header,
                layouts = scriptsUiModel.layouts,
                onOptionChange = { key, value -> onConfigUpdate(RomConfigUpdateEvent.LuaScriptOptionUpdate(script.fileName, key, value)) },
            )
        }
        scriptsUiModel.dataSizes[script.fileName]?.let { dataSize ->
            LuaScriptDataItem(
                scriptName = script.fileName,
                dataSize = dataSize,
                onClear = { onConfigUpdate(RomConfigUpdateEvent.LuaScriptDataClear(script.fileName)) },
            )
        }
    }
}

private val OPTION_INDENT = 16.dp

/** The script's options, folded away until the player opens them. */
@Composable
private fun LuaScriptOptionsSection(
    script: RomLuaScript,
    header: LuaScriptHeader,
    layouts: List<LuaLayoutChoice>?,
    onOptionChange: (key: String, value: String) -> Unit,
) {
    var isExpanded by rememberSaveable(script.fileName) { mutableStateOf(false) }
    ExpandRow(stringResource(id = R.string.lua_script_options), isExpanded, Modifier.padding(start = OPTION_INDENT)) { isExpanded = !isExpanded }

    if (isExpanded) {
        header.options.forEachIndexed { index, option ->
            header.options.sectionHeadingBefore(index)?.let {
                LuaScriptOptionSectionHeading(title = it, modifier = Modifier.padding(start = OPTION_INDENT))
            }
            LuaScriptOptionControl(
                option = option,
                value = option.resolve(script.options[option.key]),
                onValueChange = { onOptionChange(option.key, it) },
                modifier = Modifier.padding(start = OPTION_INDENT),
                layouts = layouts,
            )
        }
        if (header.unreadableOptionCount > 0) {
            SectionNote(
                text = pluralStringResource(id = R.plurals.lua_script_options_unreadable, count = header.unreadableOptionCount, header.unreadableOptionCount),
                modifier = Modifier.padding(start = OPTION_INDENT),
            )
        }
    }
}

@Composable
private fun LuaScriptDataItem(
    scriptName: String,
    dataSize: Long,
    onClear: () -> Unit,
) {
    var isConfirmationShown by rememberSaveable(scriptName) { mutableStateOf(false) }
    // Rounded up, so a few bytes don't show as 0 KB
    val sizeInKb = (dataSize + 1023) / 1024

    ActionLauncherItem(
        name = stringResource(id = R.string.lua_script_saved_data, sizeInKb),
        value = null,
        modifier = Modifier.padding(start = OPTION_INDENT),
        onLaunchAction = { isConfirmationShown = true },
        trailingContent = {
            TerminalText(stringResource(id = R.string.lua_script_saved_data_clear).terminalCaps(), style = TerminalTheme.typography.mono13, color = TerminalTheme.colors.ink)
        },
    )

    if (isConfirmationShown) {
        ConfirmDialog(
            title = stringResource(id = R.string.lua_script_saved_data_clear_title),
            text = stringResource(id = R.string.lua_script_saved_data_clear_message, scriptName),
            confirmText = stringResource(id = R.string.lua_script_saved_data_clear),
            onConfirm = {
                isConfirmationShown = false
                onClear()
            },
            onDismiss = { isConfirmationShown = false },
        )
    }
}

/** A row that shows or hides the rows under it. */
@Composable
private fun ExpandRow(title: String, isExpanded: Boolean, modifier: Modifier, onClick: () -> Unit) {
    val colors = TerminalTheme.colors
    val focus = rememberPixelFocus()
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val active = focus.showsRing || pressed
    val press = focus.modifier.clickable(interactionSource, indication = null, role = Role.Button, onClick = onClick)
    SettingRow(title, summary = null, active, modifier.then(press)) {
        TerminalText(if (isExpanded) "-" else "+", Modifier.clearAndSetSemantics { }, TerminalTheme.typography.mono16, if (active) colors.rowDetail else colors.dim)
    }
}

@Composable
private fun RemoveBox(description: String, modifier: Modifier, onClick: () -> Unit) {
    val focus = rememberPixelFocus()
    TerminalBoxButton(
        text = TERMINAL_CLEAR,
        onClick = onClick,
        modifier = modifier.then(focus.modifier).clearAndSetSemantics {
            contentDescription = description
            role = Role.Button
            onClick {
                onClick()
                true
            }
        },
        focused = focus.showsRing,
        compact = true,
    )
}

@Composable
private fun SectionNote(text: String, modifier: Modifier = Modifier) {
    TerminalText(text, modifier.padding(horizontal = SETTING_ROW_PADDING, vertical = 6.dp), TerminalTheme.typography.mono12, TerminalTheme.colors.dim)
}

@MelonPreviewSet
@Composable
private fun PreviewRomModsUi() {
    MelonTheme {
        RomModsUi(
            modifier = Modifier.fillMaxSize(),
            contentPadding = PaddingValues(0.dp),
            romConfigUiState = RomConfigUiState.Ready(
                RomConfigUiModel(
                    mods = RomModsConfig(
                        wideViewWidth = WidescreenAspect.DEFAULT.viewWidth,
                        luaScripts = listOf(
                            RomLuaScript(fileName = "aim.lua", enabled = true, options = mapOf("speed" to "7")),
                            RomLuaScript(fileName = "turbo.lua", enabled = false),
                        ),
                    ),
                    luaScripts = RomLuaScriptsUiModel(
                        folderPath = "/storage/emulated/0/Scripts/Hunters",
                        headers = mapOf(
                            "aim.lua" to LuaScriptHeader(
                                description = "Aim with the right stick",
                                options = listOf(
                                    LuaScriptOption.Number("speed", "Aim speed", min = 1.0, max = 10.0, step = 1.0, default = 5.0, decimals = 0),
                                    LuaScriptOption.Toggle("hud", "Show HUD", default = true),
                                    LuaScriptOption.Choice("mode", "Difficulty", listOf("easy", "normal", "hard"), default = "normal"),
                                    LuaScriptOption.Layout("map_layout", "Layout while the map is open"),
                                ),
                                unreadableOptionCount = 1,
                            ),
                        ),
                        dataSizes = mapOf("aim.lua" to 3000L),
                    ),
                ),
                RomModsUiModel(),
            ),
            isWidescreenShown = true,
            onConfigUpdate = { },
        )
    }
}
