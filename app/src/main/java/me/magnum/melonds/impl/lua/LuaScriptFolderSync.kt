package me.magnum.melonds.impl.lua

import me.magnum.melonds.domain.model.rom.config.RomLuaScript

/** The rules that keep a ROM's script list in step with its linked folder, free of Android for unit tests. */
object LuaScriptFolderSync {

    /** Returns the folder's scripts by name keeping known switches; an unreadable or suspiciously empty listing keeps the list. */
    fun sync(
        scripts: List<RomLuaScript>,
        hasFolder: Boolean,
        folderScriptNames: Collection<String>?,
        isListingComplete: Boolean = true,
    ): List<RomLuaScript> {
        if (!hasFolder) {
            return emptyList()
        }
        if (folderScriptNames == null || isSuspiciouslyEmpty(scripts.size, folderScriptNames)) {
            return scripts
        }

        val knownScripts = scripts.associateBy { it.fileName }
        // Some providers can list two documents with the same name, but scripts are known by name, so they're one entry
        val names = LinkedHashSet(folderScriptNames)
        if (!isListingComplete) {
            for (script in scripts) {
                if (script.fileName.contains('/')) {
                    names.add(script.fileName)
                }
            }
        }
        return names.sortedWith(LuaScriptFolderContent.NAME_ORDER).map { knownScripts[it] ?: RomLuaScript(fileName = it, enabled = false) }
    }

    /** Whether a listing counts as unreadable because it is empty while [knownScriptCount] scripts are expected. */
    fun isSuspiciouslyEmpty(knownScriptCount: Int, folderScriptNames: Collection<String>): Boolean {
        return folderScriptNames.isEmpty() && knownScriptCount > 0
    }
}
