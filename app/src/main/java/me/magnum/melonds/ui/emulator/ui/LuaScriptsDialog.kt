package me.magnum.melonds.ui.emulator.ui

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.runtime.toMutableStateList
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.emulator.LuaScriptStatus
import me.magnum.melonds.ui.common.component.dialog.BaseDialog
import me.magnum.melonds.ui.common.component.dialog.DialogButton
import me.magnum.melonds.ui.common.preference.ActionLauncherItem
import me.magnum.melonds.ui.common.preference.SwitchItem

/** Lists the session's [scripts], on while they run and toggled for this session only. */
@Composable
fun LuaScriptsDialog(
    scripts: List<LuaScriptStatus>,
    onDisableScript: (scriptId: Int) -> Unit,
    onEnableScript: (scriptId: Int) -> Boolean,
    onOpenOptions: (scriptId: Int, script: LuaScriptStatus) -> Unit,
    onDismiss: () -> Unit,
) {
    val isRunning = remember(scripts) { scripts.map { it.isRunning }.toMutableStateList() }
    // Cleared when a script is switched back on, like the session's own copy
    val lastErrors = remember(scripts) { scripts.map { it.lastError }.toMutableStateList() }

    BaseDialog(
        title = stringResource(R.string.label_rom_config_mods),
        onDismiss = onDismiss,
        content = {
            Column {
                scripts.forEachIndexed { scriptId, script ->
                    LuaScriptRows(
                        script = script,
                        isRunning = isRunning[scriptId],
                        lastError = lastErrors[scriptId],
                        onToggle = {
                            if (isRunning[scriptId]) {
                                onDisableScript(scriptId)
                                isRunning[scriptId] = false
                            } else if (onEnableScript(scriptId)) {
                                // If it fails to load, its error shows the next time the dialog opens
                                isRunning[scriptId] = true
                                lastErrors[scriptId] = null
                            }
                        },
                        onOpenOptions = { onOpenOptions(scriptId, script) },
                    )
                }
            }
        },
        buttons = {
            DialogButton(text = stringResource(R.string.close), onClick = onDismiss)
        },
    )
}

/** A script's switch, and under it the way to its options while it runs. */
@Composable
private fun LuaScriptRows(
    script: LuaScriptStatus,
    isRunning: Boolean,
    lastError: String?,
    onToggle: () -> Unit,
    onOpenOptions: () -> Unit,
) {
    // The box already shows that a script runs, so its description takes the second line when it has one
    val state = when {
        isRunning -> script.description ?: stringResource(R.string.lua_script_running)
        lastError != null -> stringResource(R.string.lua_script_off_error, lastError)
        else -> stringResource(R.string.lua_script_off)
    }
    SwitchItem(name = script.name, isOn = isRunning, onToggle = { onToggle() }, caption = state)
    if (isRunning && script.options.isNotEmpty()) {
        ActionLauncherItem(
            name = stringResource(R.string.lua_script_options_button),
            value = null,
            modifier = Modifier.padding(start = 16.dp),
            onLaunchAction = onOpenOptions,
        )
    }
}
