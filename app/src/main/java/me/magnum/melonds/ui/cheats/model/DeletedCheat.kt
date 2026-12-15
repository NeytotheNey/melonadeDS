package me.magnum.melonds.ui.cheats.model

import me.magnum.melonds.domain.model.Cheat
import me.magnum.melonds.domain.model.CheatFolder

/** The undo entry of one cheat delete; its snackbar holds it. */
class DeletedCheat(val cheat: Cheat, val folder: CheatFolder) {
    /** The ID the delete removed, set in the write queue; null when the delete removed nothing, so its Undo has nothing to restore. */
    var deletedId: Long? = null
}
