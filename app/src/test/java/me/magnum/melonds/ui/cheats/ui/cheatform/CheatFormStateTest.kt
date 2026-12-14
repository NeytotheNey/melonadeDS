package me.magnum.melonds.ui.cheats.ui.cheatform

import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.input.TextFieldValue
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test

class CheatFormStateTest {

    private fun gbaForm(code: String): CheatFormState {
        return CheatFormState(isNewCheat = true, isGbaCode = true, cheatName = "Cheat", cheatDescription = "", cheatCode = code)
    }

    @Test
    fun gbaFormatterUpperCasesAndKeepsLines() {
        val formatted = formatGbaCheatCode(TextFieldValue("0200abcd:ff\n12345678 9abc", selection = TextRange(4)))

        assertEquals("0200ABCD:FF\n12345678 9ABC", formatted.text)
        assertEquals(TextRange(4), formatted.selection)
    }

    @Test
    fun gbaFormatterDropsOtherCharactersAndMovesTheCursorBack() {
        val formatted = formatGbaCheatCode(TextFieldValue("02-00:x01+G", selection = TextRange(7)))

        assertEquals("0200:01+", formatted.text)
        // "-" and "x" were before the cursor
        assertEquals(TextRange(5), formatted.selection)
    }

    @Test
    fun gbaFormatterLeavesAFormattedValueAsItIs() {
        val value = TextFieldValue("02000000:01", selection = TextRange(3))

        assertSame(value, formatGbaCheatCode(value))
    }

    @Test
    fun gbaFormDoesNotGroupDigitsLikeTheDsForm() {
        assertEquals("82025BC8 03E7", gbaForm("82025bc8 03e7").cheatCode.text)
    }

    @Test
    fun gbaCodesOfEachKindAreValidAndStoredWithSpaces() {
        val form = gbaForm("12345678 9ABCDEF0\n82025BC8 03E7\n02000000:01")

        assertTrue(form.validateCheatCodeField())
        assertNull(form.cheatCodeFieldError)
        assertEquals("12345678 9ABCDEF0 82025BC8 03E7 02000000:01", form.buildSubmissionForm().code)
    }

    @Test
    fun aShortGbaCodeIsAnInvalidFormat() {
        val form = gbaForm("1234")

        assertFalse(form.validateCheatCodeField())
        assertEquals(CheatFormState.Companion.FieldError.INVALID_FORMAT, form.cheatCodeFieldError)
    }

    @Test
    fun aDsFormStillNeedsWholeEightPlusEightGroups() {
        val form = CheatFormState(isNewCheat = true, isGbaCode = false, cheatName = "Cheat", cheatDescription = "", cheatCode = "82025BC8 03E7")

        assertFalse(form.validateCheatCodeField())
        assertEquals(CheatFormState.Companion.FieldError.INVALID_FORMAT, form.cheatCodeFieldError)
    }
}
