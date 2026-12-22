package me.magnum.melonds.ui.cheats.ui.cheatform

import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.listSaver
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.input.TextFieldValue
import me.magnum.melonds.ui.cheats.model.CheatFormDialogState
import me.magnum.melonds.domain.model.CheatSubmissionForm
import me.magnum.melonds.impl.cheats.GbaCheatCode

/** [isGbaCode]: the code is a GBA game's, one mGBA code per line, instead of the DS form's 8+8 digit groups. */
class CheatFormState(
    val isNewCheat: Boolean,
    val isGbaCode: Boolean,
    cheatName: String,
    cheatDescription: String,
    cheatCode: String,
) {

    constructor(isNewCheat: Boolean, isGbaCode: Boolean) : this(isNewCheat, isGbaCode, "", "", "")

    var cheatName by mutableStateOf(TextFieldValue(cheatName, selection = TextRange(cheatName.length)))
    var cheatDescription by mutableStateOf(TextFieldValue(cheatDescription, selection = TextRange(cheatDescription.length)))
    var cheatCode by mutableStateOf(formatCode(TextFieldValue(cheatCode, selection = TextRange(cheatCode.length))))

    var cheatNameFieldError by mutableStateOf<FieldError?>(null)
        private set

    var cheatCodeFieldError by mutableStateOf<FieldError?>(null)
        private set

    fun formatCode(cheatCodeState: TextFieldValue): TextFieldValue {
        return if (isGbaCode) formatGbaCheatCode(cheatCodeState) else formatCheatCode(cheatCodeState)
    }

    fun buildSubmissionForm(): CheatSubmissionForm {
        // Stored as before, the parts joined by spaces
        val gbaCode = if (isGbaCode) GbaCheatCode.lines(cheatCode.text)?.joinToString(" ") else null
        return CheatSubmissionForm(
            name = cheatName.text.trim(),
            description = cheatDescription.text.trim(),
            code = gbaCode ?: cheatCode.text.trim().replace('\n', ' '),
        )
    }

    fun validateFields(): Boolean {
        val isNameFieldValid = validateCheatNameField()
        val isCodeFieldValid = validateCheatCodeField()

        return isNameFieldValid && isCodeFieldValid
    }

    fun validateCheatNameField(): Boolean {
        return if (cheatName.text.isBlank()) {
            cheatNameFieldError = FieldError.CANNOT_BE_EMPTY
            false
        } else {
            cheatNameFieldError = null
            true
        }
    }

    fun validateCheatCodeField(): Boolean {
        return if (cheatCode.text.isBlank()) {
            cheatCodeFieldError = FieldError.CANNOT_BE_EMPTY
            false
        } else if (!isCodeValid(cheatCode.text)) {
            cheatCodeFieldError = FieldError.INVALID_FORMAT
            false
        } else {
            cheatCodeFieldError = null
            true
        }
    }

    private fun isCodeValid(codeText: String): Boolean {
        return if (isGbaCode) GbaCheatCode.lines(codeText) != null else isCheatCodeValid(codeText.trim())
    }

    companion object {
        enum class FieldError {
            CANNOT_BE_EMPTY,
            INVALID_FORMAT,
        }

        val Saver = listSaver<CheatFormState, Any?>(
            save = {
                with(TextFieldValue.Saver) {
                    listOf(
                        it.isNewCheat,
                        it.isGbaCode,
                        save(it.cheatName),
                        save(it.cheatDescription),
                        save(it.cheatCode),
                    )
                }
            },
            restore = {
                with(TextFieldValue.Saver) {
                    CheatFormState(it[0] as Boolean, it[1] as Boolean).apply {
                        cheatName = it[2]?.let { restore(it) } ?: TextFieldValue()
                        cheatDescription = it[3]?.let { restore(it) } ?: TextFieldValue()
                        cheatCode = it[4]?.let { restore(it) } ?: TextFieldValue()
                    }
                }
            }
        )
    }
}

@Composable
fun rememberCheatFormState(state: CheatFormDialogState, isGbaCode: Boolean): CheatFormState {
    return rememberSaveable(state, saver = CheatFormState.Saver) {
        if (state is CheatFormDialogState.EditCheat) {
            val code = state.cheat.code
            CheatFormState(
                isNewCheat = false,
                isGbaCode = isGbaCode,
                cheatName = state.cheat.name,
                cheatDescription = state.cheat.description.orEmpty(),
                cheatCode = if (isGbaCode) GbaCheatCode.lines(code)?.joinToString("\n") ?: code else code,
            )
        } else {
            CheatFormState(isNewCheat = true, isGbaCode = isGbaCode)
        }
    }
}

fun formatCheatCode(cheatCodeState: TextFieldValue): TextFieldValue {
    val selection = cheatCodeState.selection.start

    val stringBuilder = StringBuilder()

    // Tracks the amount of offset we need to add to the cursor due to introduced characters
    var cursorOffset = 0

    var cheatLineSize = 0
    var cheatWordSize = 0
    var isTextModified = false
    cheatCodeState.text.forEachIndexed { index, char ->
        if (cheatLineSize == 16) {
            stringBuilder.append('\n')
            cheatLineSize = 0
            cheatWordSize = 0
            if (char != '\n') {
                if (index <= (selection + cursorOffset)) {
                    isTextModified = true
                    cursorOffset++
                }
            } else {
                return@forEachIndexed
            }
        } else if (cheatWordSize == 8) {
            stringBuilder.append(' ')
            cheatWordSize = 0
            if (char != ' ') {
                if (index <= (selection + cursorOffset)) {
                    isTextModified = true
                    cursorOffset++
                }
            } else {
                return@forEachIndexed
            }
        }

        if (isValidChar(char)) {
            stringBuilder.append(char.uppercaseChar())
            cheatLineSize++
            cheatWordSize++
            if (!char.isDigit() && !char.isUpperCase()) {
                // The case changed, so the text counts as modified
                isTextModified = true
            }
        } else {
            isTextModified = true
        }
    }

    return if (isTextModified) {
        TextFieldValue(stringBuilder.toString(), selection = TextRange(cheatCodeState.selection.start + cursorOffset))
    } else {
        cheatCodeState
    }
}

/** Upper-cases and drops what a GBA code can't hold; the lines stay as typed. */
fun formatGbaCheatCode(cheatCodeState: TextFieldValue): TextFieldValue {
    val cursor = cheatCodeState.selection.start
    val stringBuilder = StringBuilder()
    var droppedBeforeCursor = 0
    cheatCodeState.text.forEachIndexed { index, char ->
        val upperChar = char.uppercaseChar()
        if (upperChar in GBA_CODE_CHARS) {
            stringBuilder.append(upperChar)
        } else if (index < cursor) {
            droppedBeforeCursor++
        }
    }

    val text = stringBuilder.toString()
    return if (text == cheatCodeState.text) {
        cheatCodeState
    } else {
        TextFieldValue(text, selection = TextRange(cursor - droppedBeforeCursor))
    }
}

private const val GBA_CODE_CHARS = "0123456789ABCDEF :+\n"

private fun isValidChar(char: Char): Boolean {
    val lowerChar = char.uppercaseChar()
    return lowerChar in ('0'..'9') || lowerChar in ('A'..'F')
}

private fun isCheatCodeValid(codeText: String): Boolean {
    return codeText.replace("[ \n]".toRegex(), "").length % 16 == 0
}