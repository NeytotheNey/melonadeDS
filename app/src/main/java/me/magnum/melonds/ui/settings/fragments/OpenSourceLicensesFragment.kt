package me.magnum.melonds.ui.settings.fragments

import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.Toast
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalUriHandler
import androidx.compose.ui.platform.UriHandler
import androidx.compose.ui.unit.dp
import androidx.fragment.app.Fragment
import com.mikepenz.aboutlibraries.ui.compose.android.produceLibraries
import com.mikepenz.aboutlibraries.ui.compose.m3.LibrariesContainer
import com.mikepenz.aboutlibraries.ui.compose.variant.LibraryDetailMode
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.ui.settings.settingsContentPadding
import me.magnum.melonds.ui.settings.settingsPageView

/** Third-party code and licenses, generated at build time by AboutLibraries. */
class OpenSourceLicensesFragment : Fragment(), PreferenceFragmentTitleProvider {

    override fun getTitle() = getString(R.string.about_open_source_licenses)

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, savedInstanceState: Bundle?): View {
        return settingsPageView {
            TerminalMaterialTheme { OpenSourceLicensesScreen() }
        }
    }
}

/** The library list is made of Material components, so it gets a Material theme with the Terminal colors, font and square corners. */
@Composable
private fun TerminalMaterialTheme(content: @Composable () -> Unit) {
    val colors = TerminalTheme.colors
    val scheme = (if (colors.dark) darkColorScheme() else lightColorScheme()).copy(
        primary = colors.selected,
        onPrimary = colors.onSelected,
        background = colors.ground,
        onBackground = colors.ink,
        surface = colors.ground,
        onSurface = colors.ink,
        surfaceVariant = colors.cellOff,
        onSurfaceVariant = colors.dim,
        surfaceContainerLow = colors.ground,
        surfaceContainer = colors.ground,
        surfaceContainerHigh = colors.ground,
        surfaceContainerHighest = colors.ground,
        outline = colors.line,
        outlineVariant = colors.line,
    )
    val mono = TerminalTheme.typography.mono14.fontFamily
    val typography = MaterialTheme.typography.run {
        copy(
            titleLarge = titleLarge.copy(fontFamily = mono),
            titleMedium = titleMedium.copy(fontFamily = mono),
            titleSmall = titleSmall.copy(fontFamily = mono),
            bodyLarge = bodyLarge.copy(fontFamily = mono),
            bodyMedium = bodyMedium.copy(fontFamily = mono),
            bodySmall = bodySmall.copy(fontFamily = mono),
            labelLarge = labelLarge.copy(fontFamily = mono),
            labelMedium = labelMedium.copy(fontFamily = mono),
            labelSmall = labelSmall.copy(fontFamily = mono),
        )
    }
    val square = RoundedCornerShape(0.dp)
    MaterialTheme(scheme, shapes = Shapes(square, square, square, square, square), typography = typography) {
        CompositionLocalProvider(LocalContentColor provides colors.ink, content = content)
    }
}

@Composable
private fun OpenSourceLicensesScreen() {
    val libraries by produceLibraries(R.raw.aboutlibraries)
    val context = LocalContext.current
    val uriHandler = LocalUriHandler.current
    // The link chips open their URL with LocalUriHandler, which throws when no app can open it
    val safeUriHandler = remember(context, uriHandler) {
        object : UriHandler {
            override fun openUri(uri: String) {
                try {
                    uriHandler.openUri(uri)
                } catch (_: IllegalArgumentException) {
                    Toast.makeText(context, R.string.about_link_open_failed, Toast.LENGTH_SHORT).show()
                }
            }
        }
    }

    CompositionLocalProvider(LocalUriHandler provides safeUriHandler) {
        LibrariesContainer(
            libraries = libraries,
            modifier = Modifier.fillMaxSize(),
            contentPadding = settingsContentPadding(bottom = 16.dp),
            // Sheet, not dialog: the dialog renders HTML and drops the GPL's angle-bracket addresses
            detailMode = LibraryDetailMode.Sheet,
        )
    }
}
