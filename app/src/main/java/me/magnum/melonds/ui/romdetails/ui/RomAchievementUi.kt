package me.magnum.melonds.ui.romdetails.ui

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.text.BasicText
import androidx.compose.foundation.text.InlineTextContent
import androidx.compose.foundation.text.appendInlineContent
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalInspectionMode
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.Placeholder
import androidx.compose.ui.text.PlaceholderVerticalAlign
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import coil.compose.AsyncImage
import coil.request.ImageRequest
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.retroachievements.RARuntimeUserAchievement
import me.magnum.melonds.domain.model.retroachievements.RAUserAchievement
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.achievements.ui.model.AchievementUiModel
import me.magnum.melonds.ui.common.component.dialog.DialogButton
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.preference.SETTING_ROW_PADDING
import me.magnum.melonds.ui.common.preference.activeRow
import me.magnum.melonds.ui.common.terminal.CellBar
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.common.terminal.terminalDashedDivider
import me.magnum.melonds.ui.romdetails.ui.preview.mockRAAchievementPreview
import me.magnum.melonds.ui.theme.MelonTheme
import java.net.URL

private val BADGE_SIZE = 52.dp
private val BADGE_GAP = 14.dp

/** An achievement as a flat row with its badge, points and state (none while it [isPending], earned but not sent); a tap shows all of its text and the way to its page. */
@Composable
fun RomAchievementUi(
    modifier: Modifier,
    achievementModel: AchievementUiModel,
    onViewAchievement: () -> Unit,
    barColor: Color = TerminalTheme.colors.selected,
    isPending: Boolean = false,
) {
    val (bodyFocusRequester, linkFocusRequester) = remember { FocusRequester.createRefs() }
    var expanded by remember(achievementModel) { mutableStateOf(false) }
    val achievement = achievementModel.actualAchievement()
    val isUnlocked = achievementModel.isUnlocked(isPending)
    val colors = TerminalTheme.colors
    val focus = rememberPixelFocus()
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val active = focus.showsRing || pressed

    Column(
        modifier = modifier
            .focusRequester(bodyFocusRequester)
            .focusProperties {
                end = if (expanded) linkFocusRequester else FocusRequester.Default
            }
            .then(focus.modifier)
            .activeRow(active)
            .terminalDashedDivider(colors.line, SETTING_ROW_PADDING + BADGE_SIZE + BADGE_GAP)
            .clickable(interactionSource, indication = null) { expanded = !expanded }
            .heightIn(min = 76.dp)
            .padding(horizontal = SETTING_ROW_PADDING, vertical = 10.dp),
        verticalArrangement = Arrangement.Center,
    ) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(BADGE_GAP)) {
            Badge(if (isUnlocked != false) achievement.badgeUrlUnlocked else achievement.badgeUrlLocked)
            AchievementTexts(achievementModel, expanded, active, barColor, Modifier.weight(1f))
            AchievementEnd(achievement.points, isUnlocked, active)
        }
        if (expanded) {
            Column(Modifier.fillMaxWidth().padding(top = 10.dp), Arrangement.spacedBy(10.dp), Alignment.End) {
                if (achievement.isMissable()) MissableNote(if (active) colors.rowDetail else colors.dim)
                DialogButton(
                    text = stringResource(id = R.string.view_achievement),
                    modifier = Modifier
                        .focusRequester(linkFocusRequester)
                        .focusProperties { start = bodyFocusRequester },
                    onClick = onViewAchievement,
                )
            }
        }
    }
}

/** Whether the player has the achievement; null for one that is only being tried now, or [isPending], which RetroAchievements still counts as locked. */
internal fun AchievementUiModel.isUnlocked(isPending: Boolean): Boolean? = when {
    isPending -> null
    this is AchievementUiModel.RuntimeAchievementUiModel -> runtimeAchievement.userAchievement.isUnlocked
    this is AchievementUiModel.UserAchievementUiModel -> userAchievement.isUnlocked
    else -> null
}

@Composable
private fun Badge(url: URL) {
    if (LocalInspectionMode.current) {
        Box(Modifier.size(BADGE_SIZE).background(Color.Gray))
        return
    }
    AsyncImage(
        modifier = Modifier.size(BADGE_SIZE),
        model = ImageRequest.Builder(LocalContext.current).data(url.toString()).build(),
        contentDescription = null,
    )
}

@Composable
private fun AchievementTexts(achievementModel: AchievementUiModel, expanded: Boolean, active: Boolean, barColor: Color, modifier: Modifier) {
    val colors = TerminalTheme.colors
    val typography = TerminalTheme.typography
    val achievement = achievementModel.actualAchievement()
    val titleColor = if (active) colors.rowTitle else colors.ink
    val detailColor = if (active) colors.rowDetail else colors.dim
    val titleStyle = typography.mono14.spaced(0.04f)
    Column(modifier, verticalArrangement = Arrangement.spacedBy(3.dp)) {
        BasicText(
            text = buildAnnotatedString {
                append(achievement.getCleanTitle().terminalCaps())
                if (achievement.isMissable()) {
                    append(' ')
                    appendInlineContent(id = "icon-missable", alternateText = stringResource(id = R.string.achievement_missable))
                }
            },
            inlineContent = mapOf(
                "icon-missable" to InlineTextContent(Placeholder(titleStyle.fontSize, titleStyle.fontSize, PlaceholderVerticalAlign.Center)) {
                    MissableIcon(titleColor, Modifier.fillMaxSize())
                },
            ),
            style = titleStyle.copy(color = titleColor),
            maxLines = if (expanded) Int.MAX_VALUE else 1,
            overflow = TextOverflow.Ellipsis,
        )
        TerminalText(achievement.description, style = typography.mono12, color = detailColor, maxLines = if (expanded) Int.MAX_VALUE else 2)
        if (achievementModel is AchievementUiModel.RuntimeAchievementUiModel && achievementModel.hasProgress()) {
            val progress = achievementModel.runtimeAchievement.progress
            val target = achievementModel.runtimeAchievement.target
            Row(Modifier.padding(top = 3.dp), Arrangement.spacedBy(10.dp), Alignment.CenterVertically) {
                CellBar(progress, target, if (active) colors.selected else barColor, Modifier.weight(1f), height = 8.dp)
                TerminalText(stringResource(R.string.achievement_progress, progress, target), style = typography.mono12, color = detailColor, maxLines = 1)
            }
        }
    }
}

@Composable
private fun AchievementEnd(points: Int, isUnlocked: Boolean?, active: Boolean) {
    val colors = TerminalTheme.colors
    val typography = TerminalTheme.typography
    Column(horizontalAlignment = Alignment.End, verticalArrangement = Arrangement.spacedBy(3.dp)) {
        TerminalText("$points ${stringResource(id = R.string.points_abbreviated)}", style = typography.mono14, color = colors.ink, maxLines = 1)
        if (isUnlocked != null) {
            val state = stringResource(if (isUnlocked) R.string.retro_achievements_unlocked else R.string.retro_achievements_locked)
            val color = if (isUnlocked || active && !colors.dark) colors.ink else colors.dim
            TerminalText(state.terminalCaps(), style = typography.mono12, color = color, maxLines = 1)
        }
    }
}

@Composable
private fun MissableNote(color: Color) {
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
        MissableIcon(color, Modifier.size(14.dp))
        TerminalText(stringResource(id = R.string.achievement_missable_description), Modifier.weight(1f, fill = false), TerminalTheme.typography.mono12, color)
    }
}

@Composable
private fun MissableIcon(color: Color, modifier: Modifier) {
    Image(painterResource(id = R.drawable.ic_status_warn), contentDescription = null, modifier, colorFilter = ColorFilter.tint(color))
}

@MelonPreviewSet
@Composable
fun PreviewRomAchievementUi() {
    MelonTheme {
        RomAchievementUi(
            modifier = Modifier.fillMaxWidth(),
            achievementModel = AchievementUiModel.UserAchievementUiModel(
                userAchievement = RAUserAchievement(
                    achievement = mockRAAchievementPreview(),
                    isUnlocked = true,
                    forHardcoreMode = false,
                ),
            ),
            onViewAchievement = { },
        )
    }
}

@MelonPreviewSet
@Composable
fun PreviewRuntimeRomAchievementUi() {
    MelonTheme {
        RomAchievementUi(
            modifier = Modifier.fillMaxWidth(),
            achievementModel = AchievementUiModel.RuntimeAchievementUiModel(
                runtimeAchievement = RARuntimeUserAchievement(
                    userAchievement = RAUserAchievement(
                        achievement = mockRAAchievementPreview(),
                        isUnlocked = true,
                        forHardcoreMode = false,
                    ),
                    progress = 13,
                    target = 47,
                ),
            ),
            onViewAchievement = { },
        )
    }
}
