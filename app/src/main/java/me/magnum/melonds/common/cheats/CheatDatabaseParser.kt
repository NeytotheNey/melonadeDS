package me.magnum.melonds.common.cheats

import me.magnum.melonds.utils.ProgressTrackerInputStream

interface CheatDatabaseParser {
    fun parseCheatDatabase(databaseStream: ProgressTrackerInputStream, parseListener: CheatDatabaseParserListener)
}