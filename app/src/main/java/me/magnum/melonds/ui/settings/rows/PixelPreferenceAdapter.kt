package me.magnum.melonds.ui.settings.rows

import android.annotation.SuppressLint
import android.util.TypedValue
import android.widget.TextView
import androidx.compose.ui.graphics.toArgb
import androidx.core.view.isVisible
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceCategory
import androidx.preference.PreferenceGroup
import androidx.preference.PreferenceGroupAdapter
import androidx.preference.PreferenceViewHolder
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.pixel.CAPS_SIZE
import me.magnum.melonds.ui.common.pixel.WIDE_SPACING
import me.magnum.melonds.ui.common.pixel.snappedLetterSpacingPx
import me.magnum.melonds.ui.common.pixel.snappedPixelFontPx
import me.magnum.melonds.ui.settings.fragments.BasePreferenceFragment
import me.magnum.melonds.ui.settings.preferences.PageListPreference

/** Binds the rows as the preferences do, then gives them [fragment]'s palette and the flat row look. */
@SuppressLint("RestrictedApi") // The library's adapter is restricted to its group, but it is the one place every row of every page is bound
class PixelPreferenceAdapter(group: PreferenceGroup, private val fragment: BasePreferenceFragment) : PreferenceGroupAdapter(group) {

    override fun onBindViewHolder(holder: PreferenceViewHolder, position: Int) {
        super.onBindViewHolder(holder, position)
        val preference = getItem(position) ?: return
        val palette = fragment.palette
        val row = holder.itemView
        if (row !is PixelRowLayout) {
            (holder.findViewById(android.R.id.title) as? TextView)?.let { styleGroupLabel(it, palette.muted.toArgb()) }
            return
        }

        row.palette = palette
        row.showsDivider = position + 1 >= itemCount || getItem(position + 1) !is PreferenceCategory
        bindListValue(holder, preference)
        fragment.onBindPixelRow(row, preference)
    }

    // A list value shows on the right of the row, and leaves the summary out where that only repeated it
    private fun bindListValue(holder: PreferenceViewHolder, preference: Preference) {
        val valueView = holder.findViewById(R.id.preference_value) as? TextView ?: return
        val entry = (preference as? ListPreference)?.takeUnless { it is PageListPreference }?.entry
        valueView.isVisible = entry != null
        valueView.text = entry
        if (entry != null && preference.summary?.toString() == entry.toString()) {
            holder.findViewById(android.R.id.summary)?.isVisible = false
        }
    }

    // Spaced capitals in the pixel font, sized so each font pixel is whole device pixels
    private fun styleGroupLabel(label: TextView, color: Int) {
        val density = label.resources.displayMetrics.density
        val size = snappedPixelFontPx(CAPS_SIZE.value * density)
        label.setTextSize(TypedValue.COMPLEX_UNIT_PX, size)
        label.letterSpacing = snappedLetterSpacingPx(WIDE_SPACING.value * density) / size
        label.setTextColor(color)
    }
}
