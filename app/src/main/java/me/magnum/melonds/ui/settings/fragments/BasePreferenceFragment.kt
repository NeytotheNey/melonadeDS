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
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceFragmentCompat
import androidx.preference.PreferenceGroup
import androidx.preference.PreferenceScreen
import androidx.preference.SeekBarPreference
import androidx.recyclerview.widget.RecyclerView
import me.magnum.melonds.ui.common.pixel.PixelPalette
import me.magnum.melonds.ui.settings.SettingsActivity
import me.magnum.melonds.ui.settings.preferences.PageListPreference
import me.magnum.melonds.ui.settings.rows.PixelPreferenceAdapter
import me.magnum.melonds.ui.settings.rows.PixelRowLayout
import me.magnum.melonds.ui.settings.rows.afterRowsLaidOut
import me.magnum.melonds.ui.settings.rows.cellPx

abstract class BasePreferenceFragment : PreferenceFragmentCompat() {

    /** The menu colors the rows are drawn in. */
    val palette: PixelPalette get() = (requireActivity() as SettingsActivity).palette

    override fun onCreateAdapter(preferenceScreen: PreferenceScreen): RecyclerView.Adapter<*> = PixelPreferenceAdapter(preferenceScreen, this)

    override fun onCreateRecyclerView(inflater: LayoutInflater, parent: ViewGroup, savedInstanceState: Bundle?): RecyclerView {
        return super.onCreateRecyclerView(inflater, parent, savedInstanceState).apply {
            clipToPadding = false
            scrollBarStyle = View.SCROLLBARS_OUTSIDE_OVERLAY

            // The rows' bands keep the pixel screens' margin from the screen edges
            val margin = LIST_MARGIN_CELLS * cellPx
            updatePadding(left = margin, right = margin)

            ViewCompat.setOnApplyWindowInsetsListener(this) { view, windowInsets ->
                val insets = windowInsets.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout())
                view.updatePadding(bottom = insets.bottom + margin)

                WindowInsetsCompat.CONSUMED
            }
        }
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        super.onViewCreated(view, savedInstanceState)
        // The rows draw their own lines
        setDivider(null)
    }

    // A list value opens the pixel panel in place of the list dialog; a PageListPreference opens its page instead
    override fun onDisplayPreferenceDialog(preference: Preference) {
        if (preference is ListPreference && preference !is PageListPreference) {
            (requireActivity() as SettingsActivity).openValuePanel(preference, this)
        } else {
            super.onDisplayPreferenceDialog(preference)
        }
    }

    /** Draws every row again, for new colors or a change of what the rows show. */
    @SuppressLint("NotifyDataSetChanged") // Every row changes; the stable ids keep the rows and their focus
    fun refreshRows() {
        if (view != null) {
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
            val row = list.findViewHolderForAdapterPosition(position)?.itemView
            if (row != null) {
                row.requestFocus()
            } else {
                // Off the screen: scroll to it first
                list.scrollToPosition(position)
                list.afterRowsLaidOut { list.findViewHolderForAdapterPosition(position)?.itemView?.requestFocus() }
            }
        }
    }

    /** Called after [row] is bound to [preference] and colored, for the page's own changes to it. */
    open fun onBindPixelRow(row: PixelRowLayout, preference: Preference) {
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

// The space between the screen edges and the rows, as on the other pixel screens
private const val LIST_MARGIN_CELLS = 8
