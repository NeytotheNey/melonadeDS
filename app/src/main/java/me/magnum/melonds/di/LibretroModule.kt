package me.magnum.melonds.di

import android.content.Context
import dagger.Module
import dagger.Provides
import dagger.hilt.InstallIn
import dagger.hilt.android.qualifiers.ApplicationContext
import dagger.hilt.components.SingletonComponent
import me.magnum.melonds.database.daos.LibretroGameDao
import me.magnum.melonds.database.daos.RAGameMetadataDao
import me.magnum.melonds.impl.libretro.LibretroArtStore
import me.magnum.melonds.impl.libretro.LibretroClient
import me.magnum.melonds.impl.libretro.LibretroDatCache
import me.magnum.melonds.impl.libretro.LibretroRomReader
import me.magnum.melonds.impl.libretro.LibretroSync
import me.magnum.melonds.impl.retroachievements.RetroAchievementsArtStore
import me.magnum.melonds.impl.roms.processors.RomFileProcessorFactory
import okhttp3.OkHttpClient
import java.io.File
import javax.inject.Named
import javax.inject.Singleton

@Module
@InstallIn(SingletonComponent::class)
object LibretroModule {

    @Provides
    @Singleton
    fun provideLibretroArtStore(@ApplicationContext context: Context): LibretroArtStore {
        return LibretroArtStore { context.externalCacheDir?.let { File(it, "libretro_art") } }
    }

    @Provides
    @Singleton
    fun provideLibretroRomReader(romFileProcessorFactory: RomFileProcessorFactory): LibretroRomReader {
        return LibretroRomReader(romFileProcessorFactory)
    }

    @Provides
    @Singleton
    fun provideLibretroSync(
        @ApplicationContext context: Context,
        // It has nothing of RetroAchievements but the name; the app's user agent is all it adds
        @Named("ra-api-client") okHttpClient: OkHttpClient,
        libretroGameDao: LibretroGameDao,
        gameMetadataDao: RAGameMetadataDao,
        artStore: LibretroArtStore,
        retroAchievementsArtStore: RetroAchievementsArtStore,
    ): LibretroSync {
        val client = LibretroClient(okHttpClient)
        return LibretroSync(
            libretroGameDao = libretroGameDao,
            gameMetadataDao = gameMetadataDao,
            datCache = LibretroDatCache({ File(context.cacheDir, "libretro") }, download = client::downloadDat),
            artStore = artStore,
            retroAchievementsArtStore = retroAchievementsArtStore,
            downloadImage = client::downloadImage,
        )
    }
}
