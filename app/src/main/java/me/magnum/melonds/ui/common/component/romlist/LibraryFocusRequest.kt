package me.magnum.melonds.ui.common.component.romlist

/** Where a request takes the library's focus. */
sealed interface LibraryFocusTarget {
    data class Game(val key: String) : LibraryFocusTarget

    /** The game if the open tab has it, else the last one selected in the tab, else the same as [FirstResult]. */
    data class GameOrFirstResult(val key: String?) : LibraryFocusTarget

    /** The game that the open tab shows first, or "Show all" where a filter left none. */
    data object FirstResult : LibraryFocusTarget
}

/** One wish to move the library's focus; a repeated wish is a new object, so that nothing the old one started can end the new one. */
class LibraryFocusRequest(val target: LibraryFocusTarget, val staysWithoutResults: Boolean = false)

/** The open tab's games by key, the one it shows first, whether it offers "Show all" in their place, and the last one [remembered] as selected in it. */
class ShownGames(val keys: Set<String>, val first: String?, val hasShowAll: Boolean, val remembered: String? = null)

/** What a request comes to right now. */
sealed interface LibraryFocusStep {
    /** Nothing can take the focus yet, for however long that lasts. */
    sealed interface Waiting : LibraryFocusStep
    data object WaitForKeys : Waiting

    /** For the games to load, or for what covers the library to close. */
    data object WaitForLibrary : Waiting
    data class Game(val key: String) : LibraryFocusStep
    data object ShowAll : LibraryFocusStep

    /** The tab doesn't have the target, though a new list may still bring it. */
    data object Missing : LibraryFocusStep
}

/** The request's next step; null [games] are still loading. */
fun LibraryFocusRequest.step(games: ShownGames?, usesKeys: Boolean, isCovered: Boolean): LibraryFocusStep {
    if (!usesKeys) return LibraryFocusStep.WaitForKeys
    if (games == null || isCovered) return LibraryFocusStep.WaitForLibrary
    val key = when (target) {
        is LibraryFocusTarget.Game -> target.key.takeIf { it in games.keys }
        is LibraryFocusTarget.GameOrFirstResult -> target.key?.takeIf { it in games.keys } ?: games.remembered ?: games.first
        LibraryFocusTarget.FirstResult -> games.first
    }
    return when {
        key != null -> LibraryFocusStep.Game(key)
        target !is LibraryFocusTarget.Game && games.hasShowAll -> LibraryFocusStep.ShowAll
        else -> LibraryFocusStep.Missing
    }
}
