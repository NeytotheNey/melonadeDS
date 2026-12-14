package me.magnum.melonds.ui.cheats.model

sealed interface CheatFileImportResult {
    data class Imported(val count: Int, val skipped: Int) : CheatFileImportResult
    data class FolderExists(val folderName: String) : CheatFileImportResult
    data object Empty : CheatFileImportResult
    data object Unsupported : CheatFileImportResult
    data object TooLarge : CheatFileImportResult
    data object ReadFailed : CheatFileImportResult
}
