package me.magnum.melonds.ui.romlist.ui

import android.view.KeyEvent
import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.gestures.animateScrollBy
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.ui.common.CarriedOverKeyFilter
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.component.romlist.RomArtThumbnail
import me.magnum.melonds.ui.common.component.romlist.relativeAgeText
import me.magnum.melonds.ui.common.pixel.PixelButton
import me.magnum.melonds.ui.common.pixel.PixelButtonColors
import me.magnum.melonds.ui.common.pixel.PixelIconImage
import me.magnum.melonds.ui.common.pixel.PixelInk
import me.magnum.melonds.ui.common.pixel.PixelText
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.pixelTileCells
import me.magnum.melonds.ui.common.pixel.rememberKeyFocusRequester
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.view.PixelIcons
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.romlist.RomSheetContent
import me.magnum.melonds.ui.romlist.RomSheetCredit
import me.magnum.melonds.ui.romlist.RomSheetFactLabel
import me.magnum.melonds.ui.romlist.RomSheetFactValue
import me.magnum.melonds.ui.romlist.RomSheetNote
import me.magnum.melonds.ui.romlist.buildRomSheetContent
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary
import androidx.compose.ui.input.key.KeyEvent as ComposeKeyEvent

private val ArtWidth = 96.dp
private val ArtHeight = 107.dp
private val ScrollStep = 96.dp

// Sizes in cells
private const val ART_GAP = 8
private const val ROW_GAP = 4
private const val FACT_GAP = 5
private const val PLAY_HEIGHT = 36

/** The match actions of the details; [onRemove] is null unless the user picked the game. */
class RomMatchActions(val isChange: Boolean, val onFixOrChange: () -> Unit, val onRemove: (() -> Unit)?)

/** What the library knows about a ROM, with buttons to play it or change settings; nothing reaches past [metadata]. */
@Composable
fun GameDetails(
    rom: Rom,
    metadata: RomLibraryMetadata,
    isHashUnmatched: Boolean,
    hasWebApiKey: Boolean,
    onClose: () -> Unit,
    onPlay: () -> Unit,
    onSettings: () -> Unit,
    matchActions: RomMatchActions?,
    retrieveRomIcon: suspend (Rom) -> RomIcon,
) {
    val content = rememberSheetContent(rom, metadata, isHashUnmatched, hasWebApiKey)
    // Play first, then settings, the match and its removal
    val playFocusRequester = rememberKeyFocusRequester()
    val rowFocusRequesters = remember { List(3) { FocusRequester() } }
    val scrollState = rememberScrollState()
    val actions = listOf(playFocusRequester) + rowFocusRequesters.take(1 + matchActions.count())
    val keys = rememberDetailsKeys(scrollState, actions)
    LaunchedEffect(actions.size) {
        // Removing a match takes its row away, and the focus with it
        if (keys.focusedAction > actions.lastIndex) {
            actions.last().requestFocus()
        }
    }

    LibraryPage(
        title = content.title,
        tag = "library_details",
        onClose = onClose,
        modifier = Modifier.onPreviewKeyEvent(keys::onPreviewKey),
        header = { DetailsHeader(it, rom, content, metadata, retrieveRomIcon) },
    ) { modifier ->
        Column(modifier.verticalScroll(scrollState), verticalArrangement = Arrangement.spacedBy(cellsDp(ROW_GAP))) {
            PlayButton(onPlay, Modifier.focusRequester(playFocusRequester).onFocusChanged { if (it.isFocused) keys.focusedAction = 0 })
            Column {
                DetailsRows(onSettings, matchActions) { index ->
                    Modifier.focusRequester(rowFocusRequesters[index]).onFocusChanged { if (it.isFocused) keys.focusedAction = index + 1 }
                }
            }
            DetailsFacts(content)
        }
    }
}

private fun RomMatchActions?.count() = if (this == null) 0 else if (onRemove == null) 1 else 2

/** Up and down go through the actions, then scroll the text below them, which has nothing to focus. */
private class DetailsKeys(private val scrollState: ScrollState, private val scrollStep: Float, private val coroutineScope: CoroutineScope) {
    var actions: List<FocusRequester> = emptyList()
    var focusedAction = 0

    // Where the page was when the last action handed over to the text
    private var textStart: Int? = null

    // The press that opened this may still be going on, as a controller can keep sending repeats that would press Play
    private val carriedOverKeyFilter = CarriedOverKeyFilter()

    fun onPreviewKey(event: ComposeKeyEvent): Boolean {
        val nativeEvent = event.nativeKeyEvent
        val isDown = nativeEvent.action == KeyEvent.ACTION_DOWN
        if (carriedOverKeyFilter.shouldIgnore(nativeEvent.keyCode, isDown, nativeEvent.repeatCount)) return true
        when (event.key) {
            Key.DirectionUp -> if (isDown) moveUp()
            Key.DirectionDown -> if (isDown) moveDown()
            else -> return false
        }
        return true
    }

    private fun moveDown() {
        if (focusedAction < actions.lastIndex) {
            actions[focusedAction + 1].requestFocus()
        } else {
            if (textStart == null) textStart = scrollState.value
            scrollBy(scrollStep)
        }
    }

    private fun moveUp() {
        val scrolled = scrollState.value - (textStart ?: scrollState.value)
        if (scrolled > 0) {
            scrollBy(-minOf(scrollStep, scrolled.toFloat()))
            return
        }
        textStart = null
        if (focusedAction > 0) actions[focusedAction - 1].requestFocus() else scrollBy(-scrollStep)
    }

    private fun scrollBy(distance: Float) {
        coroutineScope.launch { scrollState.animateScrollBy(distance) }
    }
}

@Composable
private fun rememberDetailsKeys(scrollState: ScrollState, actions: List<FocusRequester>): DetailsKeys {
    val coroutineScope = rememberCoroutineScope()
    val scrollStep = with(LocalDensity.current) { ScrollStep.toPx() }
    val keys = remember(scrollState, scrollStep, coroutineScope) { DetailsKeys(scrollState, scrollStep, coroutineScope) }
    SideEffect { keys.actions = actions }
    return keys
}

@Composable
private fun DetailsHeader(modifier: Modifier, rom: Rom, content: RomSheetContent, metadata: RomLibraryMetadata, retrieveRomIcon: suspend (Rom) -> RomIcon) {
    Row(modifier.padding(end = cellsDp(ROW_GAP)), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(ART_GAP))) {
        RomArtThumbnail(
            modifier = Modifier.size(ArtWidth, ArtHeight),
            rom = rom,
            retrieveTitleIcon = { retrieveRomIcon(rom) },
            metadata = metadata,
        )
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(cellsDp(ROW_GAP))) {
            PixelText(content.title, style = PixelTheme.typography.title, maxLines = 3)
            PixelText(content.subtitle, ink = PixelInk(PixelTheme.palette.muted, null), maxLines = 2)
        }
    }
}

@Composable
private fun PlayButton(onPlay: () -> Unit, modifier: Modifier) {
    val focus = rememberPixelFocus()
    val typography = PixelTheme.typography
    PixelButton(
        onClick = onPlay,
        modifier = modifier.testTag("library_play").then(focus.modifier).fillMaxWidth().height(cellsDp(pixelTileCells(PLAY_HEIGHT, typography.big))),
        colors = PixelButtonColors.A,
        focused = focus.showsRing,
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(ART_GAP))) {
            PixelIconImage(PixelIcons.PLAY)
            PixelText(stringResource(R.string.play), style = typography.big, maxLines = 1)
        }
    }
}

@Composable
private fun DetailsRows(onSettings: () -> Unit, matchActions: RomMatchActions?, rowModifier: (Int) -> Modifier) {
    PanelRow(
        tag = "library_game_settings",
        title = stringResource(R.string.pause_menu_game_settings),
        onClick = onSettings,
        modifier = rowModifier(0),
        icon = PixelIcons.GAME_SETTINGS,
        summary = stringResource(R.string.pause_menu_game_settings_summary),
        divider = matchActions != null,
    )
    if (matchActions == null) return
    PanelRow(
        tag = "library_match_change",
        title = stringResource(if (matchActions.isChange) R.string.rom_match_change else R.string.rom_match_fix),
        onClick = matchActions.onFixOrChange,
        modifier = rowModifier(1),
        icon = PixelIcons.SEARCH,
        divider = matchActions.onRemove != null,
    )
    matchActions.onRemove?.let {
        PanelRow("library_match_remove", stringResource(R.string.rom_match_remove), onClick = it, modifier = rowModifier(2), icon = PixelIcons.CLOSE, divider = false)
    }
}

/** The facts two in a row, then the full-width match line and note, and where it all came from. */
@Composable
private fun DetailsFacts(content: RomSheetContent) {
    Column(Modifier.padding(vertical = cellsDp(FACT_GAP)), verticalArrangement = Arrangement.spacedBy(cellsDp(FACT_GAP))) {
        content.facts.chunked(2).forEach { rowFacts ->
            Row(horizontalArrangement = Arrangement.spacedBy(cellsDp(ART_GAP))) {
                rowFacts.forEach { fact ->
                    DetailsFact(stringResource(fact.label.stringRes()), sheetFactValueText(fact.value), Modifier.weight(1f), maxLines = 1)
                }
                if (rowFacts.size == 1) {
                    Spacer(Modifier.weight(1f))
                }
            }
        }
        content.manualMatchTitle?.let {
            DetailsFact(stringResource(R.string.rom_sheet_fact_match), stringResource(R.string.rom_sheet_manual_match, it), Modifier.fillMaxWidth())
        }
        content.note?.let {
            DetailsFact(stringResource(R.string.rom_sheet_fact_metadata), sheetNoteText(it), Modifier.fillMaxWidth())
        }
        PixelText(
            text = sheetCreditText(content.credit),
            modifier = Modifier.fillMaxWidth(),
            style = PixelTheme.typography.small,
            ink = PixelInk(PixelTheme.palette.muted, null),
            textAlign = TextAlign.Center,
        )
    }
}

@Composable
private fun DetailsFact(label: String, value: String, modifier: Modifier, maxLines: Int = Int.MAX_VALUE) {
    Column(modifier) {
        PixelText(label.uppercase(), style = PixelTheme.typography.small, ink = PixelInk(PixelTheme.palette.muted, null), maxLines = 1)
        PixelText(value, maxLines = maxLines)
    }
}

@Composable
private fun rememberSheetContent(rom: Rom, metadata: RomLibraryMetadata, isHashUnmatched: Boolean, hasWebApiKey: Boolean): RomSheetContent {
    return remember(rom, metadata, isHashUnmatched, hasWebApiKey) {
        buildRomSheetContent(
            customName = rom.config.customName,
            name = rom.name,
            fileName = rom.fileName,
            lastPlayedAt = rom.lastPlayed?.time,
            metadata = metadata,
            isHashUnmatched = isHashUnmatched,
            isHashMissing = rom.retroAchievementsHash.isBlank(),
            hasWebApiKey = hasWebApiKey,
            now = System.currentTimeMillis(),
        )
    }
}

private fun RomSheetFactLabel.stringRes(): Int = when (this) {
    RomSheetFactLabel.PUBLISHER -> R.string.rom_sheet_fact_publisher
    RomSheetFactLabel.DEVELOPER -> R.string.rom_sheet_fact_developer
    RomSheetFactLabel.GENRE -> R.string.rom_sheet_fact_genre
    RomSheetFactLabel.RELEASED -> R.string.rom_sheet_fact_released
    RomSheetFactLabel.ACHIEVEMENTS -> R.string.rom_sheet_fact_achievements
    RomSheetFactLabel.LAST_PLAYED -> R.string.rom_sheet_fact_last_played
    RomSheetFactLabel.FILE -> R.string.rom_sheet_fact_file
}

@Composable
private fun sheetFactValueText(value: RomSheetFactValue): String {
    return when (value) {
        is RomSheetFactValue.Text -> value.text
        is RomSheetFactValue.AchievementCount -> {
            val inSet = stringResource(R.string.rom_sheet_achievements_in_set, value.total)
            value.earned?.let { stringResource(R.string.rom_sheet_achievements_earned, inSet, it) } ?: inSet
        }
        RomSheetFactValue.HasAchievements -> stringResource(R.string.rom_sheet_has_achievements)
        RomSheetFactValue.NoAchievementSet -> stringResource(R.string.rom_sheet_no_achievement_set)
        is RomSheetFactValue.Played -> relativeAgeText(value.age)
        RomSheetFactValue.NeverPlayed -> stringResource(R.string.rom_sheet_never_played)
    }
}

@Composable
private fun sheetNoteText(note: RomSheetNote): String {
    return stringResource(
        when (note) {
            RomSheetNote.NOT_FOUND_SHOWING_FILE_NAME -> R.string.rom_sheet_note_not_found_file_name
            RomSheetNote.NOT_FOUND_SHOWING_BANNER -> R.string.rom_sheet_note_not_found_banner
            RomSheetNote.HASH_MISSING -> R.string.rom_sheet_note_hash_missing
            RomSheetNote.NO_WEB_API_KEY -> R.string.rom_sheet_note_no_key
            RomSheetNote.NOT_DOWNLOADED_YET -> R.string.rom_sheet_note_not_downloaded
            RomSheetNote.FETCH_PENDING -> R.string.rom_sheet_note_fetch_pending
        },
    )
}

@Composable
private fun sheetCreditText(credit: RomSheetCredit): String {
    return when (credit) {
        is RomSheetCredit.Cached -> credit.days?.let { stringResource(R.string.rom_sheet_credit_cached, daysAgoText(it)) }
            ?: stringResource(R.string.rom_sheet_credit_cached_no_age)
        RomSheetCredit.DueForRefresh -> stringResource(R.string.rom_sheet_credit_due_for_refresh)
        is RomSheetCredit.NotFoundChecked -> credit.days?.let { stringResource(R.string.rom_sheet_credit_not_found, daysAgoText(it)) }
            ?: stringResource(R.string.rom_sheet_credit_not_found_no_age)
        is RomSheetCredit.FetchPending -> credit.days?.let { stringResource(R.string.rom_sheet_credit_fetch_pending, daysAgoText(it)) }
            ?: stringResource(R.string.rom_sheet_credit_fetch_pending_no_age)
        RomSheetCredit.HashNotFound -> stringResource(R.string.rom_sheet_credit_hash_not_found)
        RomSheetCredit.HashMissing -> stringResource(R.string.rom_sheet_credit_hash_missing)
        RomSheetCredit.TitleOnlyNoKey -> stringResource(R.string.rom_sheet_credit_title_only_no_key)
        RomSheetCredit.TitleOnlyNotDownloaded -> stringResource(R.string.rom_sheet_credit_title_only_not_downloaded)
        RomSheetCredit.NoKey -> stringResource(R.string.rom_sheet_credit_no_key)
        RomSheetCredit.NotDownloaded -> stringResource(R.string.rom_sheet_credit_not_downloaded)
    }
}

@Composable
private fun daysAgoText(days: Long): String {
    return if (days == 0L) {
        stringResource(R.string.relative_today)
    } else {
        pluralStringResource(R.plurals.relative_days_ago, days.toInt(), days.toInt())
    }
}

@Composable
private fun PreviewDetails(rom: Rom, isHashUnmatched: Boolean = false, hasWebApiKey: Boolean = true) {
    PixelTheme {
        val metadata = PreviewRomLibrary.metadataFor(rom)
        GameDetails(
            rom = rom,
            metadata = metadata,
            isHashUnmatched = isHashUnmatched,
            hasWebApiKey = hasWebApiKey,
            onClose = { },
            onPlay = { },
            onSettings = { },
            matchActions = RomMatchActions(isChange = metadata.hasRetroAchievementsData, onFixOrChange = { }, onRemove = null),
            retrieveRomIcon = { PreviewRomLibrary.icon },
        )
    }
}

@MelonPreviewSet
@Composable
private fun PreviewGameDetailsKnownGame() {
    PreviewDetails(PreviewRomLibrary.roms[0])
}

@MelonPreviewSet
@Composable
private fun PreviewGameDetailsUnknownRom() {
    PreviewDetails(PreviewRomLibrary.roms[7], isHashUnmatched = true)
}

@MelonPreviewSet
@Composable
private fun PreviewGameDetailsNoKey() {
    PreviewDetails(PreviewRomLibrary.roms[5], hasWebApiKey = false)
}
