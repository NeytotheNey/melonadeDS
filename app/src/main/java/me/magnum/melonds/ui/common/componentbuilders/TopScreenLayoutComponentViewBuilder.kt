package me.magnum.melonds.ui.common.componentbuilders

import android.content.Context
import androidx.core.content.ContextCompat
import me.magnum.melonds.R

// The ratio a newly added screen gets: the DS screen's or the GBA screen's
class TopScreenLayoutComponentViewBuilder(private val aspectRatio: Float) : ScreenLayoutComponentViewBuilder() {
    override fun getAspectRatio() = aspectRatio

    override fun getBackgroundDrawable(context: Context) = ContextCompat.getDrawable(context, R.drawable.background_top_screen)
}