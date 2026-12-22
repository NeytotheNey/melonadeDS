package me.magnum.melonds.ui.settings.preferences

import android.content.Context
import android.util.AttributeSet
import androidx.preference.ListPreference
import me.magnum.melonds.R

/** A ListPreference whose value is picked on its app:fragment page, so the row still shows the value's name. */
class PageListPreference(context: Context, attrs: AttributeSet?) : ListPreference(context, attrs) {

    init {
        widgetLayoutResource = R.layout.preference_widget_chevron
    }

    override fun onClick() {
        // No list dialog
    }
}