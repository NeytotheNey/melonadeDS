package me.magnum.melonds.domain.services

import me.magnum.melonds.impl.roms.processors.RomFileProcessorFactory
import me.magnum.melonds.common.UriPermissionManager
import me.magnum.melonds.domain.model.ConfigurationDirResult
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.dsinand.OpenDSiNandResult
import me.magnum.melonds.domain.model.emulator.validation.FirmwareLaunchPreconditionCheckResult
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.withContext
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.repositories.RomsRepository
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.domain.model.emulator.validation.RomLaunchPreconditionCheckResult
import me.magnum.melonds.domain.model.rom.config.RuntimeConsoleType
import me.magnum.melonds.domain.repositories.SettingsRepository
import java.nio.ByteBuffer
import java.nio.ByteOrder

class EmulatorLaunchPreconditionChecker(
    private val configurationDirectoryVerifier: ConfigurationDirectoryVerifier,
    private val romFileProcessorFactory: RomFileProcessorFactory,
    private val dsiNandManager: DSiNandManager,
    private val settingsRepository: SettingsRepository,
    private val romsRepository: RomsRepository,
    private val uriPermissionManager: UriPermissionManager,
) {

    suspend fun checkRomLaunchPreconditions(rom: Rom): RomLaunchPreconditionCheckResult {
        findSaveFileClash(rom)?.let {
            return RomLaunchPreconditionCheckResult.SaveFileShared(it.fileName)
        }

        // A GBA game needs no DS BIOS, firmware or NAND
        if (rom.system == RomSystem.GBA) {
            return RomLaunchPreconditionCheckResult.Success(rom)
        }

        if (rom.isDsiWareTitle) {
            val dsiWareCheckResult = checkDsiWarePreconditions(rom)
            if (dsiWareCheckResult !is RomLaunchPreconditionCheckResult.Success) {
                return dsiWareCheckResult
            }
        }

        val configurationDirResult = getRomConfigurationDirectoryResult(rom)
        if (configurationDirResult.status != ConfigurationDirResult.Status.VALID) {
            return RomLaunchPreconditionCheckResult.BiosConfigurationIncorrect(configurationDirResult)
        }

        return RomLaunchPreconditionCheckResult.Success(rom)
    }

    fun checkFirmwareLaunchPreconditions(consoleType: ConsoleType): FirmwareLaunchPreconditionCheckResult {
        val configurationDirResult = configurationDirectoryVerifier.checkConsoleConfigurationDirectory(consoleType)
        if (configurationDirResult.status != ConfigurationDirResult.Status.VALID) {
            return FirmwareLaunchPreconditionCheckResult.BiosConfigurationIncorrect(configurationDirResult)
        }

        return FirmwareLaunchPreconditionCheckResult.Success(consoleType)
    }

    private suspend fun checkDsiWarePreconditions(rom: Rom): RomLaunchPreconditionCheckResult {
        // Off the main thread, since a zipped ROM's header can wait for another ROM's extraction
        val romInfo = withContext(Dispatchers.IO) { romFileProcessorFactory.getFileRomProcessorForDocument(rom.uri)?.getRomInfo(rom) }

        if (romInfo == null) {
            // The start goes on to the emulator screen, which fails to load the ROM and offers to choose its folder again
            if (uriPermissionManager.isRomFolderAccessLost(rom)) {
                return RomLaunchPreconditionCheckResult.Success(rom)
            }
            return RomLaunchPreconditionCheckResult.DSiWareTitleValidationFailed(RomLaunchPreconditionCheckResult.DSiWareTitleValidationFailed.Reason.RomParseError)
        }

        val openNandResult = dsiNandManager.openNand()
        if (openNandResult.isFailure()) {
            return RomLaunchPreconditionCheckResult.DSiWareTitleValidationFailed(RomLaunchPreconditionCheckResult.DSiWareTitleValidationFailed.Reason.NandError)
        }

        // The DSi title ID is equal to the game code, but parsed as a Long in big-endian
        val dsiTitleIdByteData = romInfo.gameCode.encodeToByteArray()
        val dsiTitleId = ByteBuffer.wrap(dsiTitleIdByteData).order(ByteOrder.BIG_ENDIAN).getInt().toLong()
        val isTitleInstalled = dsiNandManager.listTitles().any { it.titleId == dsiTitleId }
        dsiNandManager.closeNand()

        if (!isTitleInstalled) {
            return RomLaunchPreconditionCheckResult.DSiWareTitleValidationFailed(RomLaunchPreconditionCheckResult.DSiWareTitleValidationFailed.Reason.TitleNotInstalled)
        }

        return RomLaunchPreconditionCheckResult.Success(rom)
    }

    /** The library ROM of the other system that would use the same .sav as [rom] (SaveFileClash), if any. */
    private suspend fun findSaveFileClash(rom: Rom): Rom? {
        val candidates = romsRepository.getRoms().first().filter {
            it.system != rom.system && !it.hasSameFileAsRom(rom) && SaveFileClash.hasSameSaveName(it.fileName, rom.fileName)
        }
        if (candidates.isEmpty()) {
            return null
        }

        // Until the first scan has listed the folders, the library can still hold a ROM that was deleted or renamed
        val existingCandidates = candidates - romsRepository.findMissingRoms(candidates).toSet()
        val game = toSaveFileUser(rom)
        val clash = SaveFileClash.findClash(game, existingCandidates.map { toSaveFileUser(it) }) ?: return null
        return existingCandidates.firstOrNull { it.fileName == clash.fileName && it.system == clash.system }
    }

    private fun toSaveFileUser(rom: Rom): SaveFileClash.SaveFileUser {
        // A folder that can't be worked out leaves the ROM out of the rule; SramProvider reports the real problem at launch
        val saveDirectory = try {
            settingsRepository.getSaveFileDirectory(rom).toString()
        } catch (e: Exception) {
            DebugLog.warn(DebugLog.TAG, "No save folder for ${rom.fileName}", e)
            null
        }
        return SaveFileClash.SaveFileUser(rom.fileName, rom.system, saveDirectory)
    }

    private fun getRomConfigurationDirectoryResult(rom: Rom): ConfigurationDirResult {
        val willUseInternalFirmware = !settingsRepository.useCustomBios() && rom.config.runtimeConsoleType == RuntimeConsoleType.DEFAULT
        if (willUseInternalFirmware) {
            return ConfigurationDirResult(ConsoleType.DS, ConfigurationDirResult.Status.VALID, emptyArray(), emptyArray())
        }

        val romTargetConsoleType = rom.config.runtimeConsoleType.targetConsoleType ?: settingsRepository.getDefaultConsoleType()
        return configurationDirectoryVerifier.checkConsoleConfigurationDirectory(romTargetConsoleType)
    }
}