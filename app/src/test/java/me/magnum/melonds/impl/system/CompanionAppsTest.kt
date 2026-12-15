package me.magnum.melonds.impl.system

import me.magnum.melonds.impl.system.CompanionApps.App
import org.junit.Assert.assertEquals
import org.junit.Test

class CompanionAppsTest {

    @Test
    fun theChoicesAreSortedByNameWithoutOurOwnApp() {
        val launcherEntries = listOf(App("org.maps", "maps"), App("com.us", "melonadeDS"), App("com.us", "Leaks"), App("com.dex", "dataDex"), App("com.zed", "Browser"))

        assertEquals(listOf("Browser", "dataDex", "maps"), CompanionApps.toChoices(launcherEntries, ownPackageName = "com.us").map { it.name })
    }

    @Test
    fun anAppWithSeveralLauncherEntriesIsListedOnce() {
        val launcherEntries = listOf(App("com.office", "Writer"), App("com.office", "Calculator"), App("com.dex", "dataDex"))

        assertEquals(listOf("com.dex", "com.office"), CompanionApps.toChoices(launcherEntries, ownPackageName = "com.us").map { it.packageName })
    }
}
