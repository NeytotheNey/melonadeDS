package me.magnum.melonds.ui.emulator.gbamascot

/** Opens the folder when a battle starts and goes back to the map when it is over, unless the player had the folder open or switched during the battle. */
internal class GbaCompanionBattleSwitch {
    private var isInBattle = false
    private var hasOpenedFolder = false

    /** Whether the folder is to be open now, if it [isFolderOpen] so far. */
    fun update(isInBattleNow: Boolean, isFolderOpen: Boolean): Boolean {
        if (isInBattleNow == isInBattle) {
            return isFolderOpen
        }
        val shouldBeOpen = isInBattleNow || (isFolderOpen && !hasOpenedFolder)
        isInBattle = isInBattleNow
        hasOpenedFolder = isInBattleNow && !isFolderOpen
        return shouldBeOpen
    }

    fun onPlayerSwitched() {
        hasOpenedFolder = false
    }
}
