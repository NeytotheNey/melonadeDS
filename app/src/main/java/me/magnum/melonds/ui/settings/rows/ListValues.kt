package me.magnum.melonds.ui.settings.rows

import androidx.preference.ListPreference

/** Picks the value at [index], if the setting's change listener takes it, as the list dialog does. */
internal fun ListPreference.pickValueAt(index: Int) {
    val newValue = entryValues?.getOrNull(index)?.toString() ?: return
    if (callChangeListener(newValue)) {
        value = newValue
    }
}

/** Picks the value before or after the current one, stopping at the ends. */
internal fun ListPreference.stepValue(isNext: Boolean) {
    val count = entryValues?.size ?: return
    val index = findIndexOfValue(value)
    val newIndex = if (index < 0) 0 else if (isNext) index + 1 else index - 1
    if (newIndex != index && newIndex < count) pickValueAt(newIndex)
}
