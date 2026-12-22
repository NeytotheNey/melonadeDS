package me.magnum.melonds.impl.layout

import android.content.ContextWrapper
import com.google.gson.Gson
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.runBlocking
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.rom.RomSystem
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File
import java.util.UUID

class InternalLayoutsRepositoryTest {

    @get:Rule
    val tempFolder = TemporaryFolder()

    private val filesDir by lazy { tempFolder.newFolder("files") }
    private val dsFile by lazy { File(filesDir, "layouts.json") }
    private val gbaFile by lazy { File(filesDir, "gba_layouts.json") }

    // Only filesDir is used, so the rest of the Context can stay stubbed
    private val context by lazy {
        object : ContextWrapper(null) {
            override fun getFilesDir(): File = this@InternalLayoutsRepositoryTest.filesDir
        }
    }

    private val gson = Gson()
    private fun repository() = InternalLayoutsRepository(context, gson) { "Default" }

    private val savedDsId = UUID.randomUUID()
    // Written as an older build wrote it, with no system field
    private val savedDsJson = """[{"id":"$savedDsId","name":"Saved","type":"CUSTOM","orientation":"FOLLOW_SYSTEM","useCustomOpacity":false,"opacity":50,"layoutVariants":[]}]"""

    private fun custom(system: RomSystem) = LayoutConfiguration.newCustom(system).copy(id = UUID.randomUUID(), name = "Custom")

    @Test
    fun existingLayoutsFileReadsAsDs() = runBlocking {
        dsFile.writeText(savedDsJson)

        val layout = repository().getLayout(savedDsId)

        assertEquals(RomSystem.DS, layout?.system)
    }

    @Test
    fun savingGbaLayoutWritesOnlyTheGbaFile() = runBlocking {
        dsFile.writeText(savedDsJson)
        val dsBytes = dsFile.readBytes()
        val gbaLayout = custom(RomSystem.GBA)

        repository().saveLayout(gbaLayout)

        assertArrayEquals(dsBytes, dsFile.readBytes())
        assertTrue(gbaFile.readText().contains(gbaLayout.id.toString()))
        // A fresh repository reads it back from its file as GBA
        assertEquals(RomSystem.GBA, repository().getLayout(gbaLayout.id!!)?.system)
    }

    @Test
    fun resavedDsLayoutWritesTheSameBytes() = runBlocking {
        dsFile.writeText(savedDsJson)
        val repository = repository()

        repository.saveLayout(repository.getLayout(savedDsId)!!)

        assertEquals(savedDsJson, dsFile.readText())
    }

    @Test
    fun savingDsLayoutCreatesNoGbaFile() = runBlocking {
        repository().saveLayout(custom(RomSystem.DS))

        assertFalse(gbaFile.exists())
    }

    @Test
    fun defaultsAreNotWritten() = runBlocking {
        val repository = repository()
        repository.saveLayout(custom(RomSystem.DS))
        repository.saveLayout(custom(RomSystem.GBA))

        val defaultIds = listOf(LayoutConfiguration.DEFAULT_ID, LayoutConfiguration.DEFAULT_GBA_ID).map { it.toString() }
        listOf(dsFile, gbaFile).forEach { file ->
            defaultIds.forEach { assertFalse(file.readText().contains(it)) }
        }
    }

    @Test
    fun listsHoldOnlyTheirSystem() = runBlocking {
        val repository = repository()
        val dsLayout = custom(RomSystem.DS)
        val gbaLayout = custom(RomSystem.GBA)
        repository.saveLayout(dsLayout)
        repository.saveLayout(gbaLayout)

        val dsIds = repository.getLayouts(RomSystem.DS).first().map { it.id }
        val gbaIds = repository.getLayouts(RomSystem.GBA).first().map { it.id }

        assertEquals(listOf(LayoutConfiguration.DEFAULT_ID, dsLayout.id), dsIds)
        assertEquals(listOf(LayoutConfiguration.DEFAULT_GBA_ID, gbaLayout.id), gbaIds)
    }

    @Test
    fun gbaLayoutCanBeFoundAndDeleted() = runBlocking {
        dsFile.writeText(savedDsJson)
        val dsBytes = dsFile.readBytes()
        val repository = repository()
        val gbaLayout = custom(RomSystem.GBA)
        repository.saveLayout(gbaLayout)

        assertNotNull(repository.getLayout(gbaLayout.id!!))
        repository.deleteLayout(gbaLayout)

        assertNull(repository.getLayout(gbaLayout.id!!))
        assertEquals("[]", gbaFile.readText())
        assertArrayEquals(dsBytes, dsFile.readBytes())
    }
}
