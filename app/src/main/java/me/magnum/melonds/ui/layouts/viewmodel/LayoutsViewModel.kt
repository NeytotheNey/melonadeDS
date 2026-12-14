package me.magnum.melonds.ui.layouts.viewmodel

import androidx.lifecycle.SavedStateHandle
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.onEach
import kotlinx.coroutines.launch
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.repositories.LayoutsRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.ui.layouts.LayoutListActivity
import me.magnum.melonds.ui.layouts.model.SelectedLayout
import java.util.UUID
import javax.inject.Inject

@HiltViewModel
class LayoutsViewModel @Inject constructor(
    layoutsRepository: LayoutsRepository,
    private val settingsRepository: SettingsRepository,
    savedStateHandle: SavedStateHandle,
) : BaseLayoutsViewModel(layoutsRepository) {

    val system = savedStateHandle.get<RomSystem>(LayoutListActivity.KEY_SYSTEM) ?: RomSystem.DS

    private val _selectedLayoutId = MutableStateFlow(SelectedLayout(settingsRepository.getSelectedLayoutId(system), SelectedLayout.SelectionReason.INITIAL_SELECTION))
    override val selectedLayoutId = _selectedLayoutId.asStateFlow()

    init {
        viewModelScope.launch {
            layoutsRepository.getLayouts(system)
                .onEach { layouts ->
                    val currentSelectedLayoutId = selectedLayoutId.value.layoutId
                    // If the currently selected layout cannot be found in the layouts list, it was deleted. Fallback to the default layout
                    if (!layouts.any { it.id == currentSelectedLayoutId }) {
                        applyFallbackLayout()
                    }
                }
                .collect(_layouts)
        }
    }

    override fun setSelectedLayoutId(id: UUID?) {
        if (id != null) {
            setSelectedLayout(id, SelectedLayout.SelectionReason.SELECTED_BY_USER)
        }
    }

    override fun applyFallbackLayout() {
        setSelectedLayout(LayoutConfiguration.defaultId(system), SelectedLayout.SelectionReason.SELECTED_BY_FALLBACK)
    }

    private fun setSelectedLayout(id: UUID, reason: SelectedLayout.SelectionReason) {
        settingsRepository.setSelectedLayoutId(system, id)
        _selectedLayoutId.value = SelectedLayout(id, reason)
    }
}