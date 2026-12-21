package me.magnum.melonds.impl

import android.content.Context
import android.util.Log
import com.google.gson.Gson
import com.google.gson.reflect.TypeToken
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.onStart
import kotlinx.coroutines.flow.takeWhile
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import me.magnum.melonds.R
import me.magnum.melonds.common.Deletable
import me.magnum.melonds.common.filterNotDeleted
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.repositories.LayoutsRepository
import me.magnum.melonds.impl.SettingsBackupFormat.GBA_LAYOUTS_FILE
import me.magnum.melonds.impl.SettingsBackupFormat.LAYOUTS_FILE
import me.magnum.melonds.impl.dtos.layout.LayoutConfigurationDto
import me.magnum.melonds.utils.writeFileAtomically
import java.io.File
import java.lang.reflect.Type
import java.util.UUID

class InternalLayoutsRepository internal constructor(
    private val context: Context,
    private val gson: Gson,
    // Passed in by the unit test, which has no string resources
    private val defaultLayoutName: () -> String,
) : LayoutsRepository {
    constructor(context: Context, gson: Gson) : this(context, gson, { context.getString(R.string.default_layout_name) })

    companion object {
        private const val TAG = "LayoutsRepository"
        private val layoutListType: Type = object : TypeToken<List<LayoutConfigurationDto>>(){}.type
    }

    private val layoutsLoadLock = Mutex()
    private var areLayoutsLoaded = false
    private val layouts = MutableStateFlow<List<Deletable<LayoutConfiguration>>>(emptyList())

    private val mGlobalLayoutPlaceholder by lazy {
        LayoutConfiguration(
            null,
            context.getString(R.string.use_global_layout),
            LayoutConfiguration.LayoutType.DEFAULT,
            LayoutConfiguration.LayoutOrientation.FOLLOW_SYSTEM,
            false,
            0,
            emptyMap(),
        )
    }

    override fun getLayouts(system: RomSystem): Flow<List<LayoutConfiguration>> {
        return layouts
            .onStart { ensureLayoutsAreLoaded() }
            .map { all -> all.filterNotDeleted().filter { it.system == system } }
    }

    override suspend fun getLayout(id: UUID): LayoutConfiguration? {
        ensureLayoutsAreLoaded()
        return layouts.value.firstOrNull { !it.isDeleted && it.data.id == id }?.data
    }

    override suspend fun deleteLayout(layout: LayoutConfiguration) {
        ensureLayoutsAreLoaded()
        val layoutToDelete = layouts.value.find { !it.isDeleted && it.data.id == layout.id }
        if (layoutToDelete != null) {
            layouts.update {
                val layoutIndex = it.indexOf(layoutToDelete)
                it.toMutableList().apply {
                    set(layoutIndex, layoutToDelete.copy(isDeleted = true))
                }
            }
            saveLayouts(layoutToDelete.data.system)
        }
    }

    override fun getGlobalLayoutPlaceholder(): LayoutConfiguration {
        return mGlobalLayoutPlaceholder
    }

    override fun observeLayout(id: UUID): Flow<LayoutConfiguration> {
        return layouts
            .onStart { ensureLayoutsAreLoaded() }
            .map { layouts -> layouts.firstOrNull { !it.isDeleted && it.data.id == id }?.data }
            .takeWhile { it != null }
            .filterNotNull()
    }

    override suspend fun saveLayout(layout: LayoutConfiguration) {
        ensureLayoutsAreLoaded()
        if (layout.id == null) {
            val newLayout = layout.copy(
                id = UUID.randomUUID()
            )
            layouts.update {
                it.toMutableList().apply {
                    add(Deletable(newLayout, false))
                }
            }
        } else {
            val index = layouts.value.indexOfFirst { it.data.id == layout.id }
            layouts.update {
                it.toMutableList().apply {
                    if (index >= 0) {
                        // Replace existing
                        set(index, Deletable(layout, false))
                    } else {
                        // Add new one
                        add(Deletable(layout, false))
                    }
                }
            }
        }
        saveLayouts(layout.system)
    }

    private suspend fun ensureLayoutsAreLoaded() = withContext(Dispatchers.IO) {
        layoutsLoadLock.withLock {
            if (areLayoutsLoaded) {
                return@withLock
            } else {
                layouts.value = RomSystem.entries.flatMap { system ->
                    listOf(buildDefaultLayout(system)) + loadLayouts(system)
                }.map { Deletable(it, false) }
                areLayoutsLoaded = true
            }
        }
    }

    // GBA layouts have their own file, so a build that can't read GBA buttons never rewrites the DS layouts without them
    private fun layoutsFile(system: RomSystem): File {
        val fileName = when (system) {
            RomSystem.DS -> LAYOUTS_FILE
            RomSystem.GBA -> GBA_LAYOUTS_FILE
        }
        return File(context.filesDir, fileName)
    }

    private fun loadLayouts(system: RomSystem): List<LayoutConfiguration> {
        val dataFile = layoutsFile(system)
        if (!dataFile.isFile) {
            return emptyList()
        }

        return try {
            val layouts = dataFile.reader().use { reader ->
                gson.fromJson<List<LayoutConfigurationDto>>(reader, layoutListType)
            }?.map {
                it.toModel().copy(system = system)
            }
            layouts ?: emptyList()
        } catch (e: Exception) {
            Log.e(TAG, "Failed to load the layouts of ${dataFile.name}", e)
            emptyList()
        }
    }

    private suspend fun saveLayouts(system: RomSystem) = withContext(Dispatchers.IO) {
        val dataFile = layoutsFile(system)

        try {
            val customLayoutsDtos = layouts.value.mapNotNull {
                // Exclude deleted and default layouts. They shouldn't be saved
                if (it.isDeleted || it.data.type == LayoutConfiguration.LayoutType.DEFAULT || it.data.system != system) {
                    null
                } else {
                    LayoutConfigurationDto.fromModel(it.data)
                }
            }
            val layoutsJson = gson.toJson(customLayoutsDtos)

            // A killed write must not leave a damaged file, which would load as no layouts and be saved over
            writeFileAtomically(dataFile) { output ->
                output.write(layoutsJson.toByteArray(Charsets.UTF_8))
                true
            }
        } catch (e: Exception) {
            e.printStackTrace()
        }
    }

    private fun buildDefaultLayout(system: RomSystem): LayoutConfiguration {
        return LayoutConfiguration(
            id = LayoutConfiguration.defaultId(system),
            name = defaultLayoutName(),
            type = LayoutConfiguration.LayoutType.DEFAULT,
            orientation = LayoutConfiguration.LayoutOrientation.FOLLOW_SYSTEM,
            useCustomOpacity = false,
            opacity = 50,
            layoutVariants = emptyMap(),
            system = system,
        )
    }
}