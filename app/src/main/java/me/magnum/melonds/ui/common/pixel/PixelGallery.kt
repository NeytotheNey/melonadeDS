package me.magnum.melonds.ui.common.pixel

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import me.magnum.melonds.ui.common.view.PixelIcon
import me.magnum.melonds.ui.common.view.PixelIcons

@Preview(name = "Classic", widthDp = 640, heightDp = 520)
@Composable
private fun PixelGalleryClassicPreview() {
    PixelGallery(PixelPalettes.CLASSIC)
}

@Preview(name = "Console white", widthDp = 640, heightDp = 520)
@Composable
private fun PixelGalleryConsoleWhitePreview() {
    PixelGallery(PixelPalettes.CONSOLE_WHITE)
}

@Preview(name = "Purple", widthDp = 640, heightDp = 520)
@Composable
private fun PixelGalleryPurplePreview() {
    PixelGallery(PixelPalettes.PURPLE)
}

@Composable
private fun PixelGallery(palette: PixelPalette) {
    PixelTheme(palette) {
        val typography = PixelTheme.typography
        Column(
            Modifier.fillMaxSize().background(palette.background).padding(20.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                PixelText("PAUSED", style = typography.caps, ink = PixelInk(palette.focus, null))
                PixelText("Game title", style = typography.title)
            }
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                listOf("Game", "States", "Tools", "System").forEachIndexed { index, tab ->
                    PixelTab(tab, selected = index == 0, onClick = {}, modifier = Modifier.weight(1f).height(36.dp))
                }
            }
            Row(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                PixelButton(onClick = {}, modifier = Modifier.size(204.dp, 112.dp), colors = PixelButtonColors.RESUME, focused = true) {
                    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                        PixelIconImage(PixelIcons.PLAY)
                        PixelText("Resume", style = typography.big)
                    }
                }
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    GalleryRow(PixelIcons.QUICK_SAVE, "Save state")
                    GalleryRow(PixelIcons.QUICK_LOAD, "Load state")
                }
            }
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                PixelSwitch(checked = false)
                PixelSwitch(checked = true)
                listOf(PixelIcons.CHEATS, PixelIcons.MODS, PixelIcons.TROPHY, PixelIcons.PERF_CHART, PixelIcons.GAME_SETTINGS, PixelIcons.ARROW_RIGHT).forEach {
                    PixelIconImage(it)
                }
                PixelIconImage(PixelIcons.EXIT, ink = PixelInk(palette.danger, LocalPixelInk.current.shadow))
            }
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                val slot = Modifier.weight(1f).height(74.dp)
                PixelSlotCard("Quick", "12-10 21:14", null, onClick = {}, modifier = slot)
                PixelSlotCard("Slot 4", null, null, onClick = {}, modifier = slot, faded = true)
                PixelSlotCard("Slot 5", null, null, onClick = {}, modifier = slot, focused = true)
            }
        }
    }
}

@Composable
private fun GalleryRow(icon: PixelIcon, text: String) {
    PixelButton(onClick = {}, modifier = Modifier.fillMaxWidth().height(52.dp), contentAlignment = Alignment.CenterStart) {
        Row(Modifier.padding(horizontal = 12.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            PixelIconImage(icon)
            PixelText(text)
        }
    }
}
