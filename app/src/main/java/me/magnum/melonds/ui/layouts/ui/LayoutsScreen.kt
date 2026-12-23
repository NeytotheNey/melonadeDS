package me.magnum.melonds.ui.layouts.ui

import android.content.Intent
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.SnackbarDuration
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.SnackbarResult
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.FocusRequester.Companion.FocusRequesterFactory.component1
import androidx.compose.ui.focus.FocusRequester.Companion.FocusRequesterFactory.component2
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.type
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.res.stringArrayResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import java.util.UUID
import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.flow.MutableSharedFlow
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.Point
import me.magnum.melonds.domain.model.layout.Insets
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.LayoutDisplay
import me.magnum.melonds.domain.model.layout.LayoutDisplayPair
import me.magnum.melonds.domain.model.layout.ScreenLayout
import me.magnum.melonds.domain.model.layout.UILayout
import me.magnum.melonds.domain.model.layout.UILayoutVariant
import me.magnum.melonds.domain.model.layout.WidescreenAspect
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.ui.Orientation
import me.magnum.melonds.impl.layout.DeviceLayoutDisplayMapper
import me.magnum.melonds.impl.layout.devicemapper.defaultDisplayLaunchOptions
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.TerminalMenuRow
import me.magnum.melonds.ui.common.TerminalPage
import me.magnum.melonds.ui.common.TerminalPageAction
import me.magnum.melonds.ui.common.component.dialog.TextInputDialog
import me.magnum.melonds.ui.common.component.dialog.rememberTextInputDialogState
import me.magnum.melonds.ui.common.terminal.TerminalMenuItem
import me.magnum.melonds.ui.common.terminal.TerminalRowEnd
import me.magnum.melonds.ui.layouteditor.LayoutEditorActivity
import me.magnum.melonds.ui.layouts.viewmodel.BaseLayoutsViewModel
import me.magnum.melonds.ui.theme.MelonTheme

@Composable
fun LayoutsScreen(
    viewModel: BaseLayoutsViewModel,
    // The system of the listed layouts, which the editor gets for a new or edited one
    system: RomSystem,
    title: String,
    deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper,
    onNavigateBack: () -> Unit,
    noLayoutName: String? = null,
    newLayoutWideAspect: WidescreenAspect? = null,
) {
    val context = LocalContext.current

    val layouts by viewModel.layouts.collectAsStateWithLifecycle()
    val selectedLayout by viewModel.selectedLayoutId.collectAsStateWithLifecycle()
    val layoutEditorLauncher = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) { }
    val showCopyLayoutDialogState = rememberTextInputDialogState()

    LayoutsScreenContent(
        title = title,
        layouts = layouts ?: emptyList(),
        noLayoutName = noLayoutName,
        selectedLayoutId = selectedLayout.layoutId,
        onLayoutSelected = viewModel::setSelectedLayoutId,
        onCreateLayout = {
            val intent = Intent(context, LayoutEditorActivity::class.java)
            intent.putExtra(LayoutEditorActivity.KEY_LAYOUT_SYSTEM, system)
            newLayoutWideAspect?.let { intent.putExtra(LayoutEditorActivity.KEY_NEW_LAYOUT_WIDE_ASPECT, it.key) }
            defaultDisplayLaunchOptions(context, deviceLayoutDisplayMapper)?.let { intent.putExtra(ActivityResultContracts.StartActivityForResult.EXTRA_ACTIVITY_OPTIONS_BUNDLE, it) }
            layoutEditorLauncher.launch(intent)
        },
        onEditLayout = { layoutId ->
            val intent = Intent(context, LayoutEditorActivity::class.java)
            intent.putExtra(LayoutEditorActivity.KEY_LAYOUT_ID, layoutId.toString())
            intent.putExtra(LayoutEditorActivity.KEY_LAYOUT_SYSTEM, system)
            defaultDisplayLaunchOptions(context, deviceLayoutDisplayMapper)?.let { intent.putExtra(ActivityResultContracts.StartActivityForResult.EXTRA_ACTIVITY_OPTIONS_BUNDLE, it) }
            layoutEditorLauncher.launch(intent)
        },
        onCopyLayout = { layout ->
            showCopyLayoutDialogState.show(
                initialText = layout.name.orEmpty(),
                onConfirm = { viewModel.copyLayout(layout, it) },
                keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Sentences, imeAction = ImeAction.Done),
                highlightInitialText = true,
            )
        },
        onDeleteLayout = viewModel::deleteLayout,
        onUndoDelete = viewModel::addLayout,
        onBackClick = onNavigateBack,
    )

    TextInputDialog(
        title = stringResource(R.string.layout_name),
        dialogState = showCopyLayoutDialogState,
    )
}

@Composable
internal fun LayoutsScreenContent(
    title: String,
    layouts: List<LayoutConfiguration>,
    noLayoutName: String?,
    selectedLayoutId: UUID?,
    onLayoutSelected: (UUID?) -> Unit,
    onCreateLayout: () -> Unit,
    onEditLayout: (UUID) -> Unit,
    onCopyLayout: (LayoutConfiguration) -> Unit,
    onDeleteLayout: (LayoutConfiguration) -> Unit,
    onUndoDelete: (LayoutConfiguration) -> Unit,
    onBackClick: () -> Unit,
) {
    val snackbarHostState = remember { SnackbarHostState() }
    val initialFocusRequester = remember { FocusRequester() }
    val deleteLayoutEvent = remember {
        MutableSharedFlow<LayoutConfiguration>(extraBufferCapacity = 10, onBufferOverflow = BufferOverflow.DROP_OLDEST)
    }

    LaunchedEffect(Unit) {
        initialFocusRequester.requestFocus()
    }

    TerminalPage(
        title = title,
        onBack = onBackClick,
        snackbarHostState = snackbarHostState,
        actions = { TerminalPageAction(stringResource(R.string.action_layouts_new), onCreateLayout) },
    ) { padding ->
        LazyColumn(
            modifier = Modifier.fillMaxSize().focusRequester(initialFocusRequester),
            contentPadding = padding,
        ) {
            items(
                items = layouts,
                key = { it.id ?: UUID.randomUUID() },
            ) { layout ->
                LayoutItem(
                    layout = layout,
                    name = noLayoutName?.takeIf { layout.id == null } ?: layout.name.orEmpty(),
                    isSelected = layout.id == selectedLayoutId,
                    onLayoutSelected = { onLayoutSelected(layout.id) },
                    onEditLayout = { layout.id?.let(onEditLayout) },
                    onCopyLayout = { onCopyLayout(layout) },
                    onDeleteLayout = {
                        deleteLayoutEvent.tryEmit(layout)
                        onDeleteLayout(layout)
                    },
                )
            }
        }
    }

    val resources = LocalResources.current
    LaunchedEffect(deleteLayoutEvent) {
        deleteLayoutEvent.collect { layout ->
            val result = snackbarHostState.showSnackbar(
                message = resources.getString(R.string.named_layout_deleted, layout.name),
                actionLabel = resources.getString(R.string.undo),
                duration = SnackbarDuration.Short,
            )
            if (result == SnackbarResult.ActionPerformed) {
                onUndoDelete(layout)
            }
        }
    }
}

@Composable
private fun LayoutItem(
    layout: LayoutConfiguration,
    name: String,
    isSelected: Boolean,
    onLayoutSelected: () -> Unit,
    onEditLayout: () -> Unit,
    onCopyLayout: () -> Unit,
    onDeleteLayout: () -> Unit,
) {
    val wideLabel = if (layout.isWide) {
        // The ratio is per variant, so it's only named when they all share it
        val wideAspect = layout.commonWideAspect
        if (wideAspect != null) {
            val aspectName = stringArrayResource(R.array.widescreen_aspect_options).getOrElse(wideAspect.ordinal) { wideAspect.key }
            stringResource(R.string.wide_layout_label, aspectName)
        } else {
            stringResource(R.string.wide_layout_label_mixed)
        }
    } else {
        null
    }
    val menu = if (layout.type == LayoutConfiguration.LayoutType.CUSTOM) {
        listOf(
            TerminalMenuItem(stringResource(R.string.edit), onClick = onEditLayout),
            TerminalMenuItem(stringResource(R.string.copy), onClick = onCopyLayout),
            TerminalMenuItem(stringResource(R.string.delete), onClick = onDeleteLayout),
        )
    } else {
        emptyList()
    }
    TerminalMenuRow(
        title = name,
        onClick = onLayoutSelected,
        menu = menu,
        summary = wideLabel,
        end = TerminalRowEnd.Check(isSelected),
        titleLines = 2,
        summaryLines = 1,
    )
}

@MelonPreviewSet
@Composable
private fun PreviewLayoutsScreen() {
    MelonTheme {
        LayoutsScreenContent(
            title = "DS layouts",
            noLayoutName = null,
            layouts = listOf(
                LayoutConfiguration(
                    id = LayoutConfiguration.DEFAULT_ID,
                    name = "Default",
                    type = LayoutConfiguration.LayoutType.DEFAULT,
                    orientation = LayoutConfiguration.LayoutOrientation.FOLLOW_SYSTEM,
                    useCustomOpacity = false,
                    opacity = 50,
                    layoutVariants = emptyMap(),
                ),
                LayoutConfiguration(
                    id = UUID.randomUUID(),
                    name = "Custom Layout",
                    type = LayoutConfiguration.LayoutType.CUSTOM,
                    orientation = LayoutConfiguration.LayoutOrientation.FOLLOW_SYSTEM,
                    useCustomOpacity = false,
                    opacity = 50,
                    layoutVariants = emptyMap(),
                ),
                LayoutConfiguration(
                    id = UUID.randomUUID(),
                    name = "Wide Layout",
                    type = LayoutConfiguration.LayoutType.CUSTOM,
                    orientation = LayoutConfiguration.LayoutOrientation.FOLLOW_SYSTEM,
                    useCustomOpacity = false,
                    opacity = 50,
                    layoutVariants = mapOf(
                        UILayoutVariant(Point(), Insets(0, 0, 0, 0), Orientation.LANDSCAPE, emptyList(), LayoutDisplayPair(LayoutDisplay(0, LayoutDisplay.Type.BUILT_IN, 0, 0), null)) to
                            UILayout(ScreenLayout(), ScreenLayout(), WidescreenAspect.RATIO_20_9),
                    ),
                ),
            ),
            selectedLayoutId = LayoutConfiguration.DEFAULT_ID,
            onLayoutSelected = { },
            onCreateLayout = { },
            onEditLayout = { },
            onCopyLayout = { },
            onDeleteLayout = { },
            onUndoDelete = { },
            onBackClick = { }
        )
    }
}
