package me.magnum.melonds.ui.common.component

import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.Dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.emulator.LuaLayoutChoice
import me.magnum.melonds.domain.model.emulator.LuaScriptOption
import me.magnum.melonds.ui.common.layoutDisplayName
import me.magnum.melonds.ui.common.preference.SETTING_ROW_PADDING
import me.magnum.melonds.ui.common.preference.SettingGroupLabel
import me.magnum.melonds.ui.common.preference.SingleChoiceItem
import me.magnum.melonds.ui.common.preference.SliderRow
import me.magnum.melonds.ui.common.preference.SwitchItem

/** A section heading in a list of script options. */
@Composable
fun LuaScriptOptionSectionHeading(title: String, modifier: Modifier = Modifier, horizontalPadding: Dp = SETTING_ROW_PADDING) {
    SettingGroupLabel(title, modifier, horizontalPadding)
}

/** The setting row for one script option; [value] is its canonical text, and a slider reports when it is let go. */
@Composable
fun LuaScriptOptionControl(
    option: LuaScriptOption,
    value: String,
    onValueChange: (String) -> Unit,
    modifier: Modifier = Modifier,
    horizontalPadding: Dp = SETTING_ROW_PADDING,
    layouts: List<LuaLayoutChoice>? = null,
) {
    when (option) {
        is LuaScriptOption.Toggle -> SwitchItem(
            name = option.label,
            isOn = value == "true",
            onToggle = { onValueChange(it.toString()) },
            modifier = modifier,
            horizontalPadding = horizontalPadding,
        )
        is LuaScriptOption.Number -> SliderRow(
            name = option.label,
            step = option.stepOf(value.toDoubleOrNull() ?: option.default) ?: 0,
            steps = option.stepCount,
            valueText = { option.format(option.valueAt(it)) },
            onStepChange = { onValueChange(option.format(option.valueAt(it))) },
            modifier = modifier,
            horizontalPadding = horizontalPadding,
        )
        is LuaScriptOption.Choice -> SingleChoiceItem(
            name = option.label,
            value = value,
            items = option.values,
            selectedItemIndex = option.values.indexOf(value),
            onItemSelected = { index -> option.values[index].takeIf { it != value }?.let(onValueChange) },
            modifier = modifier,
            horizontalPadding = horizontalPadding,
        )
        is LuaScriptOption.Layout -> LayoutControl(option, value, layouts, horizontalPadding, modifier, onValueChange)
    }
}

/** "Don't change" plus the player's layouts as choices; a deleted layout shows as not found. */
@Composable
private fun LayoutControl(
    option: LuaScriptOption.Layout,
    value: String,
    layouts: List<LuaLayoutChoice>?,
    horizontalPadding: Dp,
    modifier: Modifier,
    onValueChange: (String) -> Unit,
) {
    val layoutId = LuaScriptOption.Layout.getLayoutId(value)
    val dontChange = stringResource(R.string.lua_script_option_layout_dont_change)
    // The first item is "Don't change"
    val ids = listOf(null) + layouts.orEmpty().map { it.id }
    val names = listOf(dontChange) + layouts.orEmpty().map { layoutDisplayName(it.name, it.unnamedNumber) }
    val index = ids.indexOf(layoutId)
    SingleChoiceItem(
        name = option.label,
        value = if (index >= 0) names[index] else if (layouts == null) "" else stringResource(R.string.lua_script_option_layout_missing),
        items = names,
        selectedItemIndex = index,
        onItemSelected = { picked ->
            if (ids[picked] != layoutId) {
                onValueChange(ids[picked]?.toString() ?: LuaScriptOption.Layout.DONT_CHANGE)
            }
        },
        modifier = modifier,
        // Until the layouts are read it isn't known which one is picked
        enabled = layouts != null,
        horizontalPadding = horizontalPadding,
    )
}
