package me.magnum.melonds.impl.emulator

import android.content.Context
import android.net.Uri
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.launch
import me.magnum.melonds.MelonEmulator
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.emulator.EmulatorEvent
import me.magnum.melonds.domain.model.emulator.LuaScriptHeader
import me.magnum.melonds.domain.model.emulator.LuaScriptOption
import me.magnum.melonds.domain.model.emulator.LuaScriptOptionValue
import me.magnum.melonds.domain.model.emulator.LuaScriptSetup
import me.magnum.melonds.domain.model.emulator.LuaScriptStatus
import me.magnum.melonds.domain.model.emulator.resolveValues
import me.magnum.melonds.domain.model.rom.config.RomLuaScript
import me.magnum.melonds.impl.lua.LuaScriptDataStore
import me.magnum.melonds.impl.lua.LuaScriptHeaderParser
import me.magnum.melonds.impl.lua.LuaScriptStorage
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.LaunchStepLog

/** The running game's Lua scripts: their state, the player's script actions and the writes of their storage. */
internal class LuaScriptSession(
    private val context: Context,
    private val luaScriptStorage: LuaScriptStorage,
    private val luaScriptDataStore: LuaScriptDataStore,
    private val emulatorEvents: MutableSharedFlow<EmulatorEvent>,
) {

    // The session's Lua scripts: replaced whole under luaScriptsLock by writers, read without the lock.
    private val luaScriptsLock = Any()
    @Volatile
    private var luaScriptsState = LuaScriptsState.EMPTY

    // Writes the scripts' storage snapshots, drained and written under luaDataLock so an older one can't overwrite a newer one
    private val luaDataScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val luaDataLock = Any()

    /** Called on the message queue's thread when native switched a script off with an error. */
    fun onScriptStopped(scriptId: Int, error: String) {
        synchronized(luaScriptsLock) {
            val state = luaScriptsState
            luaScriptsState = state.copy(runningIds = state.runningIds - scriptId, errors = state.errors + (scriptId to error))
        }
        val scriptName = luaScriptsState.names.getOrNull(scriptId) ?: "?"
        emulatorEvents.tryEmit(EmulatorEvent.LuaScriptStopped(scriptId, scriptName, error))
    }

    fun onDataSaved() {
        luaDataScope.launch { saveLuaData() }
    }

    fun areLuaScriptsRunning(): Boolean {
        return luaScriptsState.runningIds.isNotEmpty()
    }

    fun getLuaScripts(): List<LuaScriptStatus> {
        return luaScriptsState.toStatuses()
    }

    fun getLuaScript(scriptId: Int): LuaScriptStatus? {
        return luaScriptsState.getStatus(scriptId)
    }

    fun disableLuaScript(scriptId: Int) {
        synchronized(luaScriptsLock) {
            val state = luaScriptsState
            if (scriptId !in state.runningIds) {
                return
            }
            luaScriptsState = state.copy(runningIds = state.runningIds - scriptId)
        }
        DebugLog.event { "Lua script ${luaScriptsState.names.getOrNull(scriptId)} switched off by the player" }
        MelonEmulator.disableLuaScript(scriptId)
    }

    fun enableLuaScript(scriptId: Int): Boolean {
        synchronized(luaScriptsLock) {
            val state = luaScriptsState
            // A script that couldn't be read at launch has nothing to run
            if (scriptId !in 0 until state.loadedCount || scriptId in state.runningIds) {
                return false
            }
            // If loading it fails, the stop event switches it off again with the new error
            luaScriptsState = state.copy(runningIds = state.runningIds + scriptId, errors = state.errors - scriptId)
        }
        DebugLog.event { "Lua script ${luaScriptsState.names.getOrNull(scriptId)} switched on by the player" }
        MelonEmulator.enableLuaScript(scriptId)
        return true
    }

    fun restartLuaScript(scriptId: Int, optionValues: Map<String, String>): Boolean {
        val nativeOptions = synchronized(luaScriptsLock) {
            val state = luaScriptsState
            if (scriptId !in 0 until state.loadedCount) {
                return false
            }
            val options = state.headers.getOrNull(scriptId)?.options.orEmpty()
            val resolvedValues = options.resolveValues(optionValues)
            // If loading it fails, the stop event switches it off again with the new error
            luaScriptsState = state.copy(
                optionValues = state.optionValues.mapIndexed { id, values -> if (id == scriptId) resolvedValues else values },
                runningIds = state.runningIds + scriptId,
                errors = state.errors - scriptId,
            )
            getNativeOptionValues(options, resolvedValues)
        }
        DebugLog.event { "Lua script ${luaScriptsState.names.getOrNull(scriptId)} restarted with new options by the player" }
        MelonEmulator.restartLuaScript(scriptId, nativeOptions)
        return true
    }

    /** Reads the enabled scripts from the game's linked folder and gives them to the emulator; unreadable ones show as stopped. */
    fun setupLuaScripts(luaScripts: List<RomLuaScript>, luaScriptFolder: Uri?, areStateLoadsAllowed: Boolean, getDataGameKey: () -> String?) {
        val enabledScripts = luaScripts.filter { it.enabled }
        if (enabledScripts.isEmpty()) {
            clearLuaScripts()
            return
        }

        val readResults = luaScriptStorage.readScripts(luaScriptFolder, enabledScripts.map { it.fileName })
        LaunchStepLog.mark("script sources read")
        val loadedScripts = readResults.mapNotNull { (fileName, result) ->
            (result as? LuaScriptStorage.ReadResult.Success)?.let { fileName to it.source }
        }
        val failedScripts = readResults.mapNotNull { (fileName, result) -> getLuaScriptReadError(result)?.let { fileName to it } }

        DebugLog.event { "Lua scripts: ${loadedScripts.size} of ${enabledScripts.size} enabled loaded" }
        // Declarations are read from the source being sent, so they match the script that runs
        val headers = loadedScripts.map { LuaScriptHeaderParser.parse(it.second) } + failedScripts.map { null }
        val optionValues = loadedScripts.mapIndexed { id, (fileName, _) ->
            val storedValues = enabledScripts.firstOrNull { it.fileName == fileName }?.options.orEmpty()
            headers[id]?.options.orEmpty().resolveValues(storedValues)
        } + failedScripts.map { emptyMap() }
        synchronized(luaScriptsLock) {
            luaScriptsState = LuaScriptsState(
                names = loadedScripts.map { it.first } + failedScripts.map { it.first },
                loadedCount = loadedScripts.size,
                runningIds = loadedScripts.indices.toSet(),
                errors = failedScripts.withIndex().associate { (index, script) -> loadedScripts.size + index to script.second },
                headers = headers,
                optionValues = optionValues,
            )
        }
        if (loadedScripts.isNotEmpty()) {
            // Anything left from the last session is written first, so the data read below is the newest
            saveLuaData()
            // Null if the ROM's header couldn't be read, so the scripts' data lives for the session only rather than under a guessed key.
            val dataGameKey = getDataGameKey()
            luaScriptDataStore.setSessionGameKey(dataGameKey)
            LaunchStepLog.mark("data game key read")
            // Modules and images come from the whole folder tree; every script the game has is left out of the modules.
            val scriptPaths = luaScripts.map { it.fileName }.toSet()
            val folderContent = luaScriptFolder?.let { luaScriptStorage.readFolderContent(it, scriptPaths) }
            LaunchStepLog.mark("script folder content read")
            DebugLog.event {
                val modules = folderContent?.modules.orEmpty()
                val images = folderContent?.images.orEmpty()
                "Lua folder content: ${modules.count { it.source != null }} of ${modules.size} modules, ${images.count { it.pixels != null }} of ${images.size} images"
            }
            val scriptSetups = loadedScripts.mapIndexed { id, (fileName, source) ->
                LuaScriptSetup(
                    name = fileName,
                    source = source,
                    savedData = dataGameKey?.let { luaScriptDataStore.read(it, fileName) },
                    dataGameKey = dataGameKey.orEmpty(),
                    options = getNativeOptionValues(headers[id]?.options.orEmpty(), optionValues[id]),
                )
            }
            MelonEmulator.setupLuaScripts(
                scripts = scriptSetups.toTypedArray(),
                modules = folderContent?.modules.orEmpty().toTypedArray(),
                images = folderContent?.images.orEmpty().toTypedArray(),
                areStateLoadsAllowed = areStateLoadsAllowed,
            )
            LaunchStepLog.mark("scripts sent to native")
        }
        // Told like a script that fails to load, so the player sees why it isn't running
        failedScripts.forEachIndexed { index, (fileName, error) ->
            emulatorEvents.tryEmit(EmulatorEvent.LuaScriptStopped(loadedScripts.size + index, fileName, error))
        }
    }

    private fun getNativeOptionValues(options: List<LuaScriptOption>, values: Map<String, String>): Array<LuaScriptOptionValue> {
        return options.map { it.toNativeValue(values[it.key] ?: it.resolve(null)) }.toTypedArray()
    }

    /** Writes the storage snapshots native has waiting, on an IO thread or before a launch reads saved data. */
    fun saveLuaData() {
        synchronized(luaDataLock) {
            val snapshots = try {
                MelonEmulator.drainLuaData()
            } catch (e: OutOfMemoryError) {
                // Native put the snapshots back, so the next drain tries again
                DebugLog.event { "Lua storage not saved: out of memory" }
                null
            } ?: return
            snapshots.forEach {
                luaScriptDataStore.write(it.gameKey, it.scriptName, it.data)
            }
            if (snapshots.isNotEmpty()) {
                DebugLog.event { "Lua storage saved for ${snapshots.size} script(s)" }
            }
        }
    }

    private fun getLuaScriptReadError(result: LuaScriptStorage.ReadResult): String? {
        val error = when (result) {
            is LuaScriptStorage.ReadResult.Success -> return null
            LuaScriptStorage.ReadResult.FolderNotFound -> R.string.lua_script_error_folder_not_found
            LuaScriptStorage.ReadResult.FileNotFound -> R.string.lua_script_error_file_not_found
            LuaScriptStorage.ReadResult.TooLarge -> R.string.lua_script_error_too_large
            LuaScriptStorage.ReadResult.Failed -> R.string.lua_script_error_unreadable
        }
        return context.getString(error)
    }

    fun clearLuaScripts() {
        synchronized(luaScriptsLock) {
            luaScriptsState = LuaScriptsState.EMPTY
        }
        luaScriptDataStore.setSessionGameKey(null)
    }

    /** The session's Lua scripts: the ones sent at launch (their position is the native ID), then the unreadable ones. */
    private data class LuaScriptsState(
        val names: List<String>,
        // How many of names were sent to native
        val loadedCount: Int,
        val runningIds: Set<Int>,
        // The errors that switched scripts off, by ID
        val errors: Map<Int, String>,
        // From each script's header, read from the source sent at launch, so it matches the script that is running
        val headers: List<LuaScriptHeader?>,
        // The option values each script runs with: set at launch and changed by restartLuaScript()
        val optionValues: List<Map<String, String>>,
    ) {
        fun toStatuses(): List<LuaScriptStatus> {
            return names.mapIndexed { id, name -> getStatus(id, name) }
        }

        fun getStatus(id: Int): LuaScriptStatus? {
            val name = names.getOrNull(id) ?: return null
            return getStatus(id, name)
        }

        private fun getStatus(id: Int, name: String): LuaScriptStatus {
            return LuaScriptStatus(
                name = name,
                description = headers.getOrNull(id)?.description,
                isRunning = id in runningIds,
                lastError = errors[id],
                options = headers.getOrNull(id)?.options.orEmpty(),
                optionValues = optionValues.getOrNull(id).orEmpty(),
            )
        }

        companion object {
            val EMPTY = LuaScriptsState(emptyList(), 0, emptySet(), emptyMap(), emptyList(), emptyList())
        }
    }
}
