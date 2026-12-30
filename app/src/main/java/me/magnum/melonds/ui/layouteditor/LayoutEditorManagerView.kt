package me.magnum.melonds.ui.layouteditor

import android.content.Context
import android.util.AttributeSet
import android.view.KeyEvent
import android.view.LayoutInflater
import android.view.MotionEvent
import android.view.ViewTreeObserver
import android.view.WindowManager
import android.widget.FrameLayout
import android.widget.Toast
import androidx.appcompat.app.AlertDialog
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.ComposeView
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.core.content.ContextCompat
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.findViewTreeLifecycleOwner
import androidx.lifecycle.findViewTreeViewModelStoreOwner
import androidx.lifecycle.get
import androidx.lifecycle.lifecycleScope
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.drop
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.databinding.DialogLayoutEditorGridBinding
import me.magnum.melonds.databinding.ViewLayoutEditorManagerBinding
import me.magnum.melonds.domain.model.RuntimeBackground
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.common.component.dialog.TextInputDialog
import me.magnum.melonds.ui.common.component.dialog.TextInputDialogState
import me.magnum.melonds.ui.layouteditor.LayoutEditorActivity.MenuOption
import me.magnum.melonds.ui.layouteditor.model.LayoutComponentEditableProperty
import me.magnum.melonds.ui.layouteditor.model.LayoutTarget
import me.magnum.melonds.ui.layouteditor.model.ScreenEditorState
import me.magnum.melonds.ui.layouteditor.ui.LayoutBackgroundDialog
import me.magnum.melonds.ui.layouteditor.ui.LayoutComponentPropertyValueDialog
import me.magnum.melonds.ui.layouteditor.ui.LayoutPropertiesDialog
import me.magnum.melonds.ui.theme.MelonTheme
import me.magnum.melonds.utils.getLayoutComponentName
import java.util.UUID

private const val DISABLED_BUTTON_ALPHA = 0.4f

class LayoutEditorManagerView(
    private val layoutTarget: LayoutTarget,
    // The system of the edited layout, which decides the items and the screen's ratios
    private val system: RomSystem,
    initialEditorState: ScreenEditorState? = null,
    context: Context,
    attrs: AttributeSet? = null
) : FrameLayout(context, attrs) {

    interface LayoutEditorManagerListener {
        fun openBackgroundPicker(layoutTarget: LayoutTarget, selectedBackgroundId: UUID?)
        fun onStoreLayoutChanges()
        // The user swapped the buttons or put them back, which both displays must show
        fun onButtonsSwapped(areSwapped: Boolean)
        // The user may have finished a change, which is then one undo step
        fun onLayoutChanged()
        fun onUndo()
        fun onSaveLayout()
        fun onSaveLayoutAndExit()
        fun onExit()
        // One of the editor's own dialogs opened or closed, and onEditorSettled() must follow once the editor is back to size
        fun onEditorDialogShown()
        fun onEditorDialogHidden()
    }

    // The item the value dialog was opened for, and the ratio its size was locked to then
    private class EditablePropertyTarget(val component: LayoutComponent, val screenAspectRatio: Float?)

    private val binding: ViewLayoutEditorManagerBinding
    private val viewModel: LayoutEditorViewModel by lazy {
        val owner = findViewTreeViewModelStoreOwner() ?: error("No view-model store owner found")
        ViewModelProvider(owner).get<LayoutEditorViewModel>()
    }

    var listener: LayoutEditorManagerListener? = null
    private val itemControls: LayoutEditorItemControls
    private val backgroundLoader: LayoutEditorBackgroundLoader
    private val menuButton: LayoutEditorMenuButton
    // Runs after every layout pass, so the item controls follow the selected item however it was moved or resized
    private val globalLayoutListener = ViewTreeObserver.OnGlobalLayoutListener { itemControls.onLayout() }
    private var viewModelJob: Job? = null
    // While a finger or a key is down, its changes wait to become one undo step together
    private var isTouchHeld = false
    private var isKeyHeld = false
    private val layoutChangedRunnable = Runnable { listener?.onLayoutChanged() }

    private var showLayoutPropertiesDialog by mutableStateOf(initialEditorState?.isPropertiesDialogShown ?: false)
    private var showBackgroundPropertiesDialog by mutableStateOf(initialEditorState?.isBackgroundPropertiesDialogShown ?: false)
    private var shownEditablePropertyDialog by mutableStateOf<LayoutComponentEditableProperty?>(null)
    private var editablePropertyTarget: EditablePropertyTarget? = null
    // The editor's size when its dialogs were opened, which values entered in them are applied against until onEditorSettled()
    private var editorSizeBeforeDialogs: Pair<Int, Int>? = null
    private val nameInputDialogState = TextInputDialogState()

    val layoutEditorView get() = binding.viewLayoutEditor

    init {
        val layoutInflater = LayoutInflater.from(context)
        isFocusable = true
        isFocusableInTouchMode = true
        binding = ViewLayoutEditorManagerBinding.inflate(layoutInflater)
        backgroundLoader = LayoutEditorBackgroundLoader(this, binding.imageBackground)
        val composeView = ComposeView(context).apply {
            setContent {
                MelonTheme {
                    val isEditorDialogShown = showLayoutPropertiesDialog || showBackgroundPropertiesDialog || shownEditablePropertyDialog != null ||
                            nameInputDialogState.isDialogVisible
                    if (isEditorDialogShown) {
                        DisposableEffect(Unit) {
                            val editor = binding.viewLayoutEditor
                            if (editorSizeBeforeDialogs == null && editor.width > 0 && editor.height > 0) {
                                editorSizeBeforeDialogs = editor.width to editor.height
                            }
                            listener?.onEditorDialogShown()
                            onDispose {
                                val currentListener = listener
                                if (currentListener != null) {
                                    currentListener.onEditorDialogHidden()
                                } else {
                                    // Nothing would say when it has settled
                                    onEditorSettled()
                                }
                            }
                        }
                    }

                    if (showLayoutPropertiesDialog) {
                        val layoutConfiguration by viewModel.currentLayoutConfiguration.collectAsStateWithLifecycle()
                        val currentConfiguration = layoutConfiguration

                        if (currentConfiguration != null) {
                            LayoutPropertiesDialog(
                                layoutConfiguration = currentConfiguration,
                                onDismiss = { showLayoutPropertiesDialog = false },
                                onSave = { name, orientation, useCustomOpacity, opacity ->
                                    viewModel.savePropertiesToCurrentConfiguration(name, orientation, useCustomOpacity, opacity)
                                    showLayoutPropertiesDialog = false
                                }
                            )
                        }
                    }

                    if (showBackgroundPropertiesDialog) {
                        val backgroundProperties by when (layoutTarget) {
                            LayoutTarget.MAIN_SCREEN -> viewModel.mainScreenBackgroundProperties.collectAsStateWithLifecycle()
                            LayoutTarget.SECONDARY_SCREEN -> viewModel.secondaryScreenBackgroundProperties.collectAsStateWithLifecycle()
                        }
                        val currentBackgroundProperties = backgroundProperties

                        if (currentBackgroundProperties != null) {
                            LayoutBackgroundDialog(
                                backgroundId = currentBackgroundProperties.backgroundId,
                                backgroundMode = currentBackgroundProperties.backgroundMode,
                                loadBackgroundName = { backgroundId -> viewModel.getBackgroundName(backgroundId) },
                                onOpenBackgroundPicker = { listener?.openBackgroundPicker(layoutTarget, currentBackgroundProperties.backgroundId) },
                                onBackgroundModeUpdate = { viewModel.setBackgroundPropertiesBackgroundMode(layoutTarget, it) },
                                onDismiss = {
                                    viewModel.resetBackgroundProperties(layoutTarget)
                                    showBackgroundPropertiesDialog = false
                                },
                                onSave = {
                                    viewModel.saveBackgroundToCurrentConfiguration(layoutTarget)
                                    showBackgroundPropertiesDialog = false
                                }
                            )
                        }
                    }

                    val currentlyShownEditablePropertyDialog = shownEditablePropertyDialog
                    LayoutComponentPropertyValueDialog(
                        editableProperty = currentlyShownEditablePropertyDialog,
                        initialValue = currentlyShownEditablePropertyDialog?.let { itemControls.getPropertyValue(it) } ?: 0,
                        onValueChanged = { value ->
                            val target = editablePropertyTarget
                            if (currentlyShownEditablePropertyDialog != null && target != null) {
                                val editor = binding.viewLayoutEditor
                                val (editorWidth, editorHeight) = editorSizeBeforeDialogs ?: (editor.width to editor.height)
                                itemControls.setPropertyValue(target.component, currentlyShownEditablePropertyDialog, value, target.screenAspectRatio, editorWidth, editorHeight)
                            }
                            editablePropertyTarget = null
                            shownEditablePropertyDialog = null
                        },
                        onCancel = {
                            editablePropertyTarget = null
                            shownEditablePropertyDialog = null
                        },
                    )

                    TextInputDialog(
                        title = stringResource(R.string.layout_name),
                        dialogState = nameInputDialogState,
                    )
                }
            }
        }
        addView(binding.root, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))
        addView(composeView, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))

        itemControls = LayoutEditorItemControls(
            binding = binding,
            system = system,
            onEditPropertyValue = {
                editablePropertyTarget = itemControls.selectedComponent?.let { component ->
                    EditablePropertyTarget(component, itemControls.selectedScreenAspectRatio)
                }
                shownEditablePropertyDialog = it
            },
            getWideAspect = { viewModel.currentLayout.value?.layout?.wideAspect },
            onWideAspectPicked = { wideAspect ->
                // Widening works from the stored rects, and the editor on the other display may have changed meanwhile
                listener?.onStoreLayoutChanges()
                // Reselect the top screen across the reshow the ratio change causes, disarmed if nothing is reshown so it can't fire later
                binding.viewLayoutEditor.reselectAfterNextLayout(LayoutComponent.TOP_SCREEN)
                if (!viewModel.setWideAspect(wideAspect)) {
                    binding.viewLayoutEditor.reselectAfterNextLayout(null)
                }
            },
            onButtonsSwapped = {
                listener?.onButtonsSwapped(it)
                postLayoutChangedUnlessHeld()
            },
        )

        ViewCompat.setOnApplyWindowInsetsListener(binding.root) { _, windowInsets ->
            // Includes the status bar so the editor's own controls, not the layouts, stay clear of it
            val insets = windowInsets.getInsets(WindowInsetsCompat.Type.displayCutout() or WindowInsetsCompat.Type.statusBars())
            menuButton.setTopInset(insets.top)
            itemControls.setControlInsets(insets)

            WindowInsetsCompat.CONSUMED
        }

        menuButton = LayoutEditorMenuButton(
            button = binding.buttonFloatingMenu,
            container = binding.layoutFloatingButtons,
            root = binding.root,
            layoutTarget = layoutTarget,
            onClick = ::openMenu,
            onMoved = { itemControls.onMenuButtonMoved() },
        )
        // Set in code because app:tint isn't applied when inflated in the external display presentation (no AppCompat inflater there)
        binding.buttonUndo.imageTintList = ContextCompat.getColorStateList(context, R.color.textLayoutEditor)
        binding.buttonUndo.setOnClickListener { listener?.onUndo() }
        setUndoEnabled(false)
        binding.viewLayoutEditor.setOnModifiedListener { postLayoutChangedUnlessHeld() }
        binding.viewLayoutEditor.setLayoutComponentViewBuilderFactory(EditorLayoutComponentViewBuilderFactory(system))
        binding.viewLayoutEditor.setOnViewSelectedListener { view ->
            itemControls.show(view)
        }
        binding.viewLayoutEditor.setOnViewDeselectedListener {
            itemControls.hide()
        }
        binding.viewLayoutEditor.setOnGroupChangedListener { size ->
            if (size > 0) itemControls.showGroup(size) else itemControls.hide()
        }
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        viewTreeObserver.addOnGlobalLayoutListener(globalLayoutListener)
        viewModelJob = findViewTreeLifecycleOwner()?.lifecycleScope?.launch {
            // The item controls read the variant's widescreen ratio, which the Wide menu, a fold or a rotation can change while selected
            launch {
                viewModel.currentLayout.map { it?.layout?.wideAspect }.distinctUntilChanged().drop(1).collect {
                    itemControls.refresh()
                }
            }
            launch {
                viewModel.canUndo.collect { setUndoEnabled(it) }
            }
        }
        backgroundLoader.onAttached()
    }

    override fun onDetachedFromWindow() {
        viewTreeObserver.removeOnGlobalLayoutListener(globalLayoutListener)
        viewModelJob?.cancel()
        viewModelJob = null
        removeCallbacks(layoutChangedRunnable)
        backgroundLoader.onDetached()
        super.onDetachedFromWindow()
    }

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        if (event.actionMasked == MotionEvent.ACTION_DOWN) {
            // In case the key's release went to another window, which would stop all recording
            isKeyHeld = false
        }
        isTouchHeld = event.actionMasked != MotionEvent.ACTION_UP && event.actionMasked != MotionEvent.ACTION_CANCEL
        val isHandled = super.dispatchTouchEvent(event)
        // Posted after the click that lifting the finger may have posted
        postLayoutChangedUnlessHeld()
        return isHandled
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        isKeyHeld = event.action == KeyEvent.ACTION_DOWN
        val isHandled = super.dispatchKeyEvent(event)
        postLayoutChangedUnlessHeld()
        return isHandled
    }

    private fun postLayoutChangedUnlessHeld() {
        if (isTouchHeld || isKeyHeld) return

        removeCallbacks(layoutChangedRunnable)
        post(layoutChangedRunnable)
    }

    private fun setUndoEnabled(isEnabled: Boolean) {
        binding.buttonUndo.isEnabled = isEnabled
        binding.buttonUndo.alpha = if (isEnabled) 1f else DISABLED_BUTTON_ALPHA
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        return if (binding.viewLayoutEditor.handleKeyDown(event)) {
            true
        } else {
            super.onKeyDown(keyCode, event)
        }
    }

    fun handleBackNavigation() {
        if (itemControls.isShown) {
            // Same as the Done button, which also hides the item controls
            binding.viewLayoutEditor.deselectSelectedView()
        } else {
            openMenu()
        }
    }

    /** Called by the host once the dialogs are closed and the editor is back to size. */
    fun onEditorSettled() {
        editorSizeBeforeDialogs = null
    }

    fun saveEditorState(): ScreenEditorState {
        return ScreenEditorState(
            isPropertiesDialogShown = showLayoutPropertiesDialog,
            isBackgroundPropertiesDialogShown = showBackgroundPropertiesDialog,
        )
    }

    fun setButtonsSwapped(areSwapped: Boolean) {
        binding.viewLayoutEditor.areButtonsSwapped = areSwapped
        itemControls.refresh()
    }

    fun updateBackground(background: RuntimeBackground) {
        backgroundLoader.update(background)
    }

    private fun openButtonsMenu() {
        val instantiatedComponents = binding.viewLayoutEditor.getInstantiatedComponents()
        val componentsToShow = LayoutComponent.entries.filter { it.isUsedBy(system) && !instantiatedComponents.contains(it) }

        val dialogBuilder = MaterialAlertDialogBuilder(context)
            .setTitle(R.string.choose_component)
            .setNegativeButton(R.string.cancel) { dialog, _ ->
                dialog.cancel()
            }

        if (componentsToShow.isNotEmpty()) {
            dialogBuilder.setItems(componentsToShow.map { resources.getString(getLayoutComponentName(it, system)) }.toTypedArray()) { _, which ->
                val component = componentsToShow[which]
                binding.viewLayoutEditor.addLayoutComponent(component)
            }
        } else {
            dialogBuilder.setMessage(R.string.no_more_components)
        }

        dialogBuilder.showInCurrentWindow()
    }

    private fun openMenu() {
        listener?.onStoreLayoutChanges()
        val values = MenuOption.entries
        val options = Array(values.size) { i -> resources.getString(values[i].stringRes) }

        MaterialAlertDialogBuilder(context)
            .setTitle(R.string.menu)
            .setItems(options) { _, which -> onMenuOptionSelected(values[which]) }
            .setNegativeButton(R.string.cancel, null)
            .showInCurrentWindow()
    }

    private fun onMenuOptionSelected(option: MenuOption) {
        when (option) {
            MenuOption.ADD_COMPONENT -> openButtonsMenu()
            MenuOption.PROPERTIES -> openPropertiesDialog()
            MenuOption.BACKGROUNDS -> openBackgroundsConfigDialog()
            MenuOption.GRID -> openGridDialog()
            MenuOption.REVERT -> viewModel.revertLayoutChanges()
            MenuOption.RESET -> viewModel.resetLayout()
            MenuOption.SAVE -> withLayoutName { saveLayout() }
            MenuOption.SAVE_AND_EXIT -> withLayoutName { listener?.onSaveLayoutAndExit() }
            MenuOption.EXIT_WITHOUT_SAVING -> exitWithoutSaving()
        }
    }

    private fun saveLayout() {
        listener?.onSaveLayout()
        Toast.makeText(context, R.string.layout_saved, Toast.LENGTH_SHORT).show()
    }

    private fun exitWithoutSaving() {
        // Stored again because the menu only blocks its own window, so the editor on the other display may have changed while it was open
        listener?.onStoreLayoutChanges()
        if (viewModel.hasUnsavedChanges()) {
            MaterialAlertDialogBuilder(context)
                .setTitle(R.string.layout_editor_discard_changes_title)
                .setMessage(R.string.layout_editor_discard_changes_message)
                .setPositiveButton(R.string.discard) { _, _ -> listener?.onExit() }
                .setNegativeButton(R.string.cancel, null)
                .showInCurrentWindow()
        } else {
            listener?.onExit()
        }
    }

    private fun openPropertiesDialog() {
        listener?.onStoreLayoutChanges()
        showLayoutPropertiesDialog = true
    }

    private fun openBackgroundsConfigDialog() {
        listener?.onStoreLayoutChanges()
        showBackgroundPropertiesDialog = true
    }

    /** Shows the snap grid setting, saved straight to the preferences the editors read. */
    private fun openGridDialog() {
        val gridSettings = LayoutEditorGridSettings(context)
        val gridSizeButtons = mapOf(
            LayoutEditorGridSize.SMALL to R.id.button_grid_small,
            LayoutEditorGridSize.MEDIUM to R.id.button_grid_medium,
            LayoutEditorGridSize.LARGE to R.id.button_grid_large,
        )
        val dialogBuilder = MaterialAlertDialogBuilder(context)
        val dialogBinding = DialogLayoutEditorGridBinding.inflate(LayoutInflater.from(dialogBuilder.context))

        dialogBinding.switchSnapToGrid.isChecked = gridSettings.isSnapEnabled
        dialogBinding.switchSnapToGrid.setOnCheckedChangeListener { _, isChecked -> gridSettings.isSnapEnabled = isChecked }
        dialogBinding.toggleGroupGridSize.check(gridSizeButtons.getValue(gridSettings.gridSize))
        dialogBinding.toggleGroupGridSize.addOnButtonCheckedListener { _, checkedId, isChecked ->
            if (isChecked) {
                gridSizeButtons.entries.firstOrNull { it.value == checkedId }?.let { gridSettings.gridSize = it.key }
            }
        }

        dialogBuilder
            .setTitle(R.string.layout_editor_grid)
            .setView(dialogBinding.root)
            .setPositiveButton(R.string.done, null)
            .showInCurrentWindow()
    }

    /** Runs [action] now if the layout has a name, otherwise once the user gives it one. */
    private fun withLayoutName(action: () -> Unit) {
        if (viewModel.currentLayoutHasName()) {
            action()
        } else {
            showLayoutNameInputDialog(action)
        }
    }

    private fun showLayoutNameInputDialog(onNameSet: () -> Unit) {
        nameInputDialogState.show(
            initialText = resources.getString(R.string.custom_layout_default_name),
            onConfirm = {
                // The editor on the other display may have changed while the dialog was open
                listener?.onStoreLayoutChanges()
                viewModel.setCurrentLayoutName(it)
                onNameSet()
            },
            keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Sentences, imeAction = ImeAction.Done),
        )
    }

    /** Shows an [AlertDialog] on a window that is not the main app window, as needed on a secondary display. */
    private fun AlertDialog.Builder.showInCurrentWindow(): AlertDialog {
        val dialog = create()
        dialog.window?.apply {
            setType(WindowManager.LayoutParams.TYPE_APPLICATION_ATTACHED_DIALOG)
            attributes.token = this@LayoutEditorManagerView.windowToken
        }
        dialog.show()
        return dialog
    }
}