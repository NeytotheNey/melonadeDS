package me.magnum.melonds.ui.cheats.model

import kotlinx.coroutines.Deferred
import me.magnum.melonds.domain.model.Cheat
import me.magnum.melonds.domain.model.CheatFolder

/** [deleteJob] gives true when this delete removed the cheat, so its Undo has something to restore. */
data class DeletedCheat(val cheat: Cheat, val folder: CheatFolder, val deleteJob: Deferred<Boolean>)