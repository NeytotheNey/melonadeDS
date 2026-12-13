package me.magnum.melonds.domain.model.emulator.validation

import me.magnum.melonds.domain.model.ConfigurationDirResult
import me.magnum.melonds.domain.model.rom.Rom

sealed class RomLaunchPreconditionCheckResult {
    data class Success(val rom: Rom) : RomLaunchPreconditionCheckResult()
    data class DSiWareTitleValidationFailed(val reason: Reason) : RomLaunchPreconditionCheckResult() {
        sealed class Reason {
            object NandError : Reason()
            object RomParseError : Reason()
            object TitleNotInstalled : Reason()
        }
    }
    /** [otherRomFileName], of the other system, already uses the .sav this ROM would use. */
    data class SaveFileShared(val otherRomFileName: String) : RomLaunchPreconditionCheckResult()
    data class BiosConfigurationIncorrect(val configurationDirectoryResult: ConfigurationDirResult) : RomLaunchPreconditionCheckResult()
}