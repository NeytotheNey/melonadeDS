package me.magnum.melonds.ui.settings.rows

import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import androidx.core.view.isInvisible
import androidx.core.view.isVisible
import androidx.recyclerview.widget.RecyclerView
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.pixel.PixelPalette
import me.magnum.melonds.ui.common.view.PixelIcons

/** The values of a list setting as flat rows, the [checked] one with a check mark; a tap or A on a row calls [onPick] with its index. */
class ValuePanelAdapter(
    private val entries: Array<CharSequence>,
    private val checked: Int,
    private val palette: PixelPalette,
    private val onPick: (Int) -> Unit,
) : RecyclerView.Adapter<ValuePanelAdapter.Holder>() {

    class Holder(val row: PixelRowLayout, val title: TextView, val check: PixelIconView) : RecyclerView.ViewHolder(row)

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): Holder {
        val row = LayoutInflater.from(parent.context).inflate(R.layout.preference_row, parent, false) as PixelRowLayout
        row.findViewById<View>(R.id.icon_frame).isVisible = false
        row.findViewById<View>(android.R.id.summary).isVisible = false
        val check = PixelIconView(parent.context, null).apply { icon = PixelIcons.CHECK }
        row.findViewById<ViewGroup>(android.R.id.widget_frame).addView(check)
        row.isFocusable = true
        row.isClickable = true
        return Holder(row, row.findViewById(android.R.id.title), check)
    }

    override fun onBindViewHolder(holder: Holder, position: Int) {
        holder.row.palette = palette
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
