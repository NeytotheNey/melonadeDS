package me.magnum.melonds.impl.image

import androidx.core.graphics.drawable.toBitmap
import androidx.core.graphics.drawable.toDrawable
import coil.ImageLoader
import coil.decode.DataSource
import coil.fetch.DrawableResult
import coil.fetch.FetchResult
import coil.fetch.Fetcher
import coil.key.Keyer
import coil.request.Options
import coil.size.pxOrElse
import me.magnum.melonds.impl.system.CompanionApps

/** Draws an app's icon into a bitmap of the requested size, so the main thread doesn't draw its layers and Coil keeps no full-size icon. */
class CoilCompanionIconFetcher(
    private val companionApps: CompanionApps,
    private val icon: CompanionApps.Icon,
    private val options: Options,
) : Fetcher {

    override suspend fun fetch(): FetchResult {
        val drawable = companionApps.loadIcon(icon)
        // An old icon can be a picture that is not square
        val width = drawable.intrinsicWidth.coerceAtLeast(1)
        val height = drawable.intrinsicHeight.coerceAtLeast(1)
        val longest = maxOf(width, height)
        val size = options.size.width.pxOrElse { longest }
        val bitmap = drawable.toBitmap((width * size / longest).coerceAtLeast(1), (height * size / longest).coerceAtLeast(1))
        return DrawableResult(
            drawable = bitmap.toDrawable(options.context.resources),
            isSampled = true,
            dataSource = DataSource.DISK,
        )
    }

    class Factory(private val companionApps: CompanionApps) : Fetcher.Factory<CompanionApps.Icon> {
        override fun create(data: CompanionApps.Icon, options: Options, imageLoader: ImageLoader): Fetcher {
            return CoilCompanionIconFetcher(companionApps, data, options)
        }
    }

    /** Without a key, Coil's memory cache doesn't keep the icons. */
    class IconKeyer : Keyer<CompanionApps.Icon> {
        override fun key(data: CompanionApps.Icon, options: Options) = "companion-icon:${data.value}"
    }
}
