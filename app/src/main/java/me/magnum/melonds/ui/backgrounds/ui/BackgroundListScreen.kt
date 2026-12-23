package me.magnum.melonds.ui.backgrounds.ui

import android.content.Context
import android.net.Uri
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.compose.animation.AnimatedContentScope
import androidx.compose.animation.ExperimentalSharedTransitionApi
import androidx.compose.animation.SharedTransitionScope
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.material3.SnackbarDuration
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.SnackbarResult
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.documentfile.provider.DocumentFile
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import java.util.UUID
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.common.Permission
import me.magnum.melonds.common.contracts.FilePickerContract
import me.magnum.melonds.domain.model.Background
import me.magnum.melonds.extensions.nameWithoutExtension
import me.magnum.melonds.ui.backgrounds.BackgroundsViewModel
import me.magnum.melonds.ui.common.TerminalLoading
import me.magnum.melonds.ui.common.TerminalPage
import me.magnum.melonds.ui.common.TerminalPageAction
import me.magnum.melonds.ui.common.component.dialog.TextInputDialog
import me.magnum.melonds.ui.common.component.dialog.rememberTextInputDialogState
import me.magnum.melonds.utils.BackgroundDecoder
import me.magnum.melonds.utils.BitmapRegionDecoderCompat

@OptIn(ExperimentalSharedTransitionApi::class)
@Composable
fun BackgroundListScreen(
    viewModel: BackgroundsViewModel,
    sharedTransitionScope: SharedTransitionScope,
    animatedContentScope: AnimatedContentScope,
    onBackgroundSelected: (Background?) -> Unit,
    onPreviewBackgroundClick: (Background) -> Unit,
    onBackClick: () -> Unit,
) {
    val context = LocalContext.current
    val textInputDialogState = rememberTextInputDialogState()
    val backgrounds by viewModel.backgrounds.collectAsStateWithLifecycle()
    val selectedBackgroundId by viewModel.currentSelectedBackground.collectAsStateWithLifecycle()

    val addBackgroundLauncher = rememberLauncherForActivityResult(FilePickerContract(Permission.READ)) { uri ->
        uri?.let {
            if (!isBackgroundValid(context, uri)) {
                Toast.makeText(context, R.string.background_add_processing_failed, Toast.LENGTH_LONG).show()
                return@let
            }

            val documentName = DocumentFile.fromSingleUri(context, it)?.nameWithoutExtension ?: ""
            textInputDialogState.show(
                initialText = documentName,
                onConfirm = { backgroundName ->
                    val newBackground = Background(null, backgroundName, uri)
                    viewModel.addBackground(newBackground)
                }
            )
        }
    }

    val backgroundDeletedMessage = stringResource(R.string.background_deleted)
    val undoMessage = stringResource(R.string.undo)
    val snackbarHostState = remember { SnackbarHostState() }
    val coroutineScope = rememberCoroutineScope()

    TerminalPage(
        title = stringResource(R.string.backgrounds),
        onBack = onBackClick,
        snackbarHostState = snackbarHostState,
        actions = {
            TerminalPageAction(
                stringResource(R.string.action_backgrounds_new),
                onClick = { addBackgroundLauncher.launch(Pair(null, arrayOf("image/png", "image/jpeg", BackgroundDecoder.SVG_MIME_TYPE))) },
            )
        },
    ) { padding ->
        if (backgrounds == null) {
            TerminalLoading(Modifier.fillMaxSize().padding(padding))
        } else {
            BackgroundList(
                modifier = Modifier.fillMaxSize(),
                contentPadding = padding,
                backgrounds = backgrounds.orEmpty(),
                selectedBackgroundId = selectedBackgroundId,
                sharedTransitionScope = sharedTransitionScope,
                animatedContentScope = animatedContentScope,
                onBackgroundClick = {
                    viewModel.selectBackground(it)
                    onBackgroundSelected(it)
                },
                onPreviewBackgroundClick = {
                    onPreviewBackgroundClick(it)
                },
                onDeleteBackgroundClick = {
                    viewModel.deleteBackground(it)
                    coroutineScope.launch {
                        val result = snackbarHostState.showSnackbar(
                            message = backgroundDeletedMessage,
                            actionLabel = undoMessage,
                            duration = SnackbarDuration.Long,
                        )

                        if (result == SnackbarResult.ActionPerformed) {
                            viewModel.addBackground(it)
                        }
                    }
                },
            )
        }
    }

    TextInputDialog(
        title = stringResource(R.string.background_name),
        dialogState = textInputDialogState,
    )
}

@OptIn(ExperimentalSharedTransitionApi::class)
@Composable
internal fun BackgroundList(
    modifier: Modifier,
    contentPadding: PaddingValues,
    backgrounds: List<Background?>,
    selectedBackgroundId: UUID?,
    sharedTransitionScope: SharedTransitionScope,
    animatedContentScope: AnimatedContentScope,
    onBackgroundClick: (Background?) -> Unit,
    onPreviewBackgroundClick: (Background) -> Unit,
    onDeleteBackgroundClick: (Background) -> Unit,
) {
    LazyVerticalGrid(
        modifier = modifier,
        columns = GridCells.Adaptive(minSize = 140.dp),
        contentPadding = contentPadding,
        horizontalArrangement = Arrangement.spacedBy(8.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        items(backgrounds) {
            if (it == null) {
                NoneBackgroundItem(
                    isSelected = selectedBackgroundId == null,
                    onClick = { onBackgroundClick(null) },
                )
            } else {
                BackgroundItem(
                    background = it,
                    isSelected = selectedBackgroundId == it.id,
                    sharedTransitionScope = sharedTransitionScope,
                    animatedContentScope = animatedContentScope,
                    onClick = { onBackgroundClick(it) },
                    onPreviewClick = { onPreviewBackgroundClick(it) },
                    onDeleteClick = { onDeleteBackgroundClick(it) },
                )
            }
        }
    }
}

private fun isBackgroundValid(context: Context, backgroundUri: Uri): Boolean {
    if (BackgroundDecoder.isSvg(context, backgroundUri)) {
        return BackgroundDecoder.parseSvg(context, backgroundUri) != null
    }

    return runCatching {
        context.contentResolver.openInputStream(backgroundUri)?.use {
            BitmapRegionDecoderCompat.newInstance(it)?.recycle()
        } ?: throw Exception("Failed to open stream")
    }.isSuccess
}
