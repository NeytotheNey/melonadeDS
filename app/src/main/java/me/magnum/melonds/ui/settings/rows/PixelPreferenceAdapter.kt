package me.magnum.melonds.ui.settings.rows

import android.annotation.SuppressLint
import android.util.TypedValue
import android.view.KeyEvent
import android.view.View
import android.widget.TextView
import androidx.compose.ui.graphics.toArgb
import androidx.core.view.isVisible
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceCategory
import androidx.preference.PreferenceGroup
import androidx.preference.PreferenceGroupAdapter
import androidx.preference.PreferenceViewHolder
import androidx.preference.SeekBarPreference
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
        val listPreference = (preference as? ListPreference)?.takeUnless { it is PageListPreference }
        bindListValue(holder, listPreference)
        val isAdjustable = when (preference) {
            is SeekBarPreference -> preference.isAdjustable
            else -> listPreference != null
        }
        row.setTag(R.id.pixel_row_adjustable, isAdjustable && preference.isEnabled)
        fragment.onBindPixelRow(row, preference)
        row.refreshInk()
    }

    // A list value shows on the right of the row, unless the summary already says it: a summary that is only the value
    // is left out, and a longer one that names it keeps it in place of the value
    private fun bindListValue(holder: PreferenceViewHolder, preference: ListPreference?) {
        val valueView = holder.findViewById(R.id.preference_value) as? TextView ?: return
        val entry = preference?.entry?.toString()
        valueView.isVisible = entry != null
        valueView.text = entry
        if (preference == null) return
        val summary = preference.summary?.toString()
        if (entry != null && summary != null && summary.containsWord(entry)) {
            if (summary == entry) {
                holder.findViewById(android.R.id.summary)?.isVisible = false
            } else {
                valueView.isVisible = false
            }
        }
        // Only list rows are bound here, as each preference class has its own rows
        holder.itemView.setOnKeyListener { view, keyCode, event -> stepListValue(preference, view, keyCode, event) }
    }

    // Left and Right pick the value before or after the current one, stopping at the ends, without the panel
    private fun stepListValue(preference: ListPreference, view: View, keyCode: Int, event: KeyEvent): Boolean {
        if (keyCode != KeyEvent.KEYCODE_DPAD_LEFT && keyCode != KeyEvent.KEYCODE_DPAD_RIGHT) return false
        if (!preference.isEnabled) return false
        // The key up too, so it doesn't move the focus
        if (event.action != KeyEvent.ACTION_DOWN) return true

        val values = preference.entryValues ?: return true
        val isRtl = view.layoutDirection == View.LAYOUT_DIRECTION_RTL
        val isNext = (keyCode == KeyEvent.KEYCODE_DPAD_RIGHT) != isRtl
        val index = preference.findIndexOfValue(preference.value)
        val newIndex = if (index < 0) 0 else if (isNext) index + 1 else index - 1
        if (newIndex == index || newIndex !in values.indices) return true
        val newValue = values[newIndex].toString()
        if (preference.callChangeListener(newValue)) {
            preference.value = newValue
        }
        return true
    }

    // As a whole word, so a value such as "On" is not found in "Only"
    private fun String.containsWord(word: String): Boolean {
        return Regex("(?<![\\p{L}\\p{N}])${Regex.escape(word)}(?![\\p{L}\\p{N}])").containsMatchIn(this)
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
