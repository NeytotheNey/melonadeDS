package me.magnum.melonds.ui.layouts

import android.os.Bundle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import androidx.appcompat.app.AppCompatActivity
import androidx.compose.ui.res.stringResource
import dagger.hilt.android.AndroidEntryPoint
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.impl.layout.DeviceLayoutDisplayMapper
import me.magnum.melonds.ui.layouts.ui.LayoutsScreen
import me.magnum.melonds.ui.layouts.viewmodel.LayoutsViewModel
import me.magnum.melonds.ui.theme.MelonTheme
import javax.inject.Inject

@AndroidEntryPoint
class LayoutListActivity : AppCompatActivity() {
    companion object {
        // The RomSystem whose layouts are listed; missing means DS
        const val KEY_SYSTEM = "system"
    }

    private val viewModel: LayoutsViewModel by viewModels()

    @Inject
    lateinit var deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        setContent {
            MelonTheme {
                val title = when (viewModel.system) {
                    RomSystem.DS -> R.string.ds_layouts
                    RomSystem.GBA -> R.string.gba_layouts
                }
                LayoutsScreen(
                    viewModel = viewModel,
                    system = viewModel.system,
                    title = stringResource(title),
                    deviceLayoutDisplayMapper = deviceLayoutDisplayMapper,
                    onNavigateBack = ::finish,
                )
            }
        }
    }
}