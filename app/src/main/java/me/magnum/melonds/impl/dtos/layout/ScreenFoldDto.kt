package me.magnum.melonds.impl.dtos.layout

import com.google.gson.annotations.SerializedName
import me.magnum.melonds.domain.model.layout.ScreenFold
import me.magnum.melonds.utils.enumValueOfIgnoreCase

// The alternates are the obfuscated names that the 1.0.0 release stored
data class ScreenFoldDto(
    @SerializedName("orientation", alternate = ["a"])
    val orientation: String,
    @SerializedName("type", alternate = ["b"])
    val type: String,
    @SerializedName("foldBounds", alternate = ["c"])
    val foldBounds: RectDto,
) {

    fun toModel(): ScreenFold {
        return ScreenFold(
            enumValueOfIgnoreCase(orientation),
            enumValueOfIgnoreCase(type),
            foldBounds.toModel(),
        )
    }

    companion object {
        fun fromModel(fold: ScreenFold): ScreenFoldDto {
            return ScreenFoldDto(
                fold.orientation.name,
                fold.type.name,
                RectDto.fromModel(fold.foldBounds),
            )
        }
    }
}