package me.magnum.melonds.ui.settings

import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.ui.settings.fragments.CompanionPreferencesFragment
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.w3c.dom.Element
import java.io.File
import javax.xml.parsers.DocumentBuilderFactory

/** Checks which settings are on which page, by the preference XML. */
class SettingsPagesTest {

    // Gradle runs unit tests from the module directory; the fallback is for a runner started from the project root
    private val xmlDir = listOf(File("src/main/res/xml"), File("app/src/main/res/xml")).first { it.isDirectory }

    private fun attributes(file: File, name: String): List<String> {
        val elements = DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(file).getElementsByTagName("*")
        return (0 until elements.length).map { (elements.item(it) as Element).getAttribute(name) }.filter { it.isNotEmpty() }
    }

    @Test
    fun everyPageThatARowOpensExists() {
        val pages = xmlDir.listFiles { file -> file.name.startsWith("pref_") }!!.flatMap { attributes(it, "android:fragment") + attributes(it, "app:fragment") }

        assertTrue(CompanionPreferencesFragment::class.java.name in pages)
        pages.forEach { Class.forName(it, false, javaClass.classLoader) }
    }

    @Test
    fun theCompanionPageHasItsSettingsAlone() {
        val companionKeys = listOf(PreferenceKeys.GAME_PANELS, PreferenceKeys.COMPANION_APP, PreferenceKeys.COVER_MASCOT)

        assertEquals(companionKeys, attributes(File(xmlDir, "pref_companion.xml"), "android:key"))
        assertTrue(attributes(File(xmlDir, "pref_appearance.xml"), "android:key").none { it in companionKeys })
        assertTrue(PreferenceKeys.GBA_GAME_SCREEN in attributes(File(xmlDir, "pref_appearance.xml"), "android:key"))
    }
}
