package me.magnum.melonds.ui.backgrounds

import android.app.Activity
import android.content.Intent
import android.os.Bundle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import androidx.appcompat.app.AppCompatActivity
import androidx.compose.animation.EnterTransition
import androidx.compose.animation.ExitTransition
import androidx.compose.animation.ExperimentalSharedTransitionApi
import androidx.compose.animation.SharedTransitionLayout
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.runtime.getValue
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.compose.rememberNavController
import androidx.navigation.toRoute
import dagger.hilt.android.AndroidEntryPoint
import java.util.UUID
import me.magnum.melonds.domain.model.Background
import me.magnum.melonds.parcelables.BackgroundParcelable
import me.magnum.melonds.ui.backgrounds.ui.BackgroundListScreen
import me.magnum.melonds.ui.backgrounds.ui.BackgroundPreviewScreen
import me.magnum.melonds.ui.common.terminal.rememberTerminalMotion
import me.magnum.melonds.ui.theme.MelonTheme

@OptIn(ExperimentalSharedTransitionApi::class)
@AndroidEntryPoint
class BackgroundsActivity : AppCompatActivity() {
    companion object {
        const val KEY_INITIAL_BACKGROUND_ID = "initial_background_id"
        const val KEY_SELECTED_BACKGROUND_ID = "selected_background_id"
    }

    private val viewModel: BackgroundsViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)

        setContent {
            MelonTheme {
                val navController = rememberNavController()
                val fades = rememberTerminalMotion().wipes

                SharedTransitionLayout {
                    NavHost(
                        navController = navController,
                        startDestination = BackgroundsNavigation.BackgroundList,
                        popEnterTransition = { EnterTransition.None },
                        enterTransition = { if (fades) fadeIn() else EnterTransition.None },
                        popExitTransition = { if (fades) fadeOut() else ExitTransition.None },
                        predictivePopEnterTransition = { EnterTransition.None },
                        predictivePopExitTransition = { if (fades) fadeOut() else ExitTransition.None },
                    ) {
                        composable<BackgroundsNavigation.BackgroundList> {
                            BackgroundListScreen(
                                viewModel = viewModel,
                                onBackgroundSelected = ::onBackgroundSelected,
                                sharedTransitionScope = this@SharedTransitionLayout,
                                animatedContentScope = this@composable,
                                onPreviewBackgroundClick = {
                                    navController.navigate(BackgroundsNavigation.BackgroundPreview(BackgroundParcelable.fromBackground(it)))
                                },
                                onBackClick = { finish() },
                            )
                        }
                        composable<BackgroundsNavigation.BackgroundPreview>(typeMap = BackgroundsNavigation.BackgroundPreview.typeMap) {
                            val route = it.toRoute<BackgroundsNavigation.BackgroundPreview>()
                            BackgroundPreviewScreen(
                                background = route.backgroundParcelable.toBackground(),
                                sharedTransitionScope = this@SharedTransitionLayout,
                                animatedContentScope = this@composable,
                                onBackClick = { navController.navigateUp() },
                            )
                        }
                    }
                }
            }
        }
    }

    private fun onBackgroundSelected(background: Background?) {
        setSelectedBackgroundId(background?.id)
        finish()
    }

    private fun setSelectedBackgroundId(backgroundId: UUID?) {
        val intent = Intent().apply {
            putExtra(KEY_SELECTED_BACKGROUND_ID, backgroundId?.toString())
        }
        setResult(Activity.RESULT_OK, intent)
    }
}
