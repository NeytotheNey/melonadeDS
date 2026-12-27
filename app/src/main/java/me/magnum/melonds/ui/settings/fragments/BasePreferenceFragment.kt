package me.magnum.melonds.ui.settings.fragments

import android.annotation.SuppressLint
import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.children
import androidx.core.view.updatePadding
import androidx.core.view.updatePaddingRelative
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceFragmentCompat
import androidx.preference.PreferenceGroup
import androidx.preference.PreferenceScreen
import androidx.preference.SeekBarPreference
import androidx.recyclerview.widget.RecyclerView
import me.magnum.melonds.ui.settings.SettingsActivity
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.terminal.TerminalColors
import me.magnum.melonds.ui.settings.preferences.PageListPreference
import me.magnum.melonds.ui.settings.rows.TerminalPreferenceAdapter
import me.magnum.melonds.ui.settings.rows.TerminalRowLayout
import me.magnum.melonds.ui.settings.rows.afterRowsLaidOut
import me.magnum.melonds.ui.settings.rows.dpPx
import me.magnum.melonds.ui.settings.rows.useThinScrollBar

abstract class BasePreferenceFragment : PreferenceFragmentCompat() {

    protected val settingsActivity get() = requireActivity() as SettingsActivity

    /** The colors the rows are drawn in. */
    val colors: TerminalColors get() = settingsActivity.colors

    /** Whether dashed lines divide the rows of a group. */
    open val hasDividers = false

    /** How far the group labels are in from the list's sides, in pixels. */
    open val groupLabelInset: Int get() = resources.getDimensionPixelSize(R.dimen.terminal_row_padding)

    /** The room for the scroll bar beside the rows, in pixels; without it the bar is over their end padding. */
    open val scrollBarRoom: Int get() = 0

    override fun onCreateAdapter(preferenceScreen: PreferenceScreen): RecyclerView.Adapter<*> = TerminalPreferenceAdapter(preferenceScreen, this)

    override fun onCreateRecyclerView(inflater: LayoutInflater, parent: ViewGroup, savedInstanceState: Bundle?): RecyclerView {
        return super.onCreateRecyclerView(inflater, parent, savedInstanceState).apply {
            clipToPadding = false
            scrollBarStyle = View.SCROLLBARS_OUTSIDE_OVERLAY
            useThinScrollBar(colors)

            // The page's panel or the menu's margin is around the list
            val margin = dpPx(LIST_END_MARGIN_DP)
            updatePaddingRelative(start = 0, end = scrollBarRoom, bottom = margin)

            ViewCompat.setOnApplyWindowInsetsListener(this) { view, windowInsets ->
                val insets = windowInsets.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout())
                view.updatePaddingRelative(bottom = insets.bottom + margin)

                WindowInsetsCompat.CONSUMED
            }
        }
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        super.onViewCreated(view, savedInstanceState)
        // The rows draw their own lines
        setDivider(null)
    }

    // A list value opens the value panel in place of the list dialog; a PageListPreference opens its page instead
    override fun onDisplayPreferenceDialog(preference: Preference) {
        if (preference is ListPreference && preference !is PageListPreference) {
            settingsActivity.openValuePanel(preference, this)
        } else {
            super.onDisplayPreferenceDialog(preference)
        }
    }

    /** What Coil loads as the icon of each value of [preference], null for an empty space, or null when its values have no icons. */
    open fun getValueIcons(preference: ListPreference): List<Any?>? = null

    /** Draws every row again, for new colors or a change of what the rows show. */
    @SuppressLint("NotifyDataSetChanged") // Every row changes; the stable ids keep the rows and their focus
    fun refreshRows() {
        if (view != null) {
            listView.useThinScrollBar(colors)
            listView.adapter?.notifyDataSetChanged()
        }
    }

    /** Puts the focus on the row of [preference], or on the first row if null, as soon as the rows are laid out. */
    fun focusRow(preference: Preference? = null) {
        if (view == null) return
        val list = listView
        list.afterRowsLaidOut {
            if (preference == null) {
                // A disabled row is still focusable but refuses the focus
                list.children.any { it.requestFocus() }
                return@afterRowsLaidOut
            }
            val position = (list.adapter as? PreferenceGroup.PreferencePositionCallback)?.getPreferenceAdapterPosition(preference) ?: return@afterRowsLaidOut
            if (position == RecyclerView.NO_POSITION) return@afterRowsLaidOut
            focusLaidOutRow(list, position)
        }
    }

    private fun focusLaidOutRow(list: RecyclerView, position: Int) {
        val row = list.findViewHolderForAdapterPosition(position)?.itemView
        if (row != null) {
            row.requestFocus()
        } else {
            // Off the screen: scroll to it first
            list.scrollToPosition(position)
            list.afterRowsLaidOut { list.findViewHolderForAdapterPosition(position)?.itemView?.requestFocus() }
        }
    }

    /** The position of the row with the focus, or null while no row has it. */
    fun focusedPosition(): Int? {
        if (view == null) return null
        return listView.focusedChild?.let(listView::getChildAdapterPosition)?.takeIf { it != RecyclerView.NO_POSITION }
    }

    /** Puts the focus back on the row at [position] of a page that was drawn again. */
    fun focusPosition(position: Int) {
        if (view == null) return
        val list = listView
        // In touch mode no row takes the focus, and the list must keep its place
        if (list.isInTouchMode) return
        list.afterRowsLaidOut { focusLaidOutRow(list, position) }
    }

    /** Called after [row] is bound to [preference], for the page's own changes to it. */
    open fun onBindRow(row: TerminalRowLayout, preference: Preference) {
        row.minimumHeight = resources.getDimensionPixelSize(if (settingsActivity.isTwoSides) R.dimen.terminal_row_min_height else R.dimen.terminal_row_min_height_narrow)
        val padding = resources.getDimensionPixelSize(if (hasDividers) R.dimen.terminal_divided_row_padding_vertical else R.dimen.terminal_row_padding_vertical)
        row.updatePadding(top = padding, bottom = padding)
    }

    /** Hides [group] while none of its rows is visible; call again whenever a row's visibility changes. */
    protected fun updateGroupVisibility(group: PreferenceGroup) {
        group.isVisible = (0 until group.preferenceCount).any { group.getPreference(it).isVisible }
    }

    /** Shows the saved value of [preference], formatted by [format], as its summary. */
    protected fun setSliderSummary(preference: SeekBarPreference, format: (Int) -> String) {
        preference.summaryProvider = Preference.SummaryProvider<SeekBarPreference> { format(it.value) }
    }
}

// The space under the last row
private const val LIST_END_MARGIN_DP = 12f
