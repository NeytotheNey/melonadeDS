package me.magnum.melonds.di

import android.content.Context
import coil.ImageLoader
import coil.decode.SvgDecoder
import dagger.Module
import dagger.Provides
import dagger.hilt.InstallIn
import dagger.hilt.android.qualifiers.ApplicationContext
import dagger.hilt.components.SingletonComponent
import me.magnum.melonds.impl.backgrounds.BackgroundThumbnailProvider
import me.magnum.melonds.impl.roms.RomIconProvider
import me.magnum.melonds.impl.image.CoilBackgroundThumbnailFetcher
import me.magnum.melonds.impl.image.CoilCompanionIconFetcher
import me.magnum.melonds.impl.image.CoilRomIconFetcher
import me.magnum.melonds.impl.image.CoilURLMapper
import me.magnum.melonds.impl.system.CompanionApps
import javax.inject.Singleton

@Module
@InstallIn(SingletonComponent::class)
object CoilModule {

    @Provides
    fun provideBackgroundThumbnailFetcher(backgroundThumbnailProvider: BackgroundThumbnailProvider): CoilBackgroundThumbnailFetcher.Factory {
        return CoilBackgroundThumbnailFetcher.Factory(backgroundThumbnailProvider)
    }

    @Provides
    fun provideRomIconFetcher(romIconProvider: RomIconProvider): CoilRomIconFetcher.Factory {
        return CoilRomIconFetcher.Factory(romIconProvider)
    }

    @Provides
    fun provideCompanionIconFetcher(companionApps: CompanionApps): CoilCompanionIconFetcher.Factory {
        return CoilCompanionIconFetcher.Factory(companionApps)
    }

    @Provides
    @Singleton
    fun provideCoilImageLoader(
        @ApplicationContext context: Context,
        coilBackgroundThumbnailFetcherFactory: CoilBackgroundThumbnailFetcher.Factory,
        coilRomIconFetcherFactory: CoilRomIconFetcher.Factory,
        coilCompanionIconFetcherFactory: CoilCompanionIconFetcher.Factory,
    ): ImageLoader {
        return ImageLoader.Builder(context)
            .components {
                add(CoilURLMapper())
                add(coilBackgroundThumbnailFetcherFactory)
                add(coilRomIconFetcherFactory)
                add(coilCompanionIconFetcherFactory)
                add(CoilCompanionIconFetcher.IconKeyer())
                // SVG backgrounds in the background preview
                add(SvgDecoder.Factory())
            }
            .crossfade(true)
            .build()
    }
}