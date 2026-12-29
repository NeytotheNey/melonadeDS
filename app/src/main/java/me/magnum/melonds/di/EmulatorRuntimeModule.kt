package me.magnum.melonds.di

import android.content.Context
import dagger.MapKey
import dagger.Module
import dagger.Provides
import dagger.hilt.InstallIn
import dagger.hilt.android.components.ActivityRetainedComponent
import dagger.hilt.android.qualifiers.ApplicationContext
import dagger.hilt.android.scopes.ActivityRetainedScoped
import dagger.multibindings.IntoMap
import me.magnum.melonds.common.PermissionHandler
import me.magnum.melonds.common.UriPermissionManager
import me.magnum.melonds.common.camera.BlackDSiCameraSource
import me.magnum.melonds.common.camera.DSiCameraSource
import me.magnum.melonds.impl.roms.processors.RomFileProcessorFactory
import me.magnum.melonds.common.runtime.ScreenshotFrameBufferProvider
import me.magnum.melonds.domain.model.camera.DSiCameraSourceType
import me.magnum.melonds.domain.repositories.RomsRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.domain.services.EmulatorManager
import me.magnum.melonds.domain.services.MultiplayerManager
import me.magnum.melonds.impl.lua.LuaScriptDataStore
import me.magnum.melonds.impl.camera.DSiCameraSourceMultiplexer
import me.magnum.melonds.impl.camera.PhysicalDSiCameraSource
import me.magnum.melonds.impl.camera.StaticImageDSiCameraSource
import me.magnum.melonds.impl.emulator.AndroidEmulatorManager
import me.magnum.melonds.impl.emulator.AndroidMultiplayerManager
import me.magnum.melonds.impl.emulator.EmulatorSession
import me.magnum.melonds.impl.emulator.LifecycleOwnerProvider
import me.magnum.melonds.impl.emulator.SaveBackupManager
import me.magnum.melonds.impl.emulator.SaveFileWriter
import me.magnum.melonds.impl.emulator.SramProvider
import me.magnum.melonds.impl.image.BitmapLoader
import me.magnum.melonds.impl.image.ImageDecoderBitmapLoader


@Module
@InstallIn(ActivityRetainedComponent::class)
object EmulatorRuntimeModule {

    @MapKey
    private annotation class DSiCameraSourceKey(val value: DSiCameraSourceType)

    @Provides
    @ActivityRetainedScoped
    fun provideFrameBufferProvider(): ScreenshotFrameBufferProvider {
        return ScreenshotFrameBufferProvider()
    }

    @Provides
    @ActivityRetainedScoped
    fun provideEmulatorLifecycleOwnerProvider(): LifecycleOwnerProvider {
        return LifecycleOwnerProvider()
    }

    @Provides
    @ActivityRetainedScoped
    fun provideBitmapLoader(@ApplicationContext context: Context): BitmapLoader {
        return ImageDecoderBitmapLoader(context)
    }

    @Provides
    @IntoMap
    @DSiCameraSourceKey(DSiCameraSourceType.BLACK_SCREEN)
    fun provideBlackDSiCameraSource(): DSiCameraSource {
        return BlackDSiCameraSource()
    }

    @Provides
    @IntoMap
    @DSiCameraSourceKey(DSiCameraSourceType.PHYSICAL_CAMERAS)
    fun providePhysicalDSiCameraSource(
        @ApplicationContext context: Context,
        lifecycleOwnerProvider: LifecycleOwnerProvider,
        permissionHandler: PermissionHandler,
    ): DSiCameraSource {
        return PhysicalDSiCameraSource(context, lifecycleOwnerProvider, permissionHandler)
    }

    @Provides
    @IntoMap
    @DSiCameraSourceKey(DSiCameraSourceType.STATIC_IMAGE)
    fun provideStaticImageDSiCameraSource(
        @ApplicationContext context: Context,
        settingsRepository: SettingsRepository,
        bitmapLoader: BitmapLoader,
    ): DSiCameraSource {
        return StaticImageDSiCameraSource(context, settingsRepository, bitmapLoader)
    }

    @Provides
    @ActivityRetainedScoped
    fun provideCameraManagerMultiplexer(
        settingsRepository: SettingsRepository,
        cameraSources: Map<DSiCameraSourceType, @JvmSuppressWildcards DSiCameraSource>,
    ): DSiCameraSourceMultiplexer {
        return DSiCameraSourceMultiplexer(
            dsiCameraSources = cameraSources,
            settingsRepository = settingsRepository,
        )
    }

    @Provides
    @ActivityRetainedScoped
    fun provideEmulatorManager(
        @ApplicationContext context: Context,
        settingsRepository: SettingsRepository,
        sramProvider: SramProvider,
        saveBackupManager: SaveBackupManager,
        saveFileWriter: SaveFileWriter,
        screenshotFrameBufferProvider: ScreenshotFrameBufferProvider,
        romFileProcessorFactory: RomFileProcessorFactory,
        permissionHandler: PermissionHandler,
        uriPermissionManager: UriPermissionManager,
        cameraManagerMultiplexer: DSiCameraSourceMultiplexer,
        luaScriptDataStore: LuaScriptDataStore,
        romsRepository: RomsRepository,
    ): EmulatorManager {
        return AndroidEmulatorManager(
            context,
            settingsRepository,
            sramProvider,
            saveBackupManager,
            saveFileWriter,
            screenshotFrameBufferProvider,
            romFileProcessorFactory,
            permissionHandler,
            uriPermissionManager,
            cameraManagerMultiplexer,
            luaScriptDataStore,
            romsRepository,
        )
    }

    @Provides
    @ActivityRetainedScoped
    fun provideMultiplayerManager(@ApplicationContext context: Context, permissionHandler: PermissionHandler): MultiplayerManager {
        return AndroidMultiplayerManager(context, permissionHandler)
    }

    @Provides
    @ActivityRetainedScoped
    fun provideEmulatorSession(): EmulatorSession {
        return EmulatorSession()
    }
}