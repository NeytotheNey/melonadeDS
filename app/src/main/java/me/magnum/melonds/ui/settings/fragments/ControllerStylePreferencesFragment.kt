package me.magnum.melonds.ui.settings.fragments

import android.content.Context
import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import androidx.annotation.StringRes
import androidx.compose.foundation.background
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.content.edit
import androidx.fragment.app.Fragment
import androidx.preference.PreferenceManager
import dagger.hilt.android.AndroidEntryPoint
import me.magnum.melonds.R
import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.common.vibration.TouchVibrator
import me.magnum.melonds.domain.model.Input
import me.magnum.melonds.domain.model.Point
import me.magnum.melonds.domain.model.input.ControllerStyle
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.ui.common.componentbuilders.SingleButtonIcons
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.terminalBox
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.common.view.RaisedButtonView
import me.magnum.melonds.ui.common.view.RaisedButtons
import me.magnum.melonds.ui.emulator.input.ButtonsInputHandler
import me.magnum.melonds.ui.emulator.input.DpadInputHandler
import me.magnum.melonds.ui.emulator.input.IInputListener
import me.magnum.melonds.ui.emulator.input.SingleButtonInputHandler
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.ui.settings.settingsContentPadding
import me.magnum.melonds.ui.settings.settingsPageView
import javax.inject.Inject

@AndroidEntryPoint
class ControllerStylePreferencesFragment : Fragment(), PreferenceFragmentTitleProvider {

    @Inject lateinit var touchVibrator: TouchVibrator

    override fun getTitle() = getString(R.string.controller_style)

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, savedInstanceState: Bundle?): View {
        return settingsPageView { ControllerStylePreferencesScreen(touchVibrator) }
    }
}

@Composable
private fun ControllerStylePreferencesScreen(touchVibrator: TouchVibrator) {
    val context = LocalContext.current
    val sharedPreferences = remember {
        PreferenceManager.getDefaultSharedPreferences(context)
    }
    var selectedStyle by remember(sharedPreferences) {
        mutableStateOf(ControllerStyle.fromPreferenceValue(sharedPreferences.getString(PreferenceKeys.INPUT_CONTROLLER_STYLE, null)))
    }

    LazyVerticalGrid(
        columns = GridCells.Adaptive(150.dp),
        modifier = Modifier.fillMaxSize().selectableGroup(),
        contentPadding = settingsContentPadding(left = 10.dp, right = 10.dp, bottom = 12.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        items(ControllerStyle.entries, key = { it }) { style ->
            ControllerStyleItem(
                style = style,
                name = stringResource(style.displayNameRes),
                isSelected = selectedStyle == style,
                touchVibrator = touchVibrator,
                onClick = {
                    selectedStyle = style
                    sharedPreferences.edit {
                        putString(PreferenceKeys.INPUT_CONTROLLER_STYLE, style.toPreferenceValue())
                    }
                },
            )
        }
    }
}

@get:StringRes
val ControllerStyle.displayNameRes: Int
    get() = when (this) {
        ControllerStyle.CLASSIC -> R.string.controller_style_classic
        ControllerStyle.DS_LITE -> R.string.controller_style_ds_lite
        ControllerStyle.CHARCOAL -> R.string.controller_style_charcoal
        ControllerStyle.SUPER_COLOURS -> R.string.controller_style_super_colors
        ControllerStyle.INDIGO -> R.string.controller_style_indigo
        ControllerStyle.OUTLINE -> R.string.controller_style_outline
        ControllerStyle.SOFT_TINT -> R.string.controller_style_soft_tint
        ControllerStyle.PIXEL_8 -> R.string.controller_style_pixel_8
        ControllerStyle.PIXEL_16 -> R.string.controller_style_pixel_16
    }

@Composable
private fun ControllerStyleItem(
    style: ControllerStyle,
    name: String,
    isSelected: Boolean,
    touchVibrator: TouchVibrator,
    onClick: () -> Unit,
) {
    val colors = TerminalTheme.colors
    val focus = rememberPixelFocus()
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val border = if (isSelected) colors.selected else if (focus.showsRing) colors.ink else colors.line
    Column(
        modifier = Modifier
            .terminalBox(if (pressed) colors.pressed else Color.Transparent, border, borderWidth = if (isSelected) 2.dp else 1.dp)
            .then(if (focus.showsRing) Modifier.terminalBox(border = colors.ink, borderWidth = 2.dp, borderInset = 3.dp) else Modifier)
            .then(focus.modifier)
            .selectable(isSelected, interactionSource, indication = null, role = Role.RadioButton, onClick = onClick)
            .padding(8.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        ControllerPreview(
            modifier = Modifier.fillMaxWidth(),
            style = style,
            touchVibrator = touchVibrator.takeIf { isSelected },
        )
        // The picked name is filled, as a picked value is
        TerminalText(
            name.terminalCaps(),
            Modifier.fillMaxWidth().terminalBox(if (isSelected) colors.selected else Color.Transparent).padding(horizontal = 4.dp, vertical = 6.dp),
            TerminalTheme.typography.mono12,
            if (isSelected) colors.onSelected else colors.dim,
            textAlign = TextAlign.Center,
        )
    }
}

/** A small controller made of the real button views, pressable only when [touchVibrator] is set. */
@Composable
private fun ControllerPreview(
    modifier: Modifier,
    style: ControllerStyle,
    touchVibrator: TouchVibrator?,
) {
    BoxWithConstraints(
        modifier = modifier
            .aspectRatio(1.5f)
            .clipToBounds()
            .background(Color(0xFF1B1D22)),
    ) {
        val margin = maxWidth * 0.04f
        val shoulderSize = maxWidth * 0.2f
        val padSize = maxWidth * 0.38f
        val smallButtonSize = maxWidth * 0.11f

        PreviewButton(Modifier.align(Alignment.TopStart).offset(margin, margin).size(shoulderSize), touchVibrator, { singleButtonHandler(Input.L, it) }) { RaisedButtons.shoulderL(it, style) }
        PreviewButton(Modifier.align(Alignment.TopEnd).offset(-margin, margin).size(shoulderSize), touchVibrator, { singleButtonHandler(Input.R, it) }) { RaisedButtons.shoulderR(it, style) }
        Row(
            modifier = Modifier.align(Alignment.TopCenter).offset(y = margin),
            horizontalArrangement = Arrangement.spacedBy(maxWidth * 0.02f),
        ) {
            PreviewButton(Modifier.size(smallButtonSize), touchVibrator, { singleButtonHandler(Input.PAUSE, it) }) { RaisedButtons.iconButton(it, style, SingleButtonIcons.icon(LayoutComponent.BUTTON_PAUSE)) }
            PreviewButton(Modifier.size(smallButtonSize), touchVibrator, { singleButtonHandler(Input.FAST_FORWARD, it) }) { RaisedButtons.iconButton(it, style, SingleButtonIcons.icon(LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE)) }
        }
        PreviewButton(Modifier.align(Alignment.BottomStart).offset(margin, -margin * 1.5f).size(padSize), touchVibrator, { DpadInputHandler(NoOpInputListener, false, it, 0f) }) { RaisedButtons.dpad(it, style) }
        PreviewButton(Modifier.align(Alignment.BottomEnd).offset(-margin, -margin * 1.5f).size(padSize), touchVibrator, { ButtonsInputHandler(NoOpInputListener, false, it, 0f) }) { RaisedButtons.abxy(it, style) }
        Row(
            modifier = Modifier.align(Alignment.BottomCenter).offset(y = -margin * 1.5f),
            horizontalArrangement = Arrangement.spacedBy(maxWidth * 0.02f),
        ) {
            PreviewButton(Modifier.size(smallButtonSize), touchVibrator, { singleButtonHandler(Input.SELECT, it) }) { RaisedButtons.select(it, style) }
            PreviewButton(Modifier.size(smallButtonSize), touchVibrator, { singleButtonHandler(Input.START, it) }) { RaisedButtons.start(it, style) }
        }
    }
}

@Composable
private fun PreviewButton(
    modifier: Modifier,
    touchVibrator: TouchVibrator?,
    createInputHandler: (TouchVibrator) -> View.OnTouchListener,
    factory: (Context) -> RaisedButtonView,
) {
    AndroidView(
        modifier = modifier,
        factory = factory,
        update = { view ->
            if (touchVibrator == null) {
                view.setOnTouchListener(null)
                view.isPressed = false
                view.setPressedInputs(emptyList())
            } else {
                view.setOnTouchListener(createInputHandler(touchVibrator))
            }
        },
    )
}

private fun singleButtonHandler(input: Input, touchVibrator: TouchVibrator) = SingleButtonInputHandler(NoOpInputListener, input, false, touchVibrator)

private object NoOpInputListener : IInputListener {
    override fun onKeyPress(key: Input) {}
    override fun onKeyReleased(key: Input) {}
    override fun onTouch(point: Point) {}
}
