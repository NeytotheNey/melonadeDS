package me.magnum.melonds.impl.emulator

open class SramLoadException(message: String) : Exception(message)

/** The ROM's folder lists as empty or a new .sav came out renamed, so the folder is hidden and the game doesn't start. */
class RomFolderUnreadableException(message: String) : SramLoadException(message)
