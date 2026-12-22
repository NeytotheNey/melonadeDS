package me.magnum.melonds.impl.roms

/** The new URI of each ROM a scan moved in this process, for screens and games that still hold the old one; its monitor guards the data keyed by these URIs. */
class MovedRomUris {

    private val currentUris = HashMap<String, String>()

    @Synchronized
    fun move(oldUri: String, newUri: String) {
        currentUris.entries.filter { it.value == oldUri }.forEach { it.setValue(newUri) }
        currentUris[oldUri] = newUri
        currentUris.remove(newUri)
    }

    /** Another ROM was found at [uri], so it no longer leads to the one that moved. */
    @Synchronized
    fun forget(uri: String) {
        currentUris.remove(uri)
    }

    /** The URI the ROM of [uri] has now, or null if it did not move. */
    @Synchronized
    fun getMovedUri(uri: String): String? = currentUris[uri]

    /** As [getMovedUri], for the old URI that [isOldUri] accepts. */
    @Synchronized
    fun findMovedUri(isOldUri: (String) -> Boolean): String? {
        return currentUris.entries.firstOrNull { isOldUri(it.key) }?.value
    }
}
