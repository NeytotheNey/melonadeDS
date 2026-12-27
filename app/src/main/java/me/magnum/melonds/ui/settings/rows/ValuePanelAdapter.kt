package me.magnum.melonds.ui.settings.rows

import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.ImageView
import android.widget.TextView
import androidx.core.view.isInvisible
import androidx.core.view.isVisible
import androidx.recyclerview.widget.RecyclerView
import coil.load
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.terminal.TerminalColors

/** The values of a list setting as flat rows, the [checked] one with a check mark, and with the [icons] Coil loads if not null; a tap or A on a row calls [onPick] with its index. */
class ValuePanelAdapter(
    private val entries: Array<CharSequence>,
    private val icons: List<Any?>?,
    private val checked: Int,
    private val colors: TerminalColors,
    private val onPick: (Int) -> Unit,
) : RecyclerView.Adapter<ValuePanelAdapter.Holder>() {

    class Holder(val row: TerminalRowLayout, val icon: ImageView?, val title: TextView, val check: View) : RecyclerView.ViewHolder(row)

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): Holder {
        val layout = if (icons == null) R.layout.preference_row else R.layout.value_row_with_icon
        val row = LayoutInflater.from(parent.context).inflate(layout, parent, false) as TerminalRowLayout
        row.findViewById<View>(android.R.id.summary)?.isVisible = false
        val check = TerminalCheckView(parent.context, null)
        row.findViewById<ViewGroup>(android.R.id.widget_frame).addView(check)
        row.isFocusable = true
        row.isClickable = true
        return Holder(row, row.findViewById(R.id.value_icon), row.findViewById(android.R.id.title), check)
    }

    override fun onBindViewHolder(holder: Holder, position: Int) {
        holder.row.colors = colors
        // Also cancels the load of the value the row had before
        holder.icon?.load(icons?.get(position))
        holder.title.text = entries[position]
        holder.check.isInvisible = position != checked
        holder.row.isSelected = position == checked
        holder.row.setOnClickListener {
            val index = holder.bindingAdapterPosition
            if (index != RecyclerView.NO_POSITION) onPick(index)
        }
    }

    override fun getItemCount() = entries.size
}
