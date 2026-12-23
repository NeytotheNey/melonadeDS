package me.magnum.melonds.ui.backgrounds.ui

import android.net.Uri
import androidx.compose.animation.AnimatedContentScope
import androidx.compose.animation.ExperimentalSharedTransitionApi
import androidx.compose.animation.SharedTransitionScope
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.selection.selectable
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.painter.Painter
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.unit.dp
import coil.compose.rememberAsyncImagePainter
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.Background
import me.magnum.melonds.domain.model.BuiltInBackgrounds
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TERMINAL_OPTIONS
import me.magnum.melonds.ui.common.terminal.TerminalMenu
import me.magnum.melonds.ui.common.terminal.TerminalMenuItem
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.terminalBox
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.theme.MelonTheme

@OptIn(ExperimentalSharedTransitionApi::class)
@Composable
fun BackgroundItem(
    background: Background,
    isSelected: Boolean,
    sharedTransitionScope: SharedTransitionScope,
    animatedContentScope: AnimatedContentScope,
    onClick: () -> Unit,
    onPreviewClick: () -> Unit,
    onDeleteClick: () -> Unit,
) {
    BackgroundItemBase(
        backgroundId = background.id?.toString(),
        backgroundName = background.name,
        backgroundImage = rememberAsyncImagePainter(background),
        isSelected = isSelected,
        showOptions = true,
        showDeleteOption = !BuiltInBackgrounds.isBuiltIn(background.id),
        sharedTransitionScope = sharedTransitionScope,
        animatedContentScope = animatedContentScope,
        onClick = onClick,
        onPreviewClick = onPreviewClick,
        onDeleteClick = onDeleteClick,
    )
}

@OptIn(ExperimentalSharedTransitionApi::class)
@Composable
fun NoneBackgroundItem(
    isSelected: Boolean,
    onClick: () -> Unit,
) {
    BackgroundItemBase(
        backgroundId = null,
        backgroundName = stringResource(R.string.none),
        backgroundImage = null,
        isSelected = isSelected,
        showOptions = false,
        showDeleteOption = false,
        sharedTransitionScope = null,
        animatedContentScope = null,
        onClick = onClick,
        onPreviewClick = { },
        onDeleteClick = { },
    )
}

@OptIn(ExperimentalSharedTransitionApi::class)
@Composable
private fun BackgroundItemBase(
    backgroundId: String?,
    backgroundName: String,
    backgroundImage: Painter?,
    isSelected: Boolean,
    showOptions: Boolean,
    showDeleteOption: Boolean,
    sharedTransitionScope: SharedTransitionScope?,
    animatedContentScope: AnimatedContentScope?,
    onClick: () -> Unit,
    onPreviewClick: () -> Unit,
    onDeleteClick: () -> Unit,
) {
    val colors = TerminalTheme.colors
    val focus = rememberPixelFocus()
    val isFocused = focus.showsRing
    Column(
        Modifier
            .then(focus.modifier)
            .terminalBox(border = if (isFocused) colors.rowBar else colors.line, borderWidth = if (isFocused) 2.dp else 1.dp)
            .selectable(isSelected, interactionSource = null, indication = null, role = Role.RadioButton, onClick = onClick)
            .padding(5.dp),
        verticalArrangement = Arrangement.spacedBy(5.dp),
    ) {
        val pictureSize = Modifier.fillMaxWidth().aspectRatio(1f)
        if (backgroundImage == null) {
            Spacer(pictureSize.background(colors.pictureEmpty))
        } else {
            val shared = if (sharedTransitionScope != null && animatedContentScope != null) {
                with(sharedTransitionScope) {
                    Modifier.sharedElement(
                        sharedContentState = rememberSharedContentState(backgroundId.orEmpty()),
                        animatedVisibilityScope = animatedContentScope,
                    )
                }
            } else {
                Modifier
            }
            Image(backgroundImage, contentDescription = null, shared.then(pictureSize).background(colors.pictureEmpty))
        }
        Row(
            Modifier.fillMaxWidth().background(if (isSelected) colors.accent else Color.Transparent).heightIn(min = OPTIONS_SIZE),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            val ink = if (isSelected) colors.onAccent else colors.text
            TerminalText(backgroundName.terminalCaps(), Modifier.weight(1f).padding(horizontal = 8.dp), TerminalTheme.typography.mono12, ink, maxLines = 1)
            if (showOptions) BackgroundOptions(ink, showDeleteOption, onPreviewClick, onDeleteClick)
        }
    }
}

private val OPTIONS_SIZE = 44.dp

@Composable
private fun BackgroundOptions(ink: Color, showDelete: Boolean, onPreviewClick: () -> Unit, onDeleteClick: () -> Unit) {
    var isMenuOpen by remember { mutableStateOf(false) }
    val focus = rememberPixelFocus()
    val options = stringResource(R.string.options)
    Box(
        focus.modifier
            .then(if (focus.showsRing) Modifier.terminalBox(border = ink, borderWidth = 2.dp, borderInset = 4.dp) else Modifier)
            .clickable(interactionSource = null, indication = null, role = Role.Button, onClick = { isMenuOpen = true })
            .size(OPTIONS_SIZE),
        contentAlignment = Alignment.Center,
    ) {
        TerminalText(TERMINAL_OPTIONS, Modifier.clearAndSetSemantics { contentDescription = options }, TerminalTheme.typography.mono16, ink)
        val preview = TerminalMenuItem(stringResource(R.string.preview)) {
            isMenuOpen = false
            onPreviewClick()
        }
        val delete = TerminalMenuItem(stringResource(R.string.delete)) {
            isMenuOpen = false
            onDeleteClick()
        }
        TerminalMenu(isMenuOpen, onDismissRequest = { isMenuOpen = false }, items = if (showDelete) listOf(preview, delete) else listOf(preview))
    }
}

@OptIn(ExperimentalSharedTransitionApi::class)
@MelonPreviewSet
@Composable
private fun BackgroundItemPreview() {
    MelonTheme {
        BackgroundItemBase(
            backgroundId = "",
            backgroundName = "Background",
            backgroundImage = rememberAsyncImagePainter(Uri.EMPTY),
            isSelected = false,
            showOptions = true,
            showDeleteOption = true,
            sharedTransitionScope = null,
            animatedContentScope = null,
            onClick = { },
            onPreviewClick = { },
            onDeleteClick = { },
        )
    }
}

@OptIn(ExperimentalSharedTransitionApi::class)
@MelonPreviewSet
@Composable
private fun BackgroundItemSelectedPreview() {
    MelonTheme {
        BackgroundItemBase(
            backgroundId = "",
            backgroundName = "Background",
            backgroundImage = rememberAsyncImagePainter(Uri.EMPTY),
            isSelected = true,
            showOptions = true,
            showDeleteOption = true,
            sharedTransitionScope = null,
            animatedContentScope = null,
            onClick = { },
            onPreviewClick = { },
            onDeleteClick = { },
        )
    }
}
