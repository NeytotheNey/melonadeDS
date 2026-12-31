package me.magnum.melonds.ui.emulator.companion.battlenetwork

import android.content.Context
import me.magnum.melonds.R
import me.magnum.melonds.ui.emulator.companion.GridCell
import me.magnum.melonds.ui.emulator.companion.GridFormat
import me.magnum.melonds.ui.emulator.companion.GridScreen

internal class FolderScreen : GridScreen<BattleNetworkState>(FORMAT, R.string.companion_next_chip) {
    override fun getContent(state: BattleNetworkState?) = state?.folder

    override fun getCell(state: BattleNetworkState, index: Int) = state.folder?.slots?.getOrNull(index)?.let { slot ->
        GridCell(slot.chip.icon, slot.code, slot.chip.name, slot.chip.picture, slot.chip.damage, slot.chip.description)
    }

    override fun isUsed(state: BattleNetworkState, index: Int) = state.folder?.isUsed(index) == true

    override fun describe(context: Context, state: BattleNetworkState?): String {
        val folder = state?.folder
        val slot = folder?.slots?.getOrNull(pickedIndex)
        val chip = if (slot == null) {
            context.getString(R.string.companion_no_chip)
        } else {
            listOfNotNull(
                "${slot.chip.name} ${slot.code}",
                context.getString(R.string.companion_chip_used).takeIf { folder.isUsed(pickedIndex) },
                context.getString(R.string.companion_chip_damage, slot.chip.damage).takeIf { slot.chip.damage.isNotEmpty() },
                slot.chip.description.replace('\n', ' '),
            ).joinToString()
        }
        return context.getString(R.string.companion_folder_description, folder?.chipsLeft ?: 0, BattleNetworkFolder.SIZE, chip)
    }

    companion object {
        // ShadoMnV3 is one of the longest names
        val FORMAT = GridFormat(
            BattleNetworkFolder.COLUMNS,
            BattleNetworkFolder.ROWS,
            BattleNetworkChip.ICON_SIZE,
            labelWidth = 9,
            BattleNetworkChip.PICTURE_WIDTH,
            BattleNetworkChip.PICTURE_HEIGHT,
            nameWidth = 74,
            usedNameWidth = 106,
        )
    }
}
