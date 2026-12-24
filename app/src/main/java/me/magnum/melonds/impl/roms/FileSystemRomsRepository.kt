package me.magnum.melonds.impl.roms

import android.content.Context
import android.net.Uri
import android.provider.DocumentsContract
import android.util.Log
import androidx.documentfile.provider.DocumentFile
import com.google.gson.Gson
import com.google.gson.reflect.TypeToken
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.drop
import kotlinx.coroutines.flow.emitAll
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.impl.roms.processors.RomFileProcessorFactory
import me.magnum.melonds.impl.uridelegates.ChildDocument
import me.magnum.melonds.impl.uridelegates.UriHandler
import me.magnum.melonds.domain.model.RomScanningStatus
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.domain.repositories.RomsRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.backup.SettingsBackupFormat.ROM_DATA_FILE
import me.magnum.melonds.impl.dtos.rom.RomDto
import me.magnum.melonds.impl.lua.LuaScriptDataStore
import me.magnum.melonds.impl.retroachievements.RomMetadataSyncScheduler
import me.magnum.melonds.impl.savestates.SaveStateScreenshotProvider
import me.magnum.melonds.utils.FileUtils
import me.magnum.melonds.utils.SubjectSharedFlow
import java.io.File
import java.lang.reflect.Type
import java.util.Date
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.time.Duration

class FileSystemRomsRepository(
    private val context: Context,
    private val gson: Gson,
    private val settingsRepository: SettingsRepository,
    private val romFileProcessorFactory: RomFileProcessorFactory,
    private val romMetadataSyncScheduler: RomMetadataSyncScheduler,
    private val uriHandler: UriHandler,
    private val saveStateScreenshotProvider: SaveStateScreenshotProvider,
    private val luaScriptDataStore: LuaScriptDataStore,
    private val movedRomUris: MovedRomUris,
) : RomsRepository {

    companion object {
        private const val TAG = "FSRomsRepository"
        // New ROMs found by a scan reach the library at most this often, so a large first scan doesn't sort and save the list per ROM
        private const val SCAN_PUBLISH_INTERVAL_NANOS = 100_000_000L
        // Far deeper than a ROM folder goes; stops a provider that lists a folder inside itself
        private const val MAX_SCAN_DEPTH = 32
    }

    /** A file the scan listed, and the folder it was listed in, which becomes its ROM's parentTreeUri. */
    private class ListedFile(val document: ChildDocument, val directoryUri: Uri)

    /** The files in the search [directories]; [isComplete] is false when a folder could not be listed. */
    private class RomListing(val directories: List<Uri>, val files: List<ListedFile>, val isComplete: Boolean)

    private val coroutineScope = CoroutineScope(Dispatchers.IO)
    private val fileAccessDispatcher = Dispatchers.IO.limitedParallelism(1)
    private val romListType: Type = object : TypeToken<List<RomDto>>(){}.type
    private val romsChannel = SubjectSharedFlow<List<Rom>>()
    private val romsToSave = SubjectSharedFlow<List<Rom>>()
    private val scanningStatus = MutableStateFlow(RomScanningStatus.NOT_SCANNING)
    // The scan, the UI's setters and the directory change all change it, so every access holds its lock
    private val roms: ArrayList<Rom> = ArrayList()
    private var areRomsLoaded = AtomicBoolean(false)
    private val romDataFile = RomDataFile(File(context.filesDir, ROM_DATA_FILE))

    init {
        coroutineScope.launch {
            romsToSave.collect {
                saveRomData(it)
            }
        }

        coroutineScope.launch {
            // The flow first replays the directories the library was loaded from, which is no change
            settingsRepository.observeRomSearchDirectories()
                .distinctUntilChanged { old, new -> old.contentEquals(new) }
                .drop(1)
                .collect { onRomSearchDirectoriesChanged() }
        }
    }

    private fun onRomSearchDirectoriesChanged() {
        // Without loaded ROMs there is nothing to search or discard; they are scanned when needed.
        if (!areRomsLoaded.get())
            return

        rescanRoms()
    }

    override fun getRoms(): Flow<List<Rom>> = flow {
        if (areRomsLoaded.compareAndSet(false, true)) {
            coroutineScope.launch(fileAccessDispatcher) {
                loadCachedRoms()
            }
        }
        emitAll(romsChannel)
    }

    override fun getRomScanningStatus(): StateFlow<RomScanningStatus> {
        return scanningStatus.asStateFlow()
    }

    override suspend fun getRomAtPath(path: String): Rom? {
        val allRoms = getRoms().first()
        val fileName = File(path).name
        return withContext(Dispatchers.IO) {
            // Each path lookup opens the ROM, so only the ROMs of that file name are asked; the case can differ between providers
            allRoms.filter { it.fileName.isEmpty() || it.fileName.equals(fileName, ignoreCase = true) }.find { rom ->
                FileUtils.getAbsolutePathFromSAFUri(context, rom.uri) == path
            }
        }
    }

    override suspend fun getRomAtUri(uri: Uri): Rom? {
        // Waits for the cached list only, or for the folder listing when nothing is cached
        getRoms().first()
        return withContext(Dispatchers.IO) { findRomBeforeScanEnds(uri) } ?: findRomAfterScan(uri)
    }

    /** The library entry of [uri] when a running scan normally neither drops nor moves it (its file opens and its folder is a current ROM folder); null leaves the decision to [findRomAfterScan]. */
    private fun findRomBeforeScanEnds(uri: Uri): Rom? {
        val rom = synchronized(roms) { roms.find { it.uri == uri } } ?: return null
        return rom.takeIf { !isOfOldDirectory(uri) && canOpen(uri) }
    }

    /** Runs on the scan's thread, so a running scan ends first and the list has no deleted files or entries from before a move. */
    private suspend fun findRomAfterScan(uri: Uri): Rom? = withContext(fileAccessDispatcher) {
        val allRoms = synchronized(roms) { ArrayList(roms) }

        // Quick exact URI match first (no filename needed)
        allRoms.find { rom -> rom.uri == uri }?.let {
            return@withContext it
        }

        // A move by a scan compared the files, so it goes before the guesses below
        movedRomUris.getMovedUri(uri.toString())?.let { movedUri ->
            allRoms.find { it.uri.toString() == movedUri }?.let { return@withContext it }
        }

        // Pre-filter by filename for performance
        val incomingFileName = DocumentFile.fromSingleUri(context, uri)?.name
        val candidateRoms = if (incomingFileName != null) {
            allRoms.filter { it.fileName == incomingFileName }
        } else {
            allRoms
        }

        // Try to find matching ROM by path, then by name and size; without the name a size alone says nothing
        val cachedRom = findRomByPath(candidateRoms, uri)
            ?: if (incomingFileName != null) findRomBySize(candidateRoms, uri) else null

        if (cachedRom != null)
            return@withContext cachedRom

        // With the old file unreadable, only the path in its URI can tell the game
        if (isOfOldDirectory(uri) && !canOpen(uri))
            return@withContext findRomByFilePath(allRoms, filePath(uri)) { filePath(it.uri) }

        romFileProcessorFactory.getFileRomProcessorForDocument(uri)?.getRomFromUri(uri, null)
    }

    override fun hasRomWithUri(uri: Uri): Boolean = synchronized(roms) { roms.any { it.uri == uri } }

    private fun canOpen(uri: Uri): Boolean {
        return try {
            context.contentResolver.openFileDescriptor(uri, "r")?.use { true } ?: false
        } catch (_: Exception) {
            false
        }
    }

    /** Whether [uri] is from a folder that is no ROM folder now, as in a home screen shortcut made before a folder change. */
    private fun isOfOldDirectory(uri: Uri): Boolean {
        val key = treeKey(uri) ?: return false
        return settingsRepository.getRomSearchDirectories().none { treeKey(it) == key }
    }

    private fun findRomByPath(roms: List<Rom>, uri: Uri): Rom? {
        val incomingPath = FileUtils.getAbsolutePathFromSingleUri(context, uri) ?: return null
        return roms.find { rom ->
            FileUtils.getAbsolutePathFromSingleUri(context, rom.uri) == incomingPath
        }
    }

    /** Of [roms], which all have the file name of [uri], the one with its size. */
    private fun findRomBySize(roms: List<Rom>, uri: Uri): Rom? {
        val incomingDoc = DocumentFile.fromSingleUri(context, uri)?.takeIf { it.exists() } ?: return null
        val incomingSize = incomingDoc.length()

        val sameSizeRoms = roms.filter { rom ->
            val romDoc = DocumentFile.fromSingleUri(context, rom.uri)
            romDoc?.length() == incomingSize
        }
        // On a tie the first one, since the file itself would start without a library entry
        return findRomByFilePath(sameSizeRoms, filePath(uri)) { filePath(it.uri) } ?: sameSizeRoms.firstOrNull()
    }

    override suspend fun getLibraryRom(rom: Rom): Rom? {
        // Waits for the library to load; the lookup needs the list itself, since a scan changes it and the moved URIs under one lock
        getRoms().first()
        // Off the caller's main thread, and not on the scan's thread, which can be busy for minutes
        return withContext(Dispatchers.IO) {
            synchronized(roms) { roms.getOrNull(roms.indexOfRom(rom)) }
        }
    }

    override suspend fun findMissingRoms(roms: List<Rom>): List<Rom> = withContext(Dispatchers.IO) {
        findRemovableMissingRoms(roms, listedFiles = emptyList())
    }

    /** The index of [rom]'s entry, also when a scan moved it since the caller got [rom]; -1 if there is none. */
    private fun List<Rom>.indexOfRom(rom: Rom): Int {
        val index = indexOfFirst { it.hasSameFileAsRom(rom) }
        if (index >= 0) {
            return index
        }
        val movedUri = movedRomUris.getMovedUri(rom.uri.toString()) ?: return -1
        return indexOfFirst { it.uri.toString() == movedUri }
    }

    override fun updateRomConfig(rom: Rom, romConfig: RomConfig): Unit = synchronized(roms) {
        val romIndex = roms.indexOfRom(rom)
        if (romIndex < 0)
            return

        roms[romIndex] = roms[romIndex].copy(config = romConfig)
        onRomsChanged()
    }

    override fun setRomLastPlayed(rom: Rom, lastPlayed: Date): Unit = synchronized(roms) {
        val romIndex = roms.indexOfRom(rom)
        if (romIndex < 0)
            return

        // The list's own entry, since the caller's copy can hold a config from before a scan or an update
        roms[romIndex] = roms[romIndex].copy(lastPlayed = lastPlayed)
        onRomsChanged()
    }

    override fun addRomPlayTime(rom: Rom, playTime: Duration): Unit = synchronized(roms) {
        val romIndex = roms.indexOfRom(rom)
        if (romIndex < 0)
            return

        // Added to the list's own entry, since the caller's copy holds the total from the launch
        roms[romIndex] = roms[romIndex].let { it.copy(totalPlayTime = it.totalPlayTime + playTime) }
        onRomsChanged()
    }

    override fun rescanRoms() {
        coroutineScope.launch(fileAccessDispatcher) {
            scanningStatus.value = RomScanningStatus.SCANNING
            val oldHashes = gameHashes()

            val listing = listRomDirectories()
            removeMissingRoms(listing.files)
            addListedRoms(listing, dropsRomsOfOldDirectories = true)

            scanningStatus.value = RomScanningStatus.NOT_SCANNING
            romMetadataSyncScheduler.onRomScanFinished(hasNewGames = (gameHashes() - oldHashes).isNotEmpty())
        }
    }

    /** The scan only finds what's there, so this drops deleted ROMs. */
    private fun removeMissingRoms(listedFiles: List<ListedFile>) {
        val missingRoms = findRemovableMissingRoms(synchronized(roms) { ArrayList(roms) }, listedFiles)
        if (missingRoms.isNotEmpty()) synchronized(roms) {
            missingRoms.forEach { removeRom(it, notifyChanged = false) }
            onRomsChanged()
        }
    }

    private fun findRemovableMissingRoms(candidates: List<Rom>, listedFiles: List<ListedFile>): List<Rom> {
        val listedUris = listedFiles.mapTo(HashSet()) { it.document.uri }
        return selectRemovableMissingRoms(
            roms = candidates,
            searchDirectories = settingsRepository.getRomSearchDirectories().toList(),
            isUnderDirectory = { rom, directory -> treeKey(rom.uri)?.let { it == treeKey(directory) } == true },
            // A file the listing left out is asked for itself, since a failed or partial listing must not drop a ROM
            fileExists = { it.uri in listedUris || DocumentFile.fromSingleUri(context, it.uri)?.exists() != false },
            isDirectoryAccessible = { directory ->
                DocumentFile.fromTreeUri(context, directory)?.let { it.exists() && it.canRead() } == true
            },
        )
    }

    /** The tree a search directory and its ROMs were opened from; null for anything else. */
    private fun treeKey(uri: Uri): String? {
        return if (DocumentsContract.isTreeUri(uri)) "${uri.authority}/${DocumentsContract.getTreeDocumentId(uri)}" else null
    }

    override fun invalidateRoms() {
        if (areRomsLoaded.compareAndSet(true, false)) {
            synchronized(roms) { roms.clear() }
        }

        val cacheFile = File(context.filesDir, ROM_DATA_FILE)
        if (cacheFile.isFile) {
            cacheFile.delete()
        }
    }

    /** Reads the new and changed files of [listing] into the library; an entry of another directory moves to its file here, else it stays or, if [dropsRomsOfOldDirectories], goes by [selectRemovableOldRoms]. */
    private suspend fun addListedRoms(listing: RomListing, dropsRomsOfOldDirectories: Boolean) {
        // The scan of a newer folder change waits, and it must still find the old entries
        if (!isOfCurrentDirectories(listing)) {
            return
        }
        val directoryKeys = listing.directories.mapNotNullTo(HashSet()) { treeKey(it) }
        if (synchronized(roms) { roms.none { isOutsideDirectories(it, directoryKeys) } }) {
            addScannedRoms(readChangedRomFiles(listing.files))
            return
        }

        val scannedRoms = readChangedRomFiles(listing.files).toList()
        synchronized(roms) {
            // Again, since reading the files can take minutes
            if (!isOfCurrentDirectories(listing)) {
                return
            }
            val hasMoved = moveRomsOfOldDirectories(scannedRoms, directoryKeys)
            val hasAdded = scannedRoms.count { addRom(it) } > 0
            val hasDropped = dropsRomsOfOldDirectories && dropRomsOfOldDirectories(listing, directoryKeys)
            if (hasMoved || hasAdded || hasDropped) {
                onRomsChanged()
            }
        }
    }

    private fun isOfCurrentDirectories(listing: RomListing): Boolean {
        return settingsRepository.getRomSearchDirectories().toList() == listing.directories
    }

    /** Gives the old entries and their data to the scanned files of the same games; returns whether the list changed. */
    private fun moveRomsOfOldDirectories(scannedRoms: List<Rom>, directoryKeys: Set<String>): Boolean = synchronized(roms) {
        val libraryUris = roms.mapTo(HashSet()) { it.uri }
        val movedRoms = matchMovedRoms(
            oldRoms = roms.filter { isOutsideDirectories(it, directoryKeys) },
            scannedRoms = scannedRoms.filter { it.uri !in libraryUris },
            pathOf = { filePath(it.uri).names },
        )
        movedRoms.forEach { moved ->
            val oldUri = moved.old.uri.toString()
            val newUri = moved.scanned.uri.toString()
            // In one step for a running game, and before the list is saved, so an app killed in between moves the rest again
            synchronized(movedRomUris) {
                saveStateScreenshotProvider.moveRomScreenshots(oldUri, newUri)
                luaScriptDataStore.moveHomebrewData(oldUri, newUri)
                movedRomUris.move(oldUri, newUri)
            }
            roms[roms.indexOfFirst { it.hasSameFileAsRom(moved.old) }] = carryOverUserData(moved.old, moved.scanned)
        }
        movedRoms.isNotEmpty()
    }

    private fun dropRomsOfOldDirectories(listing: RomListing, directoryKeys: Set<String>): Boolean = synchronized(roms) {
        val libraryUris = roms.mapTo(HashSet()) { it.uri }
        val (gameFiles, otherFiles) = listing.files.partition { it.document.uri in libraryUris }
        val removableUris = selectRemovableOldRoms(
            oldRoms = roms.filter { isOutsideDirectories(it, directoryKeys) },
            isListingComplete = listing.isComplete,
            hasListedGames = gameFiles.isNotEmpty(),
            unreadFileNames = otherFiles.mapNotNullTo(HashSet()) { it.document.name },
        ).mapTo(HashSet()) { it.uri }
        roms.removeAll { it.uri in removableUris }
    }

    private fun isOutsideDirectories(rom: Rom, directoryKeys: Set<String>): Boolean {
        return treeKey(rom.uri)?.let { it !in directoryKeys } == true
    }

    /** Other providers' document IDs give one meaningless name. */
    private fun filePath(uri: Uri): RomFilePath {
        return RomFilePath(uri.lastPathSegment.orEmpty(), if (DocumentsContract.isTreeUri(uri)) DocumentsContract.getTreeDocumentId(uri) else null)
    }

    private suspend fun addScannedRoms(scannedRoms: Flow<Rom>) {
        var hasUnpublishedChange = false
        var lastPublishNanos = System.nanoTime()
        scannedRoms.collect { rom ->
            if (addRom(rom)) {
                hasUnpublishedChange = true
            }
            if (hasUnpublishedChange && System.nanoTime() - lastPublishNanos >= SCAN_PUBLISH_INTERVAL_NANOS) {
                onRomsChanged()
                hasUnpublishedChange = false
                lastPublishNanos = System.nanoTime()
            }
        }
        if (hasUnpublishedChange) {
            onRomsChanged()
        }
    }

    /** Adds or updates the scanned [rom] in place without publishing; returns whether the list changed. */
    private fun addRom(rom: Rom): Boolean = synchronized(roms) {
        val existingIndex = roms.indexOfFirst { it.hasSameFileAsRom(rom) }
        if (existingIndex < 0) {
            roms.add(rom)
            movedRomUris.forget(rom.uri.toString())
            return true
        }
        val updatedRom = mergeScannedRom(roms[existingIndex], rom) ?: return false
        roms[existingIndex] = updatedRom
        return true
    }

    private fun removeRom(rom: Rom, notifyChanged: Boolean = true): Unit = synchronized(roms) {
        if (roms.removeAll { it.hasSameFileAsRom(rom) } && notifyChanged) {
            onRomsChanged()
        }
    }

    private fun onRomsChanged(): Unit = synchronized(roms) {
        // Checked before the copy, so a list from before loading finished is never queued for saving, however late the collector gets to it
        val canSave = romDataFile.canSave
        // A copy, so collectors on other threads never iterate the list while a scan changes it
        val romsCopy = ArrayList(roms)
        romsChannel.tryEmit(romsCopy)
        if (canSave) {
            romsToSave.tryEmit(romsCopy)
        }
    }

    private suspend fun loadCachedRoms() {
        scanningStatus.value = RomScanningStatus.SCANNING

        val cachedRoms = getCachedRoms()
        synchronized(roms) {
            roms.addAll(cachedRoms)
            romDataFile.allowSaves()
            // Before the listing, which can take minutes for a large or slow folder; deleted ROMs go after it
            if (cachedRoms.isNotEmpty()) {
                onRomsChanged()
            }
        }

        val oldHashes = gameHashes()
        val listing = listRomDirectories()
        removeMissingRoms(listing.files)
        // With nothing cached the library counts as loading until the folders are listed
        if (cachedRoms.isEmpty()) {
            onRomsChanged()
        }
        // Also after a restored backup, or when the app was killed during the scan of a new directory
        addListedRoms(listing, dropsRomsOfOldDirectories = false)

        scanningStatus.value = RomScanningStatus.NOT_SCANNING
        romMetadataSyncScheduler.onRomScanFinished(hasNewGames = (gameHashes() - oldHashes).isNotEmpty())
    }

    /** Tells new games from files that only moved or were read again. */
    private fun gameHashes(): Set<String> = synchronized(roms) {
        roms.mapNotNullTo(HashSet()) { rom -> rom.retroAchievementsHash.takeIf { it.isNotBlank() } }
    }

    /** Every file in the search directories, one provider query per folder; a folder whose query failed adds nothing. */
    private fun listRomDirectories(): RomListing {
        val directories = settingsRepository.getRomSearchDirectories().toList()
        val files = ArrayList<ListedFile>()
        var isComplete = true
        for (directory in directories) {
            val directoryUri = DocumentFile.fromTreeUri(context, directory)?.uri
            if (directoryUri == null || !listRomDirectory(directoryUri, 0, files)) {
                isComplete = false
            }
        }
        return RomListing(directories, files, isComplete)
    }

    /** Returns whether this folder and every folder in it could be listed. */
    private fun listRomDirectory(directoryUri: Uri, depth: Int, into: MutableList<ListedFile>): Boolean {
        val children = uriHandler.listChildren(directoryUri) ?: return false
        var isComplete = true
        for (child in children) {
            if (!child.isDirectory) {
                into.add(ListedFile(child, directoryUri))
            } else if (depth < MAX_SCAN_DEPTH && !listRomDirectory(child.uri, depth + 1, into)) {
                isComplete = false
            }
        }
        return isComplete
    }

    /** Reads the listed ROM files that are new or whose size or last change differs from the library's entry. */
    private fun readChangedRomFiles(listedFiles: List<ListedFile>): Flow<Rom> = flow {
        val libraryRoms = synchronized(roms) { roms.associateBy { it.uri } }
        for (file in listedFiles) {
            val document = file.document
            if (isRomFileUnchanged(libraryRoms[document.uri], document.size, document.lastModified)) {
                continue
            }
            val fileName = document.name ?: continue
            val processor = romFileProcessorFactory.getFileRomProcessorForFileName(fileName) ?: continue
            processor.getRomFromUri(document.uri, file.directoryUri)?.let {
                emit(it.copy(fileSize = document.size, fileLastModified = document.lastModified))
            }
        }
    }

    private fun getCachedRoms(): List<Rom> {
        val result = romDataFile.read(
            parse = { gson.fromJson<List<RomDto>?>(it, romListType) },
            toModel = { romDtos -> romDtos.map { it.toModel() } },
        )
        return when (result) {
            is RomDataRead.Missing -> emptyList()
            is RomDataRead.Loaded -> result.value
            is RomDataRead.SetAside -> {
                Log.e(TAG, "ROM data is damaged. Kept it as ${result.movedTo.name}", result.cause)
                emptyList()
            }
            is RomDataRead.Unavailable -> {
                Log.e(TAG, "Failed to read ROM data. Leaving the file as it is and not saving it until the app restarts", result.cause)
                emptyList()
            }
        }
    }

    private fun saveRomData(romData: List<Rom>) {
        try {
            romDataFile.save { output ->
                val romDtos = romData.map {
                    RomDto.fromModel(it)
                }
                output.write(gson.toJson(romDtos).toByteArray(Charsets.UTF_8))
                true
            }
        } catch (e: Exception) {
            Log.e(TAG, "Failed to save ROM data", e)
        }
    }
}