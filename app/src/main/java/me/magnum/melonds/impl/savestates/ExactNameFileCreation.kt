package me.magnum.melonds.impl.savestates

/** Creates a file with exactly the name asked; if the provider renames it, the new file is deleted again. */
object ExactNameFileCreation {

    sealed class Result<out T> {
        data class Created<T>(val file: T) : Result<T>()

        /** The provider gave the new file another name (null if unreadable); the file was deleted again. */
        data class Renamed(val createdName: String?) : Result<Nothing>()

        data object Failed : Result<Nothing>()
    }

    fun <T> create(requestedName: String, create: () -> T?, nameOf: (T) -> String?, delete: (T) -> Unit): Result<T> {
        val file = create() ?: return Result.Failed
        val createdName = nameOf(file)
        if (createdName != requestedName) {
            delete(file)
            return Result.Renamed(createdName)
        }
        return Result.Created(file)
    }
}
