package me.magnum.melonds.ui.emulator.companion.battlenetwork

import android.content.Context
import android.graphics.Color
import me.magnum.melonds.R
import me.magnum.melonds.ui.emulator.companion.CompanionBox
import me.magnum.melonds.ui.emulator.companion.CompanionGame
import me.magnum.melonds.ui.emulator.companion.CompanionTheme
import me.magnum.melonds.ui.emulator.companion.MapScreen
import me.magnum.melonds.ui.emulator.companion.PlainPainter

/** The first two Mega Man Battle Network games: the map or, by itself in a battle, the chip folder, HP and zenny in the look of their menus. */
internal object BattleNetworkGame : CompanionGame<BattleNetworkState> {
    private const val FOLDER_SCREEN = 1

    private val green = Color.rgb(132, 255, 82)

    private val theme = CompanionTheme(
        backdrop = Color.rgb(255, 222, 239),
        frame = Color.rgb(247, 140, 0),
        frameEdge = Color.rgb(206, 90, 49),
        panel = Color.rgb(90, 107, 107),
        dark = Color.rgb(49, 57, 57),
        card = Color.rgb(255, 247, 206),
        boxLabel = Color.rgb(231, 231, 173),
        highlight = green,
        cardLabel = Color.rgb(255, 231, 49),
        marker = Color.rgb(239, 49, 74),
        used = Color.rgb(179, 38, 30),
        usedCell = Color.rgb(61, 71, 71),
        usedLabel = Color.rgb(156, 165, 165),
    )

    override val valueCount = BattleNetworkReader.VALUE_COUNT

    override val switchLabel = R.string.companion_switch_screen

    override fun createPainter(context: Context) = PlainPainter(context, theme)

    override fun createReader() = BattleNetworkReader()

    override fun createScreens() = listOf(MapScreen(R.string.companion_description, BattleNetworkState::map), FolderScreen())

    override fun getBoxes(state: BattleNetworkState?): List<CompanionBox> {
        val knownState = state?.takeIf { it.maxHp > 0 }
        return listOf(
            CompanionBox("HP", knownState?.let { "${it.hp}/${it.maxHp}" }, Color.WHITE),
            CompanionBox("Zenny", knownState?.zenny?.toString(), green),
            CompanionBox("Folder", state?.folder?.let { "${it.chipsLeft}/${BattleNetworkFolder.SIZE}" }, Color.WHITE, FOLDER_SCREEN),
        )
    }

    override fun getAutomaticScreen(state: BattleNetworkState) = if (state.isInBattle) FOLDER_SCREEN else null
}
