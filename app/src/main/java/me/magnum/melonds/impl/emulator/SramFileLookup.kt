package me.magnum.melonds.impl.emulator

/** Finds a game's .sav in a listing of its save folder, free of Android for unit tests. */
object SramFileLookup {

    sealed class Result<out T> {
        data class Found<T>(val file: T) : Result<T>()
        data object Missing : Result<Nothing>()

        /** The save folder is the ROM's own folder but it lists as empty, which it can't be while the ROM opens. */
        data object RomFolderUnreadable : Result<Nothing>()
    }

    /** Looks for [sramFileName] among [children] like findFile(); only an empty listing counts as unreadable. */
    fun <T> find(children: Collection<T>, nameOf: (T) -> String?, sramFileName: String, isRomFolder: Boolean): Result<T> {
        if (isRomFolder && children.isEmpty()) {
            return Result.RomFolderUnreadable
        }
        return children.firstOrNull { nameOf(it) == sramFileName }?.let { Result.Found(it) } ?: Result.Missing
    }
}
