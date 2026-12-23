package me.magnum.melonds.ui.common.terminal

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Canvas
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.Paint
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import me.magnum.melonds.domain.model.TerminalAccent
import me.magnum.melonds.domain.model.TerminalEffects
import me.magnum.melonds.domain.model.TerminalStyle

private const val LANDSCAPE_WIDTH = 1280
private const val PORTRAIT_WIDTH = 412

@Preview(name = "Dark landscape", widthDp = LANDSCAPE_WIDTH)
@Preview(name = "Dark landscape, font scale 1.3", widthDp = LANDSCAPE_WIDTH, fontScale = 1.3f)
@Preview(name = "Dark portrait", widthDp = PORTRAIT_WIDTH)
@Preview(name = "Dark portrait, font scale 1.3", widthDp = PORTRAIT_WIDTH, fontScale = 1.3f)
@Composable
private fun TerminalGalleryDarkPreview() {
    TerminalGallery(dark = true, TerminalAccent.MELON)
}

@Preview(name = "Light landscape", widthDp = LANDSCAPE_WIDTH)
@Preview(name = "Light landscape, font scale 1.3", widthDp = LANDSCAPE_WIDTH, fontScale = 1.3f)
@Preview(name = "Light portrait", widthDp = PORTRAIT_WIDTH)
@Preview(name = "Light portrait, font scale 1.3", widthDp = PORTRAIT_WIDTH, fontScale = 1.3f)
@Composable
private fun TerminalGalleryLightPreview() {
    TerminalGallery(dark = false, TerminalAccent.MELON)
}

@Preview(name = "Dark pink", widthDp = PORTRAIT_WIDTH)
@Composable
private fun TerminalGalleryDarkPinkPreview() {
    TerminalGallery(dark = true, TerminalAccent.PINK)
}

@Preview(name = "Light pink", widthDp = PORTRAIT_WIDTH)
@Composable
private fun TerminalGalleryLightPinkPreview() {
    TerminalGallery(dark = false, TerminalAccent.PINK)
}

// A still picture never shows an animation's end, so the gallery has effects off
@Composable
internal fun TerminalGallery(dark: Boolean, accent: TerminalAccent) {
    TerminalTheme(dark, TerminalStyle(accent, TerminalEffects.OFF)) {
        BoxWithConstraints(Modifier.background(TerminalTheme.colors.ground).padding(16.dp)) {
            val columnWidth = if (maxWidth > 800.dp) (maxWidth - 24.dp) / 2 else maxWidth
            if (columnWidth < maxWidth) {
                Row(horizontalArrangement = Arrangement.spacedBy(24.dp)) {
                    GalleryColumn(Modifier.width(columnWidth)) { GalleryButtons() }
                    GalleryColumn(Modifier.width(columnWidth)) { GalleryLists() }
                }
            } else {
                GalleryColumn(Modifier.fillMaxWidth()) {
                    GalleryButtons()
                    GalleryLists()
                }
            }
        }
    }
}

@Composable
private fun GalleryColumn(modifier: Modifier, content: @Composable () -> Unit) {
    Column(modifier, verticalArrangement = Arrangement.spacedBy(12.dp)) { content() }
}

private val GalleryTint = Color(0xFFFF9D2E)

@Composable
private fun GalleryButtons() {
    val typography = TerminalTheme.typography
    ShearedTitle("PAUSED", offset = 12.dp)
    TerminalText("Pokémon White Version", style = typography.headline, color = TerminalTheme.colors.ink, maxLines = 2)
    listOf(typography.title, typography.heading, typography.mono12, typography.mono13, typography.mono14, typography.mono16).forEach { TerminalText("Settings 4x -> 1024x768", style = it, maxLines = 1) }
    TerminalTabRow("prev", "next", onStep = {}, showSteps = true) {
        TerminalSegment("Game", selected = true, onClick = {}, modifier = Modifier.weight(1f))
        TerminalSegment("States", selected = false, onClick = {}, modifier = Modifier.weight(1f))
        TerminalSegment("Tools", selected = false, onClick = {}, modifier = Modifier.weight(1f), focused = true)
    }
    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        TerminalSegment("All", selected = true, onClick = {}, detail = "15", focused = true)
        TerminalSegment("Save", selected = false, onClick = {}, role = Role.RadioButton)
        TerminalBoxButton("View", onClick = {}, trailing = "Art", compact = true)
        TerminalBoxButton("Find", onClick = {}, compact = true, focused = true)
    }
    ResumeButton("Resume", onClick = {}, chip = "Start")
    ResumeButton("Resume", onClick = {}, size = 74.dp, focused = true)
    GalleryPair { modifier, focused -> TerminalBoxButton("Save state", onClick = {}, modifier, TERMINAL_ARROW, focused) }
    GalleryPair { modifier, focused -> TerminalBoxButton("Delete", onClick = {}, modifier, focused = focused, danger = true) }
    TerminalBoxButton("Disabled", onClick = {}, Modifier.fillMaxWidth(), TERMINAL_ARROW, enabled = false)
    PlayButton("Play", GalleryTint, onClick = {}, Modifier.fillMaxWidth())
    GalleryPair { modifier, focused -> PlayButton("Play", GalleryTint, onClick = {}, modifier, focused, enabled = focused, size = 74.dp) }
}

@Composable
private fun GalleryPair(content: @Composable (Modifier, focused: Boolean) -> Unit) {
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        content(Modifier.weight(1f), false)
        content(Modifier.weight(1f), true)
    }
}

@Composable
private fun GalleryLists() {
    val colors = TerminalTheme.colors
    Column {
        TerminalFlatRow("Cheats", onClick = {}, summary = "Codes for this game", focused = true)
        TerminalFlatRow("Achievements", onClick = {}, summary = "RetroAchievements progress", end = TerminalRowEnd.Value("12 / 48"))
        TerminalFlatRow("Performance overlay", onClick = {}, summary = "FPS, CPU, GPU, RAM and temperature", end = TerminalRowEnd.Toggle(true))
        TerminalFlatRow("Mods", onClick = {}, summary = "Scripts running with this game", end = TerminalRowEnd.Toggle(false), focused = true)
        TerminalFlatRow("Reset", onClick = {}, summary = "Not possible here", enabled = false)
        TerminalFlatRow("Exit", onClick = {}, danger = true)
        GalleryActionRows()
        TerminalFlatRow("Mario Kart DS", onClick = {}, summary = "Yesterday · mario_kart_ds.nds", end = TerminalRowEnd.Value("DS", colors.dsTag), leading = { GalleryArt() })
        TerminalFlatRow("Metroid Fusion", onClick = {}, summary = "2 days ago · metroid_fusion.gba", end = TerminalRowEnd.Value("GBA", colors.gbaTag), focused = true, leading = { GalleryArt() })
    }
    TerminalPanel(Modifier.fillMaxWidth(), TerminalCutShape(24.dp, 24.dp)) {
        Column(Modifier.padding(24.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                TerminalText("RENDERER", style = TerminalTheme.typography.mono12.spaced(), color = colors.dim)
                TerminalDashedLine(Modifier.weight(1f))
            }
            TerminalSelector("Renderer", "OpenGL", onPrevious = {}, onNext = {})
            TerminalSelector("Internal resolution", "4x native (1024x768)", onPrevious = {}, onNext = {}, cells = TerminalCells(4, 8), focused = true)
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                TerminalToggle(true, onToggle = {})
                TerminalToggle(false, onToggle = {})
                TerminalToggle(true, onToggle = {}, focused = true)
            }
            TerminalToggle(false, onToggle = {}, focused = true)
        }
    }
    TerminalTextField("Cheat name", TextFieldValue("Infinite HP"), onValueChange = {}, supporting = "One code per line")
    TerminalTextField("Code", TextFieldValue(""), onValueChange = {}, error = "Code cannot be empty")
    CellBar(2, 8, GalleryTint)
    CellBar(21, 72, colors.ink)
    val picture = remember { galleryPicture() }
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        TerminalSlotCard("Quick", "12/22 14:02", picture, onClick = {}, Modifier.weight(1f), selected = true)
        TerminalSlotCard("Slot 1", "12/22 13:40", picture, onClick = {}, Modifier.weight(1f))
        TerminalSlotCard("Slot 2", null, null, onClick = {}, Modifier.weight(1f))
    }
    TerminalHints(listOf(TerminalHint("A", "Select"), TerminalHint("B", "Back"), TerminalHint("L R", "Tabs"), TerminalHint("START", "Resume")), visible = true)
}

@Composable
private fun GalleryActionRows() {
    val options = TerminalRowAction(TERMINAL_OPTIONS, "Options", onClick = {})
    val clear = TerminalRowAction(TERMINAL_CLEAR, "Clear", onClick = {}, focused = true)
    val title = "All items in the first pocket of the bag without the key items"
    TerminalFlatRow(title, onClick = {}, summary = "Open the bag once, then close it again before you save the game", end = TerminalRowEnd.Toggle(true), titleLines = 2, summaryLines = 2, action = options)
    TerminalFlatRow("Custom layout", onClick = {}, end = TerminalRowEnd.Check(true), focused = true, action = options)
    TerminalFlatRow("Button A", onClick = {}, summary = "Not picked", end = TerminalRowEnd.Check(false), action = clear)
}

@Composable
private fun GalleryArt() {
    Box(Modifier.size(56.dp).terminalBox(GalleryTint))
}

private fun galleryPicture(): ImageBitmap {
    val picture = ImageBitmap(4, 3)
    Canvas(picture).drawRect(0f, 0f, 4f, 3f, Paint().apply { color = Color(0xFF5FC4E8) })
    return picture
}
