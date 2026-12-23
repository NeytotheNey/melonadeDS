package me.magnum.melonds.ui.settings.fragments

import android.content.ActivityNotFoundException
import android.content.Intent
import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.Toast
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.requiredSize
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.res.colorResource
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.core.net.toUri
import androidx.fragment.app.Fragment
import me.magnum.melonds.BuildConfig
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.terminal.TerminalBigText
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.settings.LINK_ARROW
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.ui.settings.SettingsActivity
import me.magnum.melonds.ui.settings.SettingsGroupLabel
import me.magnum.melonds.ui.settings.SettingsPageRow
import me.magnum.melonds.ui.settings.settingsContentPadding
import me.magnum.melonds.ui.settings.settingsPageView

private const val SOURCE_CODE_URL = "https://github.com/NeytotheNey/melonadeDS"
private const val UPSTREAM_SOURCE_CODE_URL = "https://github.com/rafaelvcaetano/melonDS-android"

/** Settings > About: version, credits, license notices and source links that the GPL-3 and bundled licenses require. */
class AboutFragment : Fragment(), PreferenceFragmentTitleProvider {

    private companion object {
        // Hash of the GPL-3 entry in config/licenses, which holds the text of the root LICENSE file
        const val GPL_LICENSE_HASH = "GPL-3.0-only"
    }

    // About is only shown in SettingsActivity
    private val settingsActivity get() = requireActivity() as SettingsActivity

    override fun getTitle() = getString(R.string.settings_about)

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, savedInstanceState: Bundle?): View {
        return settingsPageView {
            AboutScreen(
                onOpenGplClick = { settingsActivity.showPage(LicenseTextFragment.newInstance(GPL_LICENSE_HASH, R.string.about_gpl)) },
                onOpenSourceLicensesClick = { settingsActivity.showPage(OpenSourceLicensesFragment()) },
                onSourceCodeClick = { openUrl(SOURCE_CODE_URL) },
                onUpstreamSourceCodeClick = { openUrl(UPSTREAM_SOURCE_CODE_URL) },
            )
        }
    }

    private fun openUrl(url: String) {
        try {
            startActivity(Intent(Intent.ACTION_VIEW, url.toUri()))
        } catch (_: ActivityNotFoundException) {
            Toast.makeText(requireContext(), R.string.about_link_open_failed, Toast.LENGTH_SHORT).show()
        }
    }
}

@Composable
private fun AboutScreen(
    onOpenGplClick: () -> Unit,
    onOpenSourceLicensesClick: () -> Unit,
    onSourceCodeClick: () -> Unit,
    onUpstreamSourceCodeClick: () -> Unit,
) {
    LazyColumn(modifier = Modifier.fillMaxSize(), contentPadding = settingsContentPadding(bottom = 12.dp)) {
        item {
            AppHeader()
        }
        item {
            SettingsGroupLabel(stringResource(R.string.about_credits))
            AboutText(stringResource(R.string.about_credits_text))
        }
        item {
            SettingsGroupLabel(stringResource(R.string.about_licenses))
            // The GPL-3's "Appropriate Legal Notices": copyright, no warranty, and where to read the license (the next row)
            AboutText(stringResource(R.string.about_legal_notice))
            SettingsPageRow(stringResource(R.string.about_gpl), stringResource(R.string.about_gpl_summary), onOpenGplClick)
            SettingsPageRow(stringResource(R.string.about_open_source_licenses), stringResource(R.string.about_open_source_licenses_summary), onOpenSourceLicensesClick)
        }
        item {
            SettingsGroupLabel(stringResource(R.string.about_source_code))
            SettingsPageRow(stringResource(R.string.about_source_code_melonadeds), SOURCE_CODE_URL.removePrefix("https://"), onSourceCodeClick, end = LINK_ARROW)
            SettingsPageRow(stringResource(R.string.about_source_code_upstream), UPSTREAM_SOURCE_CODE_URL.removePrefix("https://"), onUpstreamSourceCodeClick, end = LINK_ARROW)
        }
    }
}

@Composable
private fun AboutText(text: String) {
    TerminalText(text, Modifier.padding(horizontal = 10.dp, vertical = 8.dp), TerminalTheme.typography.mono13)
}

@Composable
private fun AppHeader() {
    Row(
        modifier = Modifier.fillMaxWidth().padding(start = 10.dp, end = 10.dp, bottom = 12.dp),
        horizontalArrangement = Arrangement.spacedBy(16.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        AppIcon()
        Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
            TerminalBigText(stringResource(R.string.app_name), 42.dp)
            TerminalText(stringResource(R.string.about_version, BuildConfig.VERSION_NAME), style = TerminalTheme.typography.mono13, color = TerminalTheme.colors.dim)
        }
    }
}

/** The launcher icon from its adaptive layers, with the 108 dp foreground scaled 1.5x inside a square box, as a launcher crops it. */
@Composable
private fun AppIcon() {
    val iconSize = 80.dp
    Box(Modifier.size(iconSize).clipToBounds().background(colorResource(R.color.launcherBackground)), contentAlignment = Alignment.Center) {
        Image(
            modifier = Modifier.requiredSize(iconSize * 1.5f),
            painter = painterResource(R.drawable.ic_launcher_foreground),
            contentDescription = null,
        )
    }
}
