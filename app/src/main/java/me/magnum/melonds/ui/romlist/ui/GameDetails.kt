package me.magnum.melonds.ui.romlist.ui

import android.view.KeyEvent
import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.gestures.animateScrollBy
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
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
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.ui.common.CarriedOverKeyFilter
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.component.romlist.GameArtSource
import me.magnum.melonds.ui.common.component.romlist.GameEmblem
import me.magnum.melonds.ui.common.component.romlist.RomArtThumbnail
import me.magnum.melonds.ui.common.component.romlist.relativeAgeText
import me.magnum.melonds.ui.common.component.romlist.rememberTint
import me.magnum.melonds.ui.common.pixel.rememberKeyFocusRequester
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.PlayButton
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.romlist.RomSheetContent
import me.magnum.melonds.ui.romlist.RomSheetCredit
import me.magnum.melonds.ui.romlist.RomSheetFactLabel
import me.magnum.melonds.ui.romlist.RomSheetFactValue
import me.magnum.melonds.ui.romlist.RomSheetNote
import me.magnum.melonds.ui.romlist.buildRomSheetContent
import me.magnum.melonds.ui.romlist.ui.preview.LibraryPreviewTheme
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary
import androidx.compose.ui.input.key.KeyEvent as ComposeKeyEvent

private val ArtWidth = 96.dp
private val ArtHeight = 107.dp
private val ScrollStep = 96.dp
private val SectionGap = 16.dp
private val PlayHeight = 84.dp
private val TwoPanesMinWidth = 560.dp

/** The match actions of the details; [onFixOrChange] is null unless covers may be downloaded, and [onRemove] unless the user picked the game. */
class RomMatchActions(val isChange: Boolean, val onFixOrChange: (() -> Unit)?, val onRemove: (() -> Unit)?)

/** What the library knows about a ROM, with buttons to play it or change settings; nothing reaches past [metadata]. */
@Composable
fun GameDetails(
    rom: Rom,
    metadata: RomLibraryMetadata,
    isHashUnmatched: Boolean,
    downloadsCovers: Boolean,
    hasWebApiKey: Boolean,
    onClose: () -> Unit,
    onPlay: () -> Unit,
    onSettings: () -> Unit,
    matchActions: RomMatchActions?,
    art: GameArtSource,
) {
    val content = rememberSheetContent(rom, metadata, isHashUnmatched, downloadsCovers, hasWebApiKey)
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
        header = { DetailsHeader(it, rom, content, metadata, downloadsCovers, art) },
    ) { modifier ->
        val actionList = @Composable { listModifier: Modifier ->
            Column(listModifier, verticalArrangement = Arrangement.spacedBy(SectionGap)) {
                DetailsPlayButton(onPlay, Modifier.focusRequester(playFocusRequester).onFocusChanged { if (it.isFocused) keys.focusedAction = 0 })
                Column {
                    DetailsRows(onSettings, matchActions) { index ->
                        Modifier.focusRequester(rowFocusRequesters[index]).onFocusChanged { if (it.isFocused) keys.focusedAction = index + 1 }
                    }
                }
            }
        }
        val window = LocalWindowInfo.current.containerDpSize
        // Side by side, all of it fits into a low window
        if (window.width > window.height && window.width >= TwoPanesMinWidth) {
            Row(modifier.verticalScroll(scrollState), horizontalArrangement = Arrangement.spacedBy(SectionGap * 2)) {
                actionList(Modifier.weight(1f))
                DetailsFacts(content, columns = 1, Modifier.weight(1f))
            }
        } else {
            Column(modifier.verticalScroll(scrollState), verticalArrangement = Arrangement.spacedBy(SectionGap)) {
                actionList(Modifier)
                DetailsFacts(content, columns = 2, Modifier)
            }
        }
    }
}

private fun RomMatchActions?.count() = if (this == null) 0 else listOfNotNull(onFixOrChange, onRemove).size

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
private fun DetailsHeader(modifier: Modifier, rom: Rom, content: RomSheetContent, metadata: RomLibraryMetadata, downloadsCovers: Boolean, art: GameArtSource) {
    val colors = TerminalTheme.colors
    val tint = rememberTint(rom, art, if (colors.dark) colors.dim else colors.ground)
    val ink = if (colors.dark) tint.value else colors.ink
    Row(modifier, verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(SectionGap)) {
        RomArtThumbnail(metadata, downloadsCovers, ink, Modifier.size(ArtWidth, ArtHeight)) { artModifier ->
            Box(artModifier.drawBehind { if (!colors.dark) drawRect(tint.value) }.padding(6.dp)) {
                GameEmblem(rom, content.title, art, ink, Modifier.fillMaxSize())
            }
        }
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            TerminalText(content.title, Modifier.semantics { heading() }, TerminalTheme.typography.title, colors.ink, maxLines = 3)
            TerminalText(content.subtitle, style = TerminalTheme.typography.mono13, color = colors.dim, maxLines = 2)
        }
    }
}

@Composable
private fun DetailsPlayButton(onPlay: () -> Unit, modifier: Modifier) {
    val focus = rememberPixelFocus()
    PlayButton(
        text = stringResource(R.string.play),
        onClick = onPlay,
        modifier = modifier.testTag("library_play").then(focus.modifier).fillMaxWidth().height(PlayHeight),
        focused = focus.showsRing,
        size = PlayHeight,
    )
}

@Composable
private fun DetailsRows(onSettings: () -> Unit, matchActions: RomMatchActions?, rowModifier: (Int) -> Modifier) {
    PanelRow(
        tag = "library_game_settings",
        title = stringResource(R.string.pause_menu_game_settings),
        onClick = onSettings,
        modifier = rowModifier(0),
        summary = stringResource(R.string.pause_menu_game_settings_summary),
        divider = matchActions.count() > 0,
    )
    if (matchActions == null) return
    matchActions.onFixOrChange?.let {
        PanelRow(
            tag = "library_match_change",
            title = stringResource(if (matchActions.isChange) R.string.rom_match_change else R.string.rom_match_fix),
            onClick = it,
            modifier = rowModifier(1),
            divider = matchActions.onRemove != null,
        )
    }
    matchActions.onRemove?.let {
        PanelRow("library_match_remove", stringResource(R.string.rom_match_remove), onClick = it, modifier = rowModifier(matchActions.count()), divider = false)
    }
}

/** The facts in [columns], then the full-width description, match line and note, and where it all came from. */
@Composable
private fun DetailsFacts(content: RomSheetContent, columns: Int, modifier: Modifier) {
    Column(modifier.padding(bottom = SectionGap), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        content.facts.chunked(columns).forEach { rowFacts ->
            Row(horizontalArrangement = Arrangement.spacedBy(SectionGap)) {
                rowFacts.forEach { fact ->
                    DetailsFact(stringResource(fact.label.stringRes()), sheetFactValueText(fact.value), Modifier.weight(1f), maxLines = 1)
                }
                if (rowFacts.size < columns) {
                    Spacer(Modifier.weight(1f))
                }
            }
        }
        content.description?.let {
            DetailsFact(stringResource(R.string.rom_sheet_fact_description), it, Modifier.fillMaxWidth())
        }
        content.manualMatchTitle?.let {
            DetailsFact(stringResource(R.string.rom_sheet_fact_match), stringResource(R.string.rom_sheet_manual_match, it), Modifier.fillMaxWidth())
        }
        content.note?.let {
            DetailsFact(stringResource(R.string.rom_sheet_fact_metadata), sheetNoteText(it), Modifier.fillMaxWidth())
        }
        TerminalText(sheetCreditText(content.credit), Modifier.fillMaxWidth(), TerminalTheme.typography.mono12, TerminalTheme.colors.dim)
        if (content.creditsLibretro) {
            TerminalText(stringResource(R.string.rom_sheet_credit_libretro), Modifier.fillMaxWidth(), TerminalTheme.typography.mono12, TerminalTheme.colors.dim)
        }
    }
}

@Composable
private fun DetailsFact(label: String, value: String, modifier: Modifier, maxLines: Int = Int.MAX_VALUE) {
    Column(modifier, verticalArrangement = Arrangement.spacedBy(3.dp)) {
        TerminalText(label.terminalCaps(), style = TerminalTheme.typography.mono12.spaced(), color = TerminalTheme.colors.dim, maxLines = 1)
        TerminalText(value, color = TerminalTheme.colors.ink, maxLines = maxLines)
    }
}

@Composable
private fun rememberSheetContent(rom: Rom, metadata: RomLibraryMetadata, isHashUnmatched: Boolean, downloadsCovers: Boolean, hasWebApiKey: Boolean): RomSheetContent {
    return remember(rom, metadata, isHashUnmatched, downloadsCovers, hasWebApiKey) {
        buildRomSheetContent(
            customName = rom.config.customName,
            name = rom.name,
            fileName = rom.fileName,
            lastPlayedAt = rom.lastPlayed?.time,
            metadata = metadata,
            isHashUnmatched = isHashUnmatched,
            isHashMissing = rom.retroAchievementsHash.isBlank(),
            downloadsCovers = downloadsCovers,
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
internal fun sheetFactValueText(value: RomSheetFactValue): String {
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
            RomSheetNote.DOWNLOADS_OFF -> R.string.rom_sheet_note_downloads_off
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
    LibraryPreviewTheme {
        val metadata = PreviewRomLibrary.metadataFor(rom)
        GameDetails(
            rom = rom,
            metadata = metadata,
            isHashUnmatched = isHashUnmatched,
            downloadsCovers = true,
            hasWebApiKey = hasWebApiKey,
            onClose = { },
            onPlay = { },
            onSettings = { },
            matchActions = RomMatchActions(isChange = metadata.hasRetroAchievementsData, onFixOrChange = { }, onRemove = null),
            art = GameArtSource.Preview,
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
