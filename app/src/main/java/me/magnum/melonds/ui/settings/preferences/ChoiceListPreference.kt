package me.magnum.melonds.ui.settings.preferences

import android.content.Context
import android.util.AttributeSet
import androidx.preference.ListPreference
import me.magnum.melonds.R

/** A ListPreference whose few values all show in its row, one of them picked. */
open class ChoiceListPreference(context: Context, attrs: AttributeSet?) : ListPreference(context, attrs) {

    init {
        widgetLayoutResource = R.layout.preference_widget_choices
    }
}

/** The accents of the menus, each as a swatch of its color over its name. */
class AccentPreference(context: Context, attrs: AttributeSet?) : ChoiceListPreference(context, attrs)
