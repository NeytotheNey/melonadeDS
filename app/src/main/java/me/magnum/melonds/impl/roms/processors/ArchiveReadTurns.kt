package me.magnum.melonds.impl.roms.processors

/** Lets one read of an uncached archive run at a time, since two 7z decoders can use up the heap; a cached ROM never waits. */
internal class ArchiveReadTurns {

    private val lock = Any()

    /** [useCached] with what [findCached] finds, else [readArchive] in its turn, unless the read before it filled the cache. */
    fun <C : Any, R> run(findCached: () -> C?, useCached: (C) -> R, readArchive: () -> R): R {
        findCached()?.let { return useCached(it) }
        val cached = synchronized(lock) {
            findCached() ?: return readArchive()
        }
        return useCached(cached)
    }
}
