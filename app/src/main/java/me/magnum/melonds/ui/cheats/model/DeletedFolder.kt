package me.magnum.melonds.ui.cheats.model

import me.magnum.melonds.domain.model.CheatFolder
import me.magnum.melonds.domain.model.Game

/** The undo entry of one folder delete; its snackbar holds it. */
class DeletedFolder(val game: Game) {
    /**
     * The folder with its cheats as the delete removed them, set in the write queue; null when the delete removed nothing. A cheat
     * Undo after the folder delete adds its cheat here.
     */
    var storedFolder: CheatFolder? = null
}
