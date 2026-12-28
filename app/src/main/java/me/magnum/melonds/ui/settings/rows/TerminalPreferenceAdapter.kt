package me.magnum.melonds.ui.settings.rows

import android.annotation.SuppressLint
import android.view.KeyEvent
import android.view.View
import androidx.compose.ui.graphics.toArgb
import androidx.core.view.isVisible
import androidx.core.view.updatePaddingRelative
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceCategory
import androidx.preference.PreferenceGroup
import androidx.preference.PreferenceGroupAdapter
import androidx.preference.PreferenceViewHolder
import androidx.preference.SeekBarPreference
import androidx.preference.TwoStatePreference
import me.magnum.melonds.R
import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.domain.model.TerminalAccent
import me.magnum.melonds.ui.common.terminal.terminalAccentColor
import me.magnum.melonds.ui.settings.fragments.BasePreferenceFragment
import me.magnum.melonds.ui.settings.preferences.AccentPreference
import me.magnum.melonds.ui.settings.preferences.ChoiceListPreference
import me.magnum.melonds.ui.settings.preferences.PageListPreference

// List settings whose values go from less to more, which get a cell for each value
private val SCALE_KEYS = setOf("video_internal_resolution", "audio_latency", PreferenceKeys.PERF_OVERLAY_TEXT_SIZE, PreferenceKeys.SAVE_BACKUPS_TO_KEEP)

// Beside a selector or slider a long summary would make a tall, thin column; the few boxes of a choice go with short texts
private const val MIN_TEXT_BY_WIDE_CONTROL_DP = 220f
private const val MIN_TEXT_BY_CHOICES_DP = 150f

/** Binds the rows as the preferences do, then gives them [fragment]'s colors and the Terminal look. */
@SuppressLint("RestrictedApi") // The library's adapter is restricted to its group, but it is the one place every row of every page is bound
class TerminalPreferenceAdapter(group: PreferenceGroup, private val fragment: BasePreferenceFragment) : PreferenceGroupAdapter(group) {

    override fun onBindViewHolder(holder: PreferenceViewHolder, position: Int) {
        super.onBindViewHolder(holder, position)
        val preference = getItem(position) ?: return
        val row = holder.itemView
        if (row is TerminalGroupLabelView) {
            val inset = fragment.groupLabelInset
            row.updatePaddingRelative(start = inset, end = inset)
            row.show(preference.title, fragment.colors)
            return
        }
        if (row !is TerminalRowLayout) return

        val listPreference = (preference as? ListPreference)?.takeUnless { it is PageListPreference }
        if (listPreference != null) bindListValue(holder, listPreference)
        if (preference is TwoStatePreference) row.setOnKeyListener { view, keyCode, event -> onToggleRowKey(preference, view, keyCode, event) }
        val isAdjustable = if (preference is SeekBarPreference) preference.isAdjustable else listPreference != null || preference is TwoStatePreference
        row.setTag(R.id.terminal_row_adjustable, isAdjustable && preference.isEnabled)
        row.controlPlace = when {
            preference is AccentPreference -> TerminalRowLayout.ControlPlace.BELOW
            preference is SeekBarPreference || listPreference != null -> TerminalRowLayout.ControlPlace.END_OR_BELOW
            else -> TerminalRowLayout.ControlPlace.END
        }
        row.minTextDp = if (preference is ChoiceListPreference) MIN_TEXT_BY_CHOICES_DP else MIN_TEXT_BY_WIDE_CONTROL_DP
        // A row that only tells something opens nothing
        holder.findViewById(android.R.id.widget_frame)?.isVisible = preference.isSelectable
        row.showsDivider = fragment.hasDividers && (position + 1 >= itemCount || getItem(position + 1) !is PreferenceCategory)
        row.colors = fragment.colors
        fragment.onBindRow(row, preference)
        row.refreshInk()
    }

    private fun bindListValue(holder: PreferenceViewHolder, preference: ListPreference) {
        val entry = preference.entry?.toString()
        // The control shows the value, so a summary that is only the value would say it twice
        if (entry != null && preference.summary?.toString() == entry) {
            holder.findViewById(android.R.id.summary)?.isVisible = false
        }
        val index = preference.findIndexOfValue(preference.value)
        when (val control = holder.findViewById(R.id.row_control)) {
            is TerminalSelectorView -> {
                val entries = preference.entries
                val value = entry ?: control.context.getString(if (entries == null) R.string.ellipsis else R.string.not_set)
                control.show(preference.title?.toString().orEmpty(), value, index, entries?.size ?: 0, preference.key in SCALE_KEYS, preference::stepValue)
            }
            is TerminalChoicesView -> {
                val swatches = if (preference is AccentPreference) accentSwatches(preference) else null
                control.show(preference.entries.orEmpty().map { it.toString() }, index, swatches, preference::pickValueAt)
            }
        }
        // Only list rows are bound here, as each preference class has its own rows
        holder.itemView.setOnKeyListener { view, keyCode, event -> onListRowKey(preference, view, keyCode, event) }
    }

    private fun accentSwatches(preference: AccentPreference) = preference.entryValues.orEmpty().map { terminalAccentColor(TerminalAccent.fromPreferenceValue(it.toString())).toArgb() }

    // Left turns a toggle off and Right turns it on, through the row's click, so the page hears of it as from A
    private fun onToggleRowKey(preference: TwoStatePreference, view: View, keyCode: Int, event: KeyEvent): Boolean {
        if (keyCode != KeyEvent.KEYCODE_DPAD_LEFT && keyCode != KeyEvent.KEYCODE_DPAD_RIGHT) return false
        if (!preference.isEnabled) return false
        val isOn = (keyCode == KeyEvent.KEYCODE_DPAD_RIGHT) != view.isRtl
        // The key up is taken too, so it doesn't move the focus
        if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0 && preference.isChecked != isOn) view.performClick()
        return true
    }

    // Left and Right pick the value before or after the current one without the panel
    private fun onListRowKey(preference: ListPreference, view: View, keyCode: Int, event: KeyEvent): Boolean {
        if (keyCode != KeyEvent.KEYCODE_DPAD_LEFT && keyCode != KeyEvent.KEYCODE_DPAD_RIGHT) return false
        if (!preference.isEnabled) return false
        // The key up is taken too, so it doesn't move the focus
        if (event.action == KeyEvent.ACTION_DOWN) preference.stepValue(isNext = (keyCode == KeyEvent.KEYCODE_DPAD_RIGHT) != view.isRtl)
        return true
    }
}
