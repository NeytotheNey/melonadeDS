package me.magnum.melonds.domain.model

import android.net.FakeUri
import android.net.Uri
import com.google.gson.GsonBuilder
import com.google.gson.JsonDeserializer
import me.magnum.melonds.utils.UriTypeHierarchyAdapter
import org.junit.Assert.assertEquals
import org.junit.Test
import java.util.UUID

class BackgroundTest {

    private val writeGson = GsonBuilder().registerTypeHierarchyAdapter(Uri::class.java, UriTypeHierarchyAdapter()).create()

    // Uri.parse is a stub in local tests, so reading can't use the app's adapter
    private val readGson = GsonBuilder()
        .registerTypeHierarchyAdapter(Uri::class.java, JsonDeserializer<Uri> { json, _, _ -> FakeUri(json.asString) })
        .create()

    private val id = UUID.fromString("8a3c5b0e-2f4d-4e61-9a8b-1c2d3e4f5a6b")
    private val uri = "content://media/picked/1"
    private val fullNameJson = """{"id":"$id","name":"Beach","uri":"$uri"}"""

    private fun assertReads(json: String) {
        val background = readGson.fromJson(json, Background::class.java)

        assertEquals(id, background.id)
        assertEquals("Beach", background.name)
        assertEquals(uri, background.uri.toString())
    }

    @Test
    fun readsTheFullNames() = assertReads(fullNameJson)

    @Test
    fun readsTheNamesOfThe100Release() = assertReads("""{"a":"$id","b":"Beach","c":"$uri"}""")

    @Test
    fun writesTheFullNames() {
        assertEquals(fullNameJson, writeGson.toJson(Background(id, "Beach", FakeUri(uri))))
    }
}
