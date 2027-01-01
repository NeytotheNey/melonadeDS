package me.magnum.melonds.impl.backup

import android.content.ContextWrapper
import com.google.gson.Gson
import kotlinx.serialization.json.Json
import me.magnum.melonds.impl.FakeSharedPreferences
import me.magnum.melonds.impl.backup.SettingsBackupFormat.CONTROLLER_PROFILES_FILE
import org.junit.Assert.assertThrows
import org.junit.Test
import java.util.UUID

class SettingsBackupManagerTest {

    private val manager = SettingsBackupManager(ContextWrapper(null), FakeSharedPreferences(), Gson(), Json { ignoreUnknownKeys = true })

    private fun validateProfiles(text: String, isCurrentFormat: Boolean = true) = manager.validateDataFile(CONTROLLER_PROFILES_FILE, text, isCurrentFormat)

    @Test
    fun readableControllerProfilesPass() {
        validateProfiles("[]")
        validateProfiles("""[{"id":"${UUID.randomUUID()}","name":"Racing","inputMapper":[{"input":"A","assignment":{"type":"key","deviceId":null,"keyCode":97}}]}]""")
        validateProfiles("[]", isCurrentFormat = false)
    }

    @Test
    fun brokenControllerProfilesFail() {
        listOf("", "{}", "null", """[{"id":"no-uuid","name":"Racing","inputMapper":[]}]""", """[{"name":"Racing"}]""", "[] []").forEach { text ->
            assertThrows(text, Exception::class.java) { validateProfiles(text) }
        }
        assertThrows(Exception::class.java) { validateProfiles("{}", isCurrentFormat = false) }
    }
}
