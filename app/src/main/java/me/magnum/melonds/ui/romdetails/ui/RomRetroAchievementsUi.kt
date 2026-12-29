package me.magnum.melonds.ui.romdetails.ui

import androidx.compose.foundation.focusable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.retroachievements.RAUserAchievement
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.TerminalLoading
import me.magnum.melonds.ui.common.achievements.ui.model.AchievementUiModel
import me.magnum.melonds.ui.common.component.dialog.DialogButton
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.preference.SETTING_ROW_PADDING
import me.magnum.melonds.ui.common.preference.activeRow
import me.magnum.melonds.ui.common.terminal.CellBar
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.common.terminal.terminalDashedDivider
import me.magnum.melonds.ui.romdetails.model.AchievementBucketUiModel
import me.magnum.melonds.ui.romdetails.model.AchievementSetUiModel
import me.magnum.melonds.ui.romdetails.model.RomAchievementsSummary
import me.magnum.melonds.ui.romdetails.model.RomRetroAchievementsUiState
import me.magnum.melonds.ui.romdetails.ui.preview.mockRAAchievementPreview
import me.magnum.melonds.ui.theme.MelonTheme
import me.magnum.rcheevosapi.model.RAAchievement
import me.magnum.rcheevosapi.model.RAAchievementSet
import java.net.URL

private const val SETS_TABS_ITEM_TYPE = "sets"
private const val HEADER_ITEM_TYPE = "header"
private const val ACHIEVEMENT_ITEM_TYPE = "achievement"

/** The game's achievements, with their bars in [barColor], or why there are none to show. */
@Composable
fun RomRetroAchievementsUi(
    modifier: Modifier,
    contentPadding: PaddingValues,
    retroAchievementsUiState: RomRetroAchievementsUiState,
    barColor: Color,
    onLogin: (username: String, password: String) -> Unit,
    onRetryLoad: () -> Unit,
    onViewAchievement: (RAAchievement) -> Unit,
) {
    when (retroAchievementsUiState) {
        is RomRetroAchievementsUiState.LoggedOut -> LoggedOut(
            modifier = modifier.padding(contentPadding),
            state = retroAchievementsUiState,
            onLogin = onLogin,
        )
        is RomRetroAchievementsUiState.Loading -> TerminalLoading(modifier.padding(contentPadding).focusable())
        is RomRetroAchievementsUiState.Ready -> {
            if (retroAchievementsUiState.hasAchievements()) {
                Ready(
                    modifier = modifier,
                    contentPadding = contentPadding,
                    content = retroAchievementsUiState,
                    barColor = barColor,
                    onViewAchievement = onViewAchievement,
                )
            } else {
                NoAchievements(modifier.padding(contentPadding))
            }
        }
        is RomRetroAchievementsUiState.LoginError -> LoginError(modifier = modifier.padding(contentPadding), onLogin = onLogin)
        is RomRetroAchievementsUiState.AchievementLoadError -> LoadError(modifier = modifier.padding(contentPadding), onRetry = onRetryLoad)
    }
}

@Composable
private fun LoggedOut(
    modifier: Modifier,
    state: RomRetroAchievementsUiState.LoggedOut,
    onLogin: (username: String, password: String) -> Unit,
) {
    LoginMessage(modifier, stringResource(id = R.string.retro_achievements_login_description), state.existingUsername, onLogin)
}

@Composable
private fun LoginError(
    modifier: Modifier,
    onLogin: (username: String, password: String) -> Unit,
) {
    LoginMessage(modifier, stringResource(id = R.string.retro_achievements_login_error), existingUsername = null, onLogin)
}

@Composable
private fun LoginMessage(modifier: Modifier, text: String, existingUsername: String?, onLogin: (username: String, password: String) -> Unit) {
    var showLoginPopup by rememberSaveable { mutableStateOf(false) }

    Message(modifier, text, stringResource(id = R.string.login_with_retro_achievements)) { showLoginPopup = true }

    if (showLoginPopup) {
        RetroAchievementsLoginDialog(
            existingUsername = existingUsername,
            onDismiss = { showLoginPopup = false },
            onLogin = { username, password ->
                onLogin(username, password)
                showLoginPopup = false
            },
        )
    }
}

@Composable
private fun LoadError(
    modifier: Modifier,
    onRetry: () -> Unit,
) {
    Message(modifier, stringResource(id = R.string.retro_achievements_load_error), stringResource(id = R.string.retry), onRetry)
}

/** [text] in the middle over a button that helps; it scrolls in a low window. */
@Composable
private fun Message(modifier: Modifier, text: String, action: String, onAction: () -> Unit) {
    Column(
        modifier = modifier.verticalScroll(rememberScrollState()).padding(horizontal = 24.dp, vertical = 16.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp, Alignment.CenterVertically),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        TerminalText(text, Modifier.widthIn(max = 480.dp), textAlign = TextAlign.Center)
        DialogButton(action, onClick = onAction)
    }
}

@Composable
private fun NoAchievements(modifier: Modifier) {
    Box(
        modifier = modifier.padding(32.dp),
        contentAlignment = Alignment.Center,
    ) {
        TerminalText(stringResource(id = R.string.retro_achievements_no_achievements), Modifier.focusable(), textAlign = TextAlign.Center)
    }
}

@Composable
private fun Ready(
    modifier: Modifier,
    contentPadding: PaddingValues,
    content: RomRetroAchievementsUiState.Ready,
    barColor: Color,
    onViewAchievement: (RAAchievement) -> Unit,
) {
    var selectedSetId by rememberSaveable {
        mutableLongStateOf(content.sets.first().setId)
    }
    val selectedSet = remember(selectedSetId) {
        content.sets.first { it.setId == selectedSetId }
    }

    val layoutDirection = LocalLayoutDirection.current
    val listState = rememberLazyListState()
    LazyColumn(
        modifier = modifier.onKeyEvent { keyEvent ->
            if (keyEvent.type == KeyEventType.KeyDown) {
                val indexOffset = when (keyEvent.key) {
                    Key.ButtonL2 -> -1
                    Key.ButtonR2 -> 1
                    else -> 0
                }.let {
                    // Flip offset direction for RTL layouts
                    if (layoutDirection == LayoutDirection.Ltr) it else -it
                }

                val selectedSetIndex = content.sets.indexOfFirst { it.setId == selectedSetId }
                if (indexOffset != 0 && selectedSetIndex + indexOffset in content.sets.indices) {
                    selectedSetId = content.sets[selectedSetIndex + indexOffset].setId
                    true
                } else {
                    false
                }
            } else {
                false
            }
        },
        state = listState,
        contentPadding = contentPadding,
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        if (content.sets.size > 1) {
            item(contentType = SETS_TABS_ITEM_TYPE) {
                AchievementsMultiSetTabRow(
                    sets = content.sets,
                    selectedSetId = selectedSetId,
                    onSetSelected = { selectedSetId = it },
                )
            }
        }

        item(contentType = HEADER_ITEM_TYPE) {
            Header(
                modifier = Modifier.pageWidth(),
                achievementsSummary = selectedSet.setSummary,
                barColor = barColor,
            )
        }

        items(
            items = selectedSet.buckets.flatMap { it.achievements },
            contentType = { ACHIEVEMENT_ITEM_TYPE },
        ) { userAchievement ->
            RomAchievementUi(
                modifier = Modifier.pageWidth(),
                achievementModel = userAchievement,
                barColor = barColor,
                onViewAchievement = { onViewAchievement(userAchievement.actualAchievement()) },
            )
        }
    }
}

/** The set's points and mode, and how many of its achievements the player has, as a number and a bar. */
@Composable
private fun Header(
    modifier: Modifier,
    achievementsSummary: RomAchievementsSummary,
    barColor: Color,
) {
    val colors = TerminalTheme.colors
    val style = TerminalTheme.typography.mono13
    val focus = rememberPixelFocus()
    Column(
        modifier = modifier
            .then(focus.modifier)
            .activeRow(focus.showsRing)
            .focusable()
            .semantics(mergeDescendants = true) { }
            .terminalDashedDivider(colors.line)
            .padding(horizontal = SETTING_ROW_PADDING, vertical = 14.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        FlowRow(Modifier.fillMaxWidth(), Arrangement.SpaceBetween, Arrangement.spacedBy(4.dp)) {
            val mode = stringResource(if (achievementsSummary.forHardcoreMode) R.string.ra_mode_hardcore else R.string.ra_mode_softcore)
            TerminalText("${achievementsSummary.totalPoints} ${stringResource(id = R.string.points_abbreviated)} · ${mode.terminalCaps()}", style = style, color = colors.ink)
            val completed = stringResource(
                id = R.string.completed_achievements,
                achievementsSummary.completedAchievements,
                achievementsSummary.totalAchievements,
                achievementsSummary.completedPercentage,
            )
            TerminalText(completed.terminalCaps(), style = style, color = colors.ink)
        }
        CellBar(achievementsSummary.completedAchievements, achievementsSummary.totalAchievements, if (focus.showsRing) colors.selected else barColor)
    }
}

@MelonPreviewSet
@Composable
private fun PreviewContent() {
    MelonTheme {
        Ready(
            modifier = Modifier.fillMaxSize(),
            contentPadding = PaddingValues(0.dp),
            content = RomRetroAchievementsUiState.Ready(
                listOf(
                    AchievementSetUiModel(
                        setId = 1,
                        setTitle = null,
                        setType = RAAchievementSet.Type.Core,
                        setIcon = URL("http://example.com/icon.png"),
                        setSummary = RomAchievementsSummary(true, 50, 20, 85),
                        buckets = listOf(
                            AchievementBucketUiModel(
                                bucket = AchievementBucketUiModel.Bucket.Locked,
                                achievements = listOf(
                                    AchievementUiModel.UserAchievementUiModel(RAUserAchievement(mockRAAchievementPreview(id = 1), false, false)),
                                    AchievementUiModel.UserAchievementUiModel(RAUserAchievement(mockRAAchievementPreview(id = 2, title = "This is another amazing achievement", description = "But this one cannot be missed."), false, false)),
                                ),
                            )
                        ),
                    ),
                    AchievementSetUiModel(
                        setId = 2,
                        setTitle = "Special Challenge",
                        setType = RAAchievementSet.Type.Bonus,
                        setIcon = URL("http://example.com/icon.png"),
                        setSummary = RomAchievementsSummary(true, 20, 4, 12),
                        buckets = listOf(
                            AchievementBucketUiModel(
                                bucket = AchievementBucketUiModel.Bucket.Locked,
                                achievements = listOf(
                                    AchievementUiModel.UserAchievementUiModel(RAUserAchievement(mockRAAchievementPreview(id = 1), false, false)),
                                    AchievementUiModel.UserAchievementUiModel(RAUserAchievement(mockRAAchievementPreview(id = 2, title = "This is a subset achievement", description = "This is part of the special subset"), false, false)),
                                ),
                            )
                        ),
                    ),
                ),
            ),
            barColor = TerminalTheme.colors.selected,
            onViewAchievement = {},
        )
    }
}

@MelonPreviewSet
@Composable
private fun PreviewLoggedOut() {
    MelonTheme {
        LoggedOut(
            modifier = Modifier.fillMaxSize(),
            state = RomRetroAchievementsUiState.LoggedOut(null),
            onLogin = { _, _ -> },
        )
    }
}

@MelonPreviewSet
@Composable
private fun PreviewLoginError() {
    MelonTheme {
        LoginError(
            modifier = Modifier.fillMaxSize(),
            onLogin = { _, _ -> },
        )
    }
}

@MelonPreviewSet
@Composable
private fun PreviewLoadError() {
    MelonTheme {
        LoadError(
            modifier = Modifier.fillMaxSize(),
            onRetry = { },
        )
    }
}
