package me.magnum.melonds.ui.settings.fragments

import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import androidx.annotation.StringRes
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsFocusedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.platform.ComposeView
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalInputModeManager
import androidx.compose.ui.platform.ViewCompositionStrategy
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.testTagsAsResourceId
import androidx.compose.ui.unit.dp
import androidx.core.content.edit
import androidx.fragment.app.Fragment
import androidx.preference.PreferenceManager
import com.google.android.material.color.DynamicColors
import dagger.hilt.android.AndroidEntryPoint
import me.magnum.melonds.R
import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.domain.model.PixelPaletteChoice
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.ui.common.pixel.LocalPixelTileCache
import me.magnum.melonds.ui.common.pixel.PixelButton
import me.magnum.melonds.ui.common.pixel.PixelButtonColors
import me.magnum.melonds.ui.common.pixel.PixelIconImage
import me.magnum.melonds.ui.common.pixel.PixelTab
import me.magnum.melonds.ui.common.pixel.PixelText
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.pixelFocusOutline
import me.magnum.melonds.ui.common.pixel.pixelTileCells
import me.magnum.melonds.ui.common.pixel.toPixelPalette
import me.magnum.melonds.ui.common.view.PixelIcons
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.ui.settings.settingsContentPadding
import me.magnum.melonds.ui.theme.MelonTheme
import javax.inject.Inject

private val THREE_COLUMNS_MIN_WIDTH = 540.dp
private val CARD_GAP = 12.dp

// Sizes in cells
private const val FRAME = 2
private const val FRAME_GAP = 1
private const val CARD_PADDING = 4
private const val SAMPLE_GAP = 4
private const val SAMPLE_HEIGHT = 24
private const val SAMPLE_TILE_WIDTH = 20

@AndroidEntryPoint
class MenuColorsPreferencesFragment : Fragment(), PreferenceFragmentTitleProvider {

    @Inject lateinit var settingsRepository: SettingsRepository

    override fun getTitle() = getString(R.string.menu_colors)

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, savedInstanceState: Bundle?): View {
        return ComposeView(requireContext()).apply {
            setViewCompositionStrategy(ViewCompositionStrategy.DisposeOnViewTreeLifecycleDestroyed)
            setContent {
                MelonTheme {
                    MenuColorsScreen(
                        initialChoice = settingsRepository.getPixelPalette(),
                        onChoose = { choice ->
                            PreferenceManager.getDefaultSharedPreferences(requireContext()).edit {
                                putString(PreferenceKeys.PIXEL_PALETTE, choice.toPreferenceValue())
                            }
                        },
                    )
                }
            }
        }
    }
}

@get:StringRes
val PixelPaletteChoice.displayNameRes: Int
    get() = when (this) {
        PixelPaletteChoice.CLASSIC -> R.string.pixel_palette_classic
        PixelPaletteChoice.CONSOLE_WHITE -> R.string.pixel_palette_console_white
        PixelPaletteChoice.CONSOLE_BLACK -> R.string.pixel_palette_console_black
        PixelPaletteChoice.RED -> R.string.pixel_palette_red
        PixelPaletteChoice.YELLOW -> R.string.pixel_palette_yellow
        PixelPaletteChoice.PURPLE -> R.string.pixel_palette_purple
        PixelPaletteChoice.LIGHT_BLUE -> R.string.pixel_palette_light_blue
        PixelPaletteChoice.INDIGO -> R.string.pixel_palette_indigo
        PixelPaletteChoice.WALLPAPER -> R.string.pixel_palette_wallpaper
    }

@OptIn(ExperimentalComposeUiApi::class)
@Composable
private fun MenuColorsScreen(initialChoice: PixelPaletteChoice, onChoose: (PixelPaletteChoice) -> Unit) {
    var selected by remember { mutableStateOf(initialChoice) }
    val choices = remember { PixelPaletteChoice.available(DynamicColors.isDynamicColorAvailable()) }
    val selectedFocusRequester = remember { FocusRequester() }
    val inputMode = LocalInputModeManager.current.inputMode

    BoxWithConstraints(Modifier.fillMaxSize().semantics { testTagsAsResourceId = true }) {
        val columns = if (maxWidth >= THREE_COLUMNS_MIN_WIDTH) 3 else 2
        // Cards only take focus outside touch mode, so this also runs at the first controller press after a touch
        LaunchedEffect(inputMode) {
            if (inputMode == InputMode.Keyboard) {
                selectedFocusRequester.requestFocus()
            }
        }
        Column(
            Modifier
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(settingsContentPadding(16.dp, 16.dp, 16.dp, 16.dp))
                .selectableGroup(),
            verticalArrangement = Arrangement.spacedBy(CARD_GAP),
        ) {
            choices.chunked(columns).forEach { row ->
                Row(horizontalArrangement = Arrangement.spacedBy(CARD_GAP)) {
                    row.forEach { choice ->
                        PaletteCard(
                            choice = choice,
                            selected = choice == selected,
                            onClick = {
                                selected = choice
                                onChoose(choice)
                            },
                            modifier = Modifier.weight(1f),
                            focusRequester = selectedFocusRequester.takeIf { choice == selected },
                        )
                    }
                    repeat(columns - row.size) {
                        Spacer(Modifier.weight(1f))
                    }
                }
            }
        }
    }
}

/** A sample of the menu in the choice's colors that is one radio button; a thick frame and a check mark show the selected one. */
@Composable
private fun PaletteCard(choice: PixelPaletteChoice, selected: Boolean, onClick: () -> Unit, modifier: Modifier, focusRequester: FocusRequester?) {
    val context = LocalContext.current
    // Wallpaper colors change with the configuration
    val configuration = LocalConfiguration.current
    val palette = remember(choice, context, configuration) { choice.toPixelPalette(context) }
    val name = stringResource(choice.displayNameRes)
    val interactionSource = remember { MutableInteractionSource() }
    val isFocused by interactionSource.collectIsFocusedAsState()

    PixelTheme(palette) {
        Box(modifier) {
            Box(
                Modifier
                    .fillMaxWidth()
                    .background(palette.background)
                    .border(cellsDp(if (selected) FRAME else 1), Color(if (selected) palette.tiles.ink else palette.tiles.base))
                    .padding(cellsDp(FRAME + FRAME_GAP))
                    .pixelFocusOutline(isFocused, palette.focus, LocalPixelTileCache.current)
                    .padding(cellsDp(CARD_PADDING))
                    .focusProperties { canFocus = false }
                    .clearAndSetSemantics {},
            ) {
                PaletteSample(name, selected)
            }
            // On top of the sample, so its buttons get no touches
            Box(
                Modifier
                    .matchParentSize()
                    .testTag("palette_${choice.toPreferenceValue()}")
                    .semantics { contentDescription = name }
                    .then(if (focusRequester != null) Modifier.focusRequester(focusRequester) else Modifier)
                    .selectable(selected, interactionSource, indication = null, role = Role.RadioButton, onClick = onClick),
            )
        }
    }
}

@Composable
private fun PaletteSample(name: String, selected: Boolean) {
    val sampleHeight = cellsDp(pixelTileCells(SAMPLE_HEIGHT, PixelTheme.typography.body))
    Column(verticalArrangement = Arrangement.spacedBy(cellsDp(SAMPLE_GAP))) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(SAMPLE_GAP))) {
            PixelText(name, Modifier.weight(1f), maxLines = 2)
            // Always laid out, so the name never rewraps
            PixelIconImage(PixelIcons.CHECK, Modifier.alpha(if (selected) 1f else 0f))
        }
        Row(Modifier.height(sampleHeight), horizontalArrangement = Arrangement.spacedBy(cellsDp(SAMPLE_GAP))) {
            PixelTab(stringResource(R.string.pause_menu_tab_game), selected = true, onClick = {}, modifier = Modifier.weight(1f).fillMaxHeight())
            PixelButton(onClick = {}, modifier = Modifier.width(cellsDp(SAMPLE_TILE_WIDTH)).fillMaxHeight()) {
                PixelIconImage(PixelIcons.GEAR)
            }
            PixelButton(onClick = {}, modifier = Modifier.width(cellsDp(SAMPLE_TILE_WIDTH)).fillMaxHeight(), colors = PixelButtonColors.RESUME) {
                PixelIconImage(PixelIcons.PLAY)
            }
        }
    }
}
