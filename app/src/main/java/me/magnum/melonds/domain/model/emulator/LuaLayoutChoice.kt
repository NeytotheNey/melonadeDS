package me.magnum.melonds.domain.model.emulator

import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import java.util.UUID

/** A layout offered by a layout option; [unnamedNumber] tells unnamed layouts apart, 0 if none needed. */
data class LuaLayoutChoice(val id: UUID, val name: String?, val unnamedNumber: Int = 0)

/** Layouts in list order, numbering unnamed ones when there are several. */
fun List<LayoutConfiguration>.toLuaLayoutChoices(): List<LuaLayoutChoice> {
    val layouts = filter { it.id != null }
    val unnamedCount = layouts.count { it.name.isNullOrBlank() }
    var unnamedIndex = 0
    return layouts.map { layout ->
        val name = layout.name?.takeIf { it.isNotBlank() }
        val unnamedNumber = if (name == null && unnamedCount > 1) ++unnamedIndex else 0
        LuaLayoutChoice(layout.id!!, name, unnamedNumber)
    }
}
