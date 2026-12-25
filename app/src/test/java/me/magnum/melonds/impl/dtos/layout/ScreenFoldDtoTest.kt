package me.magnum.melonds.impl.dtos.layout

import com.google.gson.Gson
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.layout.ScreenFold
import me.magnum.melonds.domain.model.ui.Orientation
import org.junit.Assert.assertEquals
import org.junit.Test

class ScreenFoldDtoTest {

    private val gson = Gson()
    private val fold = ScreenFold(Orientation.PORTRAIT, ScreenFold.FoldType.GAP, Rect(1, 2, 3, 4))
    private val fullNameJson = """{"orientation":"PORTRAIT","type":"GAP","foldBounds":{"x":1,"y":2,"width":3,"height":4}}"""

    @Test
    fun readsTheFullNames() {
        assertEquals(fold, gson.fromJson(fullNameJson, ScreenFoldDto::class.java).toModel())
    }

    @Test
    fun readsTheNamesOfThe100Release() {
        val json = """{"a":"PORTRAIT","b":"GAP","c":{"x":1,"y":2,"width":3,"height":4}}"""

        assertEquals(fold, gson.fromJson(json, ScreenFoldDto::class.java).toModel())
    }

    @Test
    fun writesTheFullNames() {
        assertEquals(fullNameJson, gson.toJson(ScreenFoldDto.fromModel(fold)))
    }
}
