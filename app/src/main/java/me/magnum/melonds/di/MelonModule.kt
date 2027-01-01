package me.magnum.melonds.di

import android.content.Context
import android.content.SharedPreferences
import android.os.Build
import android.os.Vibrator
import androidx.core.content.getSystemService
import com.google.gson.Gson
import dagger.Module
import dagger.Provides
import dagger.hilt.InstallIn
import dagger.hilt.android.qualifiers.ApplicationContext
import dagger.hilt.components.SingletonComponent
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.serialization.json.Json
import me.magnum.melonds.impl.roms.processors.RomFileProcessorFactory
import me.magnum.melonds.impl.uridelegates.UriHandler
import me.magnum.melonds.common.UriPermissionManager
import me.magnum.melonds.common.vibration.Api26VibratorDelegate
import me.magnum.melonds.common.vibration.TouchVibrator
import me.magnum.melonds.database.MelonDatabase
import me.magnum.melonds.database.daos.LibretroGameDao
import me.magnum.melonds.database.daos.RAGameMetadataDao
import me.magnum.melonds.database.daos.RetroAchievementsDao
import me.magnum.melonds.domain.repositories.*
import me.magnum.melonds.domain.services.ConfigurationDirectoryVerifier
import me.magnum.melonds.domain.services.DSiNandManager
import me.magnum.melonds.domain.services.EmulatorLaunchPreconditionChecker
import me.magnum.melonds.impl.dsi.AndroidDSiNandManager
import me.magnum.melonds.impl.*
import me.magnum.melonds.impl.backgrounds.BackgroundThumbnailProvider
import me.magnum.melonds.impl.backgrounds.InternalBackgroundsRepository
import me.magnum.melonds.impl.backup.SettingsBackupManager
import me.magnum.melonds.impl.cheats.RoomCheatsRepository
import me.magnum.melonds.impl.diagnostics.DebugLogRecorder
import me.magnum.melonds.impl.dsi.FileSystemConfigurationDirectoryVerifier
import me.magnum.melonds.impl.dsi.NusDSiWareMetadataRepository
import me.magnum.melonds.impl.emulator.ContentSaveFiles
import me.magnum.melonds.impl.emulator.SaveBackupManager
import me.magnum.melonds.impl.emulator.SaveFileWriter
import me.magnum.melonds.impl.emulator.SramProvider
import me.magnum.melonds.impl.diagnostics.ExitReasonReporter
import me.magnum.melonds.impl.diagnostics.LogFolder
import me.magnum.melonds.impl.diagnostics.PerformanceLogger
import me.magnum.melonds.impl.input.ControllerConfigurationFactory
import me.magnum.melonds.impl.input.DefaultControllerConfigurationFactory
import me.magnum.melonds.impl.input.InternalControllerProfilesRepository
import me.magnum.melonds.impl.layout.DeviceLayoutDisplayMapper
import me.magnum.melonds.impl.layout.DefaultLayoutProvider
import me.magnum.melonds.impl.layout.InternalLayoutsRepository
import me.magnum.melonds.impl.layout.ScreenUnitsConverter
import me.magnum.melonds.impl.layout.UILayoutProvider
import me.magnum.melonds.impl.layout.devicemapper.AynThorLayoutDisplayMapper
import me.magnum.melonds.impl.layout.devicemapper.DefaultLayoutDisplayMapper
import me.magnum.melonds.impl.lua.LuaScriptDataStore
import me.magnum.melonds.impl.lua.LuaScriptStorage
import me.magnum.melonds.impl.retroachievements.AndroidRetroAchievementsRepository
import me.magnum.melonds.impl.libretro.LibretroArtStore
import me.magnum.melonds.impl.retroachievements.RetroAchievementsArtStore
import me.magnum.melonds.impl.retroachievements.RomMetadataSyncScheduler
import me.magnum.melonds.impl.retroachievements.RoomRomMetadataRepository
import me.magnum.melonds.impl.roms.processors.Api24RomFileProcessorFactory
import me.magnum.melonds.impl.roms.FileSystemRomsRepository
import me.magnum.melonds.impl.roms.GbaExpandGames
import me.magnum.melonds.impl.roms.GbaRomHashCache
import me.magnum.melonds.impl.roms.NdsRomCache
import me.magnum.melonds.impl.roms.RomIconProvider
import me.magnum.melonds.impl.savestates.FileSystemSaveStatesRepository
import me.magnum.melonds.impl.savestates.SaveStateScreenshotProvider
import me.magnum.melonds.impl.roms.MovedRomUris
import me.magnum.melonds.ui.romdetails.RomDetailsUiMapper
import me.magnum.rcheevosapi.RAApi
import me.magnum.rcheevosapi.RAUserAuthStore
import java.io.File
import javax.inject.Singleton

@Module
@InstallIn(SingletonComponent::class)
object MelonModule {

    @Provides
    fun provideControllerConfigurationFactory(): ControllerConfigurationFactory {
        return DefaultControllerConfigurationFactory()
    }

    @Provides
    @Singleton
    fun provideSettingsRepository(@ApplicationContext context: Context, sharedPreferences: SharedPreferences, controllerConfigurationFactory: ControllerConfigurationFactory, json: Json, uriHandler: UriHandler): SettingsRepository {
        return SharedPreferencesSettingsRepository(context, sharedPreferences, controllerConfigurationFactory, json, uriHandler, CoroutineScope(Dispatchers.IO))
    }

    @Provides
    @Singleton
    fun provideControllerProfilesRepository(@ApplicationContext context: Context, json: Json): ControllerProfilesRepository {
        return InternalControllerProfilesRepository(context, json)
    }

    @Provides
    @Singleton
    fun provideLogFolder(@ApplicationContext context: Context, settingsRepository: SettingsRepository): LogFolder {
        return LogFolder(context, settingsRepository)
    }

    @Provides
    @Singleton
    fun providePerformanceLogger(@ApplicationContext context: Context, settingsRepository: SettingsRepository, logFolder: LogFolder): PerformanceLogger {
        return PerformanceLogger(context, settingsRepository, logFolder)
    }

    @Provides
    @Singleton
    fun provideExitReasonReporter(@ApplicationContext context: Context, sharedPreferences: SharedPreferences, logFolder: LogFolder): ExitReasonReporter {
        return ExitReasonReporter(context, sharedPreferences, logFolder)
    }

    @Provides
    @Singleton
    fun provideDebugLogRecorder(@ApplicationContext context: Context, settingsRepository: SettingsRepository, logFolder: LogFolder, exitReasonReporter: ExitReasonReporter): DebugLogRecorder {
        return DebugLogRecorder(context, settingsRepository, logFolder, exitReasonReporter)
    }

    @Provides
    @Singleton
    fun provideSettingsBackupManager(@ApplicationContext context: Context, sharedPreferences: SharedPreferences, gson: Gson, json: Json): SettingsBackupManager {
        return SettingsBackupManager(context, sharedPreferences, gson, json)
    }

    @Provides
    @Singleton
    fun provideRomsRepository(
        @ApplicationContext context: Context,
        gson: Gson,
        settingsRepository: SettingsRepository,
        romFileProcessorFactory: RomFileProcessorFactory,
        romMetadataSyncScheduler: RomMetadataSyncScheduler,
        uriHandler: UriHandler,
        saveStateScreenshotProvider: SaveStateScreenshotProvider,
        luaScriptDataStore: LuaScriptDataStore,
        movedRomUris: MovedRomUris,
    ): RomsRepository {
        return FileSystemRomsRepository(
            context,
            gson,
            settingsRepository,
            romFileProcessorFactory,
            romMetadataSyncScheduler,
            uriHandler,
            saveStateScreenshotProvider,
            luaScriptDataStore,
            movedRomUris,
        )
    }

    @Provides
    @Singleton
    fun provideMovedRomUris(): MovedRomUris {
        return MovedRomUris()
    }

    @Provides
    @Singleton
    fun provideRomMetadataRepository(
        gameMetadataDao: RAGameMetadataDao,
        libretroGameDao: LibretroGameDao,
        artStore: RetroAchievementsArtStore,
        libretroArtStore: LibretroArtStore,
        romsRepository: RomsRepository,
    ): RomMetadataRepository {
        return RoomRomMetadataRepository(gameMetadataDao, libretroGameDao, artStore, libretroArtStore, romsRepository)
    }

    @Provides
    @Singleton
    fun provideCheatsRepository(@ApplicationContext context: Context, database: MelonDatabase): CheatsRepository {
        return RoomCheatsRepository(context, database)
    }

    @Provides
    @Singleton
    fun provideNdsRomCache(@ApplicationContext context: Context, settingsRepository: SettingsRepository): NdsRomCache {
        return NdsRomCache(context, settingsRepository)
    }

    @Provides
    @Singleton
    fun provideLayoutsRepository(@ApplicationContext context: Context, gson: Gson): LayoutsRepository {
        return InternalLayoutsRepository(context, gson)
    }

    @Provides
    @Singleton
    fun provideBackgroundsRepository(
        @ApplicationContext context: Context,
        gson: Gson,
        backgroundThumbnailProvider: BackgroundThumbnailProvider,
    ): BackgroundRepository {
        return InternalBackgroundsRepository(context, gson, backgroundThumbnailProvider)
    }

    @Provides
    @Singleton
    fun provideSaveStatesRepository(settingsRepository: SettingsRepository, saveStateScreenshotProvider: SaveStateScreenshotProvider, uriHandler: UriHandler): SaveStatesRepository {
        return FileSystemSaveStatesRepository(settingsRepository, saveStateScreenshotProvider, uriHandler)
    }

    @Provides
    @Singleton
    fun provideDSiWareMetadataRepository(): DSiWareMetadataRepository {
        return NusDSiWareMetadataRepository()
    }

    @Provides
    @Singleton
    fun provideRetroAchievementsRepository(
        raApi: RAApi,
        retroAchievementsDao: RetroAchievementsDao,
        raUserAuthStore: RAUserAuthStore,
        sharedPreferences: SharedPreferences,
        @ApplicationContext context: Context,
    ): RetroAchievementsRepository {
        return AndroidRetroAchievementsRepository(raApi, retroAchievementsDao, raUserAuthStore, sharedPreferences, context)
    }

    @Provides
    @Singleton
    fun provideConfigurationDirectoryVerifier(@ApplicationContext context: Context, settingsRepository: SettingsRepository): ConfigurationDirectoryVerifier {
        return FileSystemConfigurationDirectoryVerifier(context, settingsRepository)
    }

    @Provides
    @Singleton
    fun provideFileRomProcessorFactory(@ApplicationContext context: Context, uriHandler: UriHandler, ndsRomCache: NdsRomCache, json: Json): RomFileProcessorFactory {
        val gbaHashCache = GbaRomHashCache(json, File(context.filesDir, "gba_rom_hashes.json"))
        return Api24RomFileProcessorFactory(context, uriHandler, ndsRomCache, gbaHashCache)
    }

    @Provides
    @Singleton
    fun provideGbaExpandGames(@ApplicationContext context: Context, uriHandler: UriHandler, romFileProcessorFactory: RomFileProcessorFactory, json: Json): GbaExpandGames {
        return GbaExpandGames(uriHandler, romFileProcessorFactory, json, File(context.filesDir, "gba_rom_crc32s.json"))
    }

    @Provides
    @Singleton
    fun provideRomIconProvider(@ApplicationContext context: Context, romFileProcessorFactory: RomFileProcessorFactory): RomIconProvider {
        return RomIconProvider(context, romFileProcessorFactory)
    }

    @Provides
    @Singleton
    fun provideSaveStateScreenshotProvider(@ApplicationContext context: Context, movedRomUris: MovedRomUris): SaveStateScreenshotProvider {
        return SaveStateScreenshotProvider(context, movedRomUris)
    }

    @Provides
    @Singleton
    fun provideBackgroundThumbnailProvider(@ApplicationContext context: Context): BackgroundThumbnailProvider {
        return BackgroundThumbnailProvider(context)
    }

    @Provides
    @Singleton
    fun provideTouchVibrator(@ApplicationContext context: Context, settingsRepository: SettingsRepository): TouchVibrator {
        val vibrator = context.getSystemService<Vibrator>()!!
        return TouchVibrator(Api26VibratorDelegate(vibrator), settingsRepository)
    }

    @Provides
    @Singleton
    fun provideScreenUnitsConverter(@ApplicationContext context: Context): ScreenUnitsConverter {
        return ScreenUnitsConverter(context)
    }

    @Provides
    @Singleton
    fun provideDeviceLayoutDisplayMapper(@ApplicationContext context: Context): DeviceLayoutDisplayMapper {
        return if (Build.MANUFACTURER == "AYN" && Build.MODEL == "AYN Thor") {
            AynThorLayoutDisplayMapper(context)
        } else {
            DefaultLayoutDisplayMapper(context)
        }
    }

    @Provides
    @Singleton
    fun provideDefaultLayoutBuilder(@ApplicationContext context: Context, screenUnitsConverter: ScreenUnitsConverter): DefaultLayoutProvider {
        return DefaultLayoutProvider(context, screenUnitsConverter)
    }

    @Provides
    fun provideUILayoutProvider(defaultLayoutProvider: DefaultLayoutProvider): UILayoutProvider {
        return UILayoutProvider(defaultLayoutProvider)
    }

    @Provides
    @Singleton
    fun provideDSiNandManager(
        @ApplicationContext context: Context,
        settingsRepository: SettingsRepository,
        dSiWareMetadataRepository: DSiWareMetadataRepository,
        configurationDirectoryVerifier: ConfigurationDirectoryVerifier
    ): DSiNandManager {
        return AndroidDSiNandManager(context, settingsRepository, dSiWareMetadataRepository, configurationDirectoryVerifier)
    }

    @Provides
    @Singleton
    fun provideLuaScriptStorage(@ApplicationContext context: Context): LuaScriptStorage {
        return LuaScriptStorage(context)
    }

    @Provides
    @Singleton
    fun provideLuaScriptDataStore(@ApplicationContext context: Context, movedRomUris: MovedRomUris): LuaScriptDataStore {
        return LuaScriptDataStore(context, movedRomUris)
    }

    @Provides
    @Singleton
    fun provideSramProvider(settingsRepository: SettingsRepository, uriHandler: UriHandler): SramProvider {
        return SramProvider(settingsRepository, uriHandler)
    }

    @Provides
    @Singleton
    fun provideSaveBackupManager(
        @ApplicationContext context: Context,
        uriHandler: UriHandler,
        sramProvider: SramProvider,
        settingsRepository: SettingsRepository,
        movedRomUris: MovedRomUris,
        saveFileWriter: SaveFileWriter,
    ): SaveBackupManager {
        return SaveBackupManager(context, uriHandler, sramProvider, settingsRepository, movedRomUris, saveFileWriter)
    }

    @Provides
    @Singleton
    fun provideSaveFileWriter(@ApplicationContext context: Context): SaveFileWriter {
        // Not in a cloud backup, as a journal is only worth something beside its save
        return SaveFileWriter(File(context.noBackupFilesDir, "save-journals"), ContentSaveFiles(context))
    }

    @Provides
    @Singleton
    fun provideRomDetailsUiMapper(@ApplicationContext context: Context, layoutsRepository: LayoutsRepository): RomDetailsUiMapper {
        return RomDetailsUiMapper(context, layoutsRepository)
    }

    @Provides
    fun provideRomLaunchPreconditionChecker(
        configurationDirectoryVerifier: ConfigurationDirectoryVerifier,
        romFileProcessorFactory: RomFileProcessorFactory,
        dsiNandManager: DSiNandManager,
        settingsRepository: SettingsRepository,
        romsRepository: RomsRepository,
        uriPermissionManager: UriPermissionManager,
    ): EmulatorLaunchPreconditionChecker {
        return EmulatorLaunchPreconditionChecker(
            configurationDirectoryVerifier = configurationDirectoryVerifier,
            romFileProcessorFactory = romFileProcessorFactory,
            dsiNandManager = dsiNandManager,
            settingsRepository = settingsRepository,
            romsRepository = romsRepository,
            uriPermissionManager = uriPermissionManager,
        )
    }
}