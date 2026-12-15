package me.magnum.melonds.ui.settings.viewmodel

import android.net.Uri
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.receiveAsFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.common.suspendRunCatching
import me.magnum.melonds.domain.model.CheatImportProgress
import me.magnum.melonds.domain.repositories.CheatsRepository
import me.magnum.melonds.impl.diagnostics.DebugLog
import javax.inject.Inject

@HiltViewModel
class CheatsPreferencesViewModel @Inject constructor(
    private val cheatsRepository: CheatsRepository,
) : ViewModel() {

    private val _importedCheatsDeletedEvent = Channel<Result<Int>>(Channel.CONFLATED)
    /** The number of databases deleted, or the failure. */
    val importedCheatsDeletedEvent = _importedCheatsDeletedEvent.receiveAsFlow()
    private var deleteJob: Job? = null

    fun importCheatsDatabase(databaseUri: Uri) {
        cheatsRepository.importCheats(databaseUri)
    }

    fun deleteImportedCheats() {
        // A second delete would report that there was nothing to delete
        if (deleteJob?.isActive == true) return
        deleteJob = viewModelScope.launch {
            // The player confirmed the delete, so it finishes even if the screen closes
            withContext(NonCancellable) {
                val result = suspendRunCatching { cheatsRepository.deleteImportedCheatDatabases() }
                result.onFailure { DebugLog.warn(DebugLog.TAG, "Could not delete the imported cheats", it) }
                _importedCheatsDeletedEvent.trySend(result)
            }
        }
    }

    fun areCheatsBeingImported(): Boolean {
        return cheatsRepository.isCheatImportOngoing()
    }

    fun observeCheatsImportProgress(): Flow<CheatImportProgress> {
        return cheatsRepository.getCheatImportProgress()
    }
}