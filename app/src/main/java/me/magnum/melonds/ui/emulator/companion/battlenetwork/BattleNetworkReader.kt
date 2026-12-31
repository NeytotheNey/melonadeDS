package me.magnum.melonds.ui.emulator.companion.battlenetwork

import me.magnum.melonds.MelonEmulator
import me.magnum.melonds.ui.emulator.companion.CompanionMap
import me.magnum.melonds.ui.emulator.companion.CompanionReader
import me.magnum.melonds.ui.emulator.companion.MapReader
import me.magnum.melonds.ui.emulator.companion.loadCompanionPicture

/** What the game's companion knows now; a [maxHp] of 0 and no [folder] while HP, zenny and the folder are unknown. */
internal data class BattleNetworkState(
    val map: CompanionMap,
    val hp: Int,
    val maxHp: Int,
    val zenny: Long,
    val folder: BattleNetworkFolder?,
    val isInBattle: Boolean,
)

internal class BattleNetworkReader : CompanionReader<BattleNetworkState> {
    private val mapReader = MapReader(PICTURE_MAP)
    private val folderReader = BattleNetworkFolderReader(::loadChip)

    override fun read(values: IntArray): BattleNetworkState? {
        val map = mapReader.read(values[MAP_ID], values[MAP_WIDTH], values[MAP_HEIGHT], values[PLACE_X], values[PLACE_Y]) ?: return null
        return BattleNetworkState(
            map,
            values[HP],
            values[MAX_HP],
            values[ZENNY].toUInt().toLong(),
            folder = if (values[MAX_HP] > 0) folderReader.read(values.copyOfRange(FOLDER, VALUE_COUNT), values[USED_SLOTS]) else null,
            isInBattle = values[IS_IN_BATTLE] != 0,
        )
    }

    /** Null for an ID that is no chip's, or when the game has ended. */
    private fun loadChip(id: Int): BattleNetworkChip? {
        return BattleNetworkChip(
            MelonEmulator.getGbaCompanionText(TEXT_CHIP_NAME, id) ?: return null,
            MelonEmulator.getGbaCompanionText(TEXT_CHIP_DESCRIPTION, id) ?: return null,
            MelonEmulator.getGbaCompanionText(TEXT_CHIP_DAMAGE, id) ?: return null,
            loadCompanionPicture(PICTURE_CHIP_ICON, id, BattleNetworkChip.ICON_SIZE, BattleNetworkChip.ICON_SIZE) ?: return null,
            loadCompanionPicture(PICTURE_CHIP, id, BattleNetworkChip.PICTURE_WIDTH, BattleNetworkChip.PICTURE_HEIGHT) ?: return null,
        )
    }

    companion object {
        /** The art of the running game's results menu. */
        fun loadResultsArt() = ResultsArt(
            emblem = loadCompanionPicture(PICTURE_MENU_ART, 0, ResultsArt.EMBLEM_WIDTH, ResultsArt.EMBLEM_HEIGHT),
            leftSide = loadCompanionPicture(PICTURE_MENU_ART, 1, ResultsArt.LEFT_SIDE_WIDTH, ResultsArt.SIDE_HEIGHT),
            rightSide = loadCompanionPicture(PICTURE_MENU_ART, 2, ResultsArt.RIGHT_SIDE_WIDTH, ResultsArt.SIDE_HEIGHT),
        )

        // The order of BattleNetworkCompanion.h, as the pictures and texts below
        private const val MAP_ID = 0
        private const val MAP_WIDTH = 1
        private const val MAP_HEIGHT = 2
        private const val PLACE_X = 3
        private const val PLACE_Y = 4
        private const val HP = 5
        private const val MAX_HP = 6
        private const val ZENNY = 7
        private const val USED_SLOTS = 8
        private const val IS_IN_BATTLE = 9
        private const val FOLDER = 10
        const val VALUE_COUNT = FOLDER + BattleNetworkFolder.SIZE

        private const val PICTURE_MAP = 0
        private const val PICTURE_CHIP_ICON = 1
        private const val PICTURE_CHIP = 2
        private const val PICTURE_MENU_ART = 3

        private const val TEXT_CHIP_NAME = 0
        private const val TEXT_CHIP_DESCRIPTION = 1
        private const val TEXT_CHIP_DAMAGE = 2
    }
}
