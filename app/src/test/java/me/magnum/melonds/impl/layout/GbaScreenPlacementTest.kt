package me.magnum.melonds.impl.layout

import me.magnum.melonds.domain.model.GbaGameScreen
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.impl.layout.GbaScreenPlacement.FreeScreenContent
import me.magnum.melonds.impl.layout.GbaScreenPlacement.WindowModeRule
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class GbaScreenPlacementTest {

    @Test
    fun theChosenScreenIsOneOfTwoBuiltInPanels() {
        assertEquals(0, GbaScreenPlacement.chosenDisplayId(GbaGameScreen.TOP, bottomPanelId = 2))
        assertEquals(2, GbaScreenPlacement.chosenDisplayId(GbaGameScreen.BOTTOM, bottomPanelId = 2))
        // One screen, or an external monitor beside it
        assertNull(GbaScreenPlacement.chosenDisplayId(GbaGameScreen.TOP, bottomPanelId = null))
        assertNull(GbaScreenPlacement.chosenDisplayId(GbaGameScreen.BOTTOM, bottomPanelId = null))
    }

    @Test
    fun aStartAvoidsAPanelThatIsOff() {
        assertEquals(2, GbaScreenPlacement.startDisplayId(GbaGameScreen.BOTTOM, bottomPanelId = 2) { true })
        assertEquals(0, GbaScreenPlacement.startDisplayId(GbaGameScreen.BOTTOM, bottomPanelId = 2) { it != 2 })
        assertEquals(2, GbaScreenPlacement.startDisplayId(GbaGameScreen.TOP, bottomPanelId = 2) { it != 0 })
        assertNull(GbaScreenPlacement.startDisplayId(GbaGameScreen.BOTTOM, bottomPanelId = null) { true })
    }

    @Test
    fun aMoveGoesToTheOtherBuiltInPanel() {
        assertEquals(2, GbaScreenPlacement.otherPanelId(gameDisplayId = 0, bottomPanelId = 2))
        assertEquals(0, GbaScreenPlacement.otherPanelId(gameDisplayId = 2, bottomPanelId = 2))
        assertNull(GbaScreenPlacement.otherPanelId(gameDisplayId = 0, bottomPanelId = null))
        // The game is on a monitor that is connected to a dual-screen handheld
        assertNull(GbaScreenPlacement.otherPanelId(gameDisplayId = 5, bottomPanelId = 2))
    }

    @Test
    fun aNewSessionMovesOnlyToTheChosenScreen() {
        assertEquals(2, GbaScreenPlacement.newSessionMoveDisplayId(GbaGameScreen.BOTTOM, gameDisplayId = 0, bottomPanelId = 2))
        assertEquals(0, GbaScreenPlacement.newSessionMoveDisplayId(GbaGameScreen.TOP, gameDisplayId = 2, bottomPanelId = 2))
        assertNull(GbaScreenPlacement.newSessionMoveDisplayId(GbaGameScreen.BOTTOM, gameDisplayId = 2, bottomPanelId = 2))
        assertNull(GbaScreenPlacement.newSessionMoveDisplayId(GbaGameScreen.TOP, gameDisplayId = 0, bottomPanelId = 2))
        assertNull(GbaScreenPlacement.newSessionMoveDisplayId(GbaGameScreen.BOTTOM, gameDisplayId = 0, bottomPanelId = null))
        assertNull(GbaScreenPlacement.newSessionMoveDisplayId(GbaGameScreen.TOP, gameDisplayId = 5, bottomPanelId = 2))
    }

    @Test
    fun aSessionsScreenIsCheckedOnceWhileResumedAndNotAsking() {
        assertTrue(GbaScreenPlacement.checksSessionScreen(isSessionChecked = false, isResumed = true, isStopQuestionPending = false))
        // The player may have moved the game since
        assertFalse(GbaScreenPlacement.checksSessionScreen(isSessionChecked = true, isResumed = true, isStopQuestionPending = false))
        assertFalse(GbaScreenPlacement.checksSessionScreen(isSessionChecked = false, isResumed = false, isStopQuestionPending = false))
        assertFalse(GbaScreenPlacement.checksSessionScreen(isSessionChecked = false, isResumed = true, isStopQuestionPending = true))
    }

    @Test
    fun theCompanionAppStartsOnlyForThePlayersMove() {
        fun appToStart(isPlayerMove: Boolean, content: FreeScreenContent) = GbaScreenPlacement.companionAppToStart(isPlayerMove, content, "com.example.dex")

        assertEquals("com.example.dex", appToStart(isPlayerMove = true, FreeScreenContent.APP))
        assertNull(appToStart(isPlayerMove = false, FreeScreenContent.APP))
        // The game's panel, or the mascot that the debug switch chose, is there in its place
        (FreeScreenContent.entries - FreeScreenContent.APP).forEach { assertNull(appToStart(isPlayerMove = true, it)) }
    }

    @Test
    fun aGamesPanelGoesBeforeTheMascotAndTheAppOnlyWhilePanelsAreOn() {
        fun content(hasGamePanel: Boolean, areGamePanelsOn: Boolean, isMascotChosen: Boolean = false, companionApp: String? = null): FreeScreenContent {
            return GbaScreenPlacement.freeScreenContent(hasGamePanel, areGamePanelsOn, isMascotChosen, companionApp)
        }

        // Whatever the companion app is, also with the mascot that the debug switch chose over an app
        assertEquals(FreeScreenContent.GAME_PANEL, content(hasGamePanel = true, areGamePanelsOn = true))
        assertEquals(FreeScreenContent.GAME_PANEL, content(hasGamePanel = true, areGamePanelsOn = true, isMascotChosen = true))
        assertEquals(FreeScreenContent.GAME_PANEL, content(hasGamePanel = true, areGamePanelsOn = true, companionApp = "com.example.dex"))
        assertEquals(FreeScreenContent.GAME_PANEL, content(hasGamePanel = true, areGamePanelsOn = true, isMascotChosen = true, companionApp = "com.example.dex"))
        // A game without a panel, and one with a panel while panels are off, are like any other game
        listOf(true to false, false to true, false to false).forEach { (hasGamePanel, areGamePanelsOn) ->
            assertEquals(FreeScreenContent.NOTHING, content(hasGamePanel, areGamePanelsOn))
            assertEquals(FreeScreenContent.MASCOT, content(hasGamePanel, areGamePanelsOn, isMascotChosen = true))
            assertEquals(FreeScreenContent.APP, content(hasGamePanel, areGamePanelsOn, companionApp = "com.example.dex"))
            assertEquals(FreeScreenContent.MASCOT, content(hasGamePanel, areGamePanelsOn, isMascotChosen = true, companionApp = "com.example.dex"))
        }
    }

    @Test
    fun theMascotIsPlacedOnlyBesideASettledGameInUse() {
        assertTrue(GbaScreenPlacement.placesMascot(isMoving = false, isResumed = true, isStopQuestionPending = false))
        assertFalse(GbaScreenPlacement.placesMascot(isMoving = true, isResumed = true, isStopQuestionPending = false))
        assertFalse(GbaScreenPlacement.placesMascot(isMoving = false, isResumed = false, isStopQuestionPending = false))
        assertFalse(GbaScreenPlacement.placesMascot(isMoving = false, isResumed = true, isStopQuestionPending = true))
    }

    @Test
    fun theMascotBelongsOnTheBuiltInPanelBesideTheGame() {
        fun displayId(content: FreeScreenContent = FreeScreenContent.MASCOT, gameDisplayId: Int = 0, bottomPanelId: Int? = 2): Int? {
            return GbaScreenPlacement.mascotDisplayId(content, closedContents = emptySet(), gameDisplayId, bottomPanelId)
        }

        assertEquals(2, displayId(gameDisplayId = 0))
        assertEquals(0, displayId(gameDisplayId = 2))
        assertEquals(2, displayId(FreeScreenContent.GAME_PANEL))
        assertNull(displayId(FreeScreenContent.APP))
        assertNull(displayId(FreeScreenContent.NOTHING))
        // One screen, or an external monitor beside it
        assertNull(displayId(bottomPanelId = null))
        // The game itself is on a monitor
        assertNull(displayId(gameDisplayId = 5))
    }

    @Test
    fun onlyWhatThePlayerClosedStaysAway() {
        fun displayId(content: FreeScreenContent, vararg closedContents: FreeScreenContent, gameDisplayId: Int = 0): Int? {
            return GbaScreenPlacement.mascotDisplayId(content, closedContents.toSet(), gameDisplayId, bottomPanelId = 2)
        }

        assertNull(displayId(FreeScreenContent.MASCOT, FreeScreenContent.MASCOT))
        assertNull(displayId(FreeScreenContent.GAME_PANEL, FreeScreenContent.GAME_PANEL))
        // A move does not bring it back
        assertNull(displayId(FreeScreenContent.MASCOT, FreeScreenContent.MASCOT, gameDisplayId = 2))
        // The settings put the other one there since
        assertEquals(2, displayId(FreeScreenContent.GAME_PANEL, FreeScreenContent.MASCOT))
        assertEquals(2, displayId(FreeScreenContent.MASCOT, FreeScreenContent.GAME_PANEL))
        // The player closed that one too
        assertNull(displayId(FreeScreenContent.MASCOT, FreeScreenContent.MASCOT, FreeScreenContent.GAME_PANEL))
        assertNull(displayId(FreeScreenContent.GAME_PANEL, FreeScreenContent.MASCOT, FreeScreenContent.GAME_PANEL))
    }

    @Test
    fun theMascotStartsOnceForEachPlaceAndNotOnAPanelThatIsOffOrHasAScreenOfOurs() {
        fun opens(shownDisplayId: Int?, shownContent: FreeScreenContent?, displayId: Int = 2, content: FreeScreenContent = FreeScreenContent.MASCOT, isPanelOn: Boolean = true, hasOurScreen: Boolean = false): Boolean {
            return GbaScreenPlacement.opensMascot(shownDisplayId, shownContent, displayId, content, isPanelOn, hasOurScreen)
        }

        assertTrue(opens(shownDisplayId = null, shownContent = null))
        // The game moved
        assertTrue(opens(shownDisplayId = 2, FreeScreenContent.MASCOT, displayId = 0))
        // Another app may cover him by now
        assertFalse(opens(shownDisplayId = 2, FreeScreenContent.MASCOT))
        assertFalse(opens(shownDisplayId = 2, FreeScreenContent.GAME_PANEL, content = FreeScreenContent.GAME_PANEL))
        assertFalse(opens(shownDisplayId = null, shownContent = null, isPanelOn = false))
        // The player changed the settings in the running game
        assertTrue(opens(shownDisplayId = 2, FreeScreenContent.MASCOT, content = FreeScreenContent.GAME_PANEL))
        assertTrue(opens(shownDisplayId = 2, FreeScreenContent.GAME_PANEL, content = FreeScreenContent.MASCOT))
        assertFalse(opens(shownDisplayId = 2, FreeScreenContent.GAME_PANEL, content = FreeScreenContent.MASCOT, isPanelOn = false))
        // In Settings beside the game, where the player may still be
        assertFalse(opens(shownDisplayId = 2, FreeScreenContent.MASCOT, content = FreeScreenContent.GAME_PANEL, hasOurScreen = true))
        assertFalse(opens(shownDisplayId = null, shownContent = null, content = FreeScreenContent.GAME_PANEL, hasOurScreen = true))
    }

    @Test
    fun theGameTakesTheKeysBackFromTheMascotButNotFromThePlayersOwnApp() {
        fun takes(isMascotInFront: Boolean = false, hasJustClosed: Boolean = false, isGameInFront: Boolean = false, isTaskResumed: Boolean = true, isMoving: Boolean = false): Boolean {
            return GbaScreenPlacement.takesFocusFromMascot(isMascotInFront, hasJustClosed, isGameInFront, isTaskResumed, isMoving)
        }

        // He came up, was touched, or the app over him closed
        assertTrue(takes(isMascotInFront = true))
        // The launcher came up from under him
        assertTrue(takes(hasJustClosed = true))
        assertFalse(takes(hasJustClosed = true, isGameInFront = true))
        // The player opened another app or the launcher on his screen
        assertFalse(takes())
        // The player left the game
        assertFalse(takes(isMascotInFront = true, isTaskResumed = false))
        assertFalse(takes(hasJustClosed = true, isTaskResumed = false))
        assertFalse(takes(isMascotInFront = true, isMoving = true))
    }

    @Test
    fun theMascotIsCoveredByAnotherAppAndNotBySleep() {
        assertTrue(GbaScreenPlacement.isMascotCovered(isDeviceInUse = true, isPanelOn = true))
        // The device goes to sleep while its panels still read as on, or wakes behind the lock screen
        assertFalse(GbaScreenPlacement.isMascotCovered(isDeviceInUse = false, isPanelOn = true))
        // His panel sleeps on its own
        assertFalse(GbaScreenPlacement.isMascotCovered(isDeviceInUse = true, isPanelOn = false))
    }

    @Test
    fun aLockedDeviceIsNotInUseAlsoWhenItIsAwake() {
        assertTrue(GbaScreenPlacement.isDeviceInUse(isInteractive = true, isLocked = false))
        assertFalse(GbaScreenPlacement.isDeviceInUse(isInteractive = true, isLocked = true))
        assertFalse(GbaScreenPlacement.isDeviceInUse(isInteractive = false, isLocked = false))
    }

    @Test
    fun aGameIsLeftOnlyForTheLauncherOrAnotherApp() {
        fun isLeft(isTaskResumed: Boolean = false, wasDeviceInUse: Boolean = true, isPanelOn: Boolean = true, isOtherAppOpened: Boolean = false): Boolean {
            return GbaScreenPlacement.isGameLeft(isTaskResumed, wasDeviceInUse, isPanelOn, isOtherAppOpened)
        }

        assertTrue(isLeft())
        // Settings opened from the game, or the game is back after a display move
        assertFalse(isLeft(isTaskResumed = true))
        // The device goes to sleep while the panel still reads as on, or wakes behind the lock screen
        assertFalse(isLeft(wasDeviceInUse = false))
        // The game's panel sleeps on its own
        assertFalse(isLeft(isPanelOn = false))
        // A file picker opened from Settings
        assertFalse(isLeft(isOtherAppOpened = true))
    }

    @Test
    fun theGameTakesTheFocusBackOnlyWhileItIsInUse() {
        assertTrue(GbaScreenPlacement.takesFocusFromCompanion(isCompanionStarted = true, isTopResumed = false, isResumed = true, isStopQuestionPending = false))
        assertFalse(GbaScreenPlacement.takesFocusFromCompanion(isCompanionStarted = false, isTopResumed = false, isResumed = true, isStopQuestionPending = false))
        // The companion app did not come to the front yet
        assertFalse(GbaScreenPlacement.takesFocusFromCompanion(isCompanionStarted = true, isTopResumed = true, isResumed = true, isStopQuestionPending = false))
        // Home right after the move
        assertFalse(GbaScreenPlacement.takesFocusFromCompanion(isCompanionStarted = true, isTopResumed = false, isResumed = false, isStopQuestionPending = false))
        assertFalse(GbaScreenPlacement.takesFocusFromCompanion(isCompanionStarted = true, isTopResumed = false, isResumed = true, isStopQuestionPending = true))
    }

    @Test
    fun onlyADsStartAfterAGbaGameOnTheBottomPanelLeavesIt() {
        assertTrue(GbaScreenPlacement.replacementLeavesBottomPanel(replacesGbaGame = true, isGbaStart = false, gameDisplayId = 2, bottomPanelId = 2))
        assertFalse(GbaScreenPlacement.replacementLeavesBottomPanel(replacesGbaGame = true, isGbaStart = true, gameDisplayId = 2, bottomPanelId = 2))
        assertFalse(GbaScreenPlacement.replacementLeavesBottomPanel(replacesGbaGame = true, isGbaStart = false, gameDisplayId = 0, bottomPanelId = 2))
        // A DS game that another app started on the bottom panel switches in place, as before
        assertFalse(GbaScreenPlacement.replacementLeavesBottomPanel(replacesGbaGame = false, isGbaStart = false, gameDisplayId = 2, bottomPanelId = 2))
        // A monitor
        assertFalse(GbaScreenPlacement.replacementLeavesBottomPanel(replacesGbaGame = true, isGbaStart = false, gameDisplayId = 5, bottomPanelId = null))
    }

    @Test
    fun theFocusIsRepairedOnlyWhenNothingElseHasIt() {
        assertTrue(GbaScreenPlacement.needsFocusRepair(isTopResumed = true, hasFocusedWindow = false, hasTwoPanels = true))
        // The player touched the app on the other screen, or left the game
        assertFalse(GbaScreenPlacement.needsFocusRepair(isTopResumed = false, hasFocusedWindow = false, hasTwoPanels = true))
        // The game or a dialog of ours
        assertFalse(GbaScreenPlacement.needsFocusRepair(isTopResumed = true, hasFocusedWindow = true, hasTwoPanels = true))
        // A phone, where the game never moves
        assertFalse(GbaScreenPlacement.needsFocusRepair(isTopResumed = true, hasFocusedWindow = false, hasTwoPanels = false))
    }

    @Test
    fun onlyAGbaGameLeavesTheOtherDisplayFree() {
        assertFalse(GbaScreenPlacement.showsPresentation(RomSystem.GBA))
        assertTrue(GbaScreenPlacement.showsPresentation(RomSystem.DS))
        // Firmware, or a game not known yet
        assertTrue(GbaScreenPlacement.showsPresentation(null))
    }

    @Test
    fun theOtherScreenFollowsEverySessionSwitch() {
        // DS to GBA, GBA to DS, GBA to firmware, firmware to GBA
        assertTrue(GbaScreenPlacement.keepsOtherScreenFree(current = false, isSessionKnown = true, system = RomSystem.GBA))
        assertFalse(GbaScreenPlacement.keepsOtherScreenFree(current = true, isSessionKnown = true, system = RomSystem.DS))
        assertFalse(GbaScreenPlacement.keepsOtherScreenFree(current = true, isSessionKnown = true, system = null))
        assertTrue(GbaScreenPlacement.keepsOtherScreenFree(current = false, isSessionKnown = true, system = RomSystem.GBA))
    }

    @Test
    fun aRomStillLoadingByUriKeepsTheCurrentState() {
        assertTrue(GbaScreenPlacement.keepsOtherScreenFree(current = true, isSessionKnown = false, system = null))
        assertFalse(GbaScreenPlacement.keepsOtherScreenFree(current = false, isSessionKnown = false, system = null))
    }

    @Test
    fun ourMenusOnTheOtherDisplayCloseWhoeverStartedTheGame() {
        val visible = listOf(
            // The library on the lower panel, with ROM details in the same task
            GbaScreenPlacement.VisibleTask(taskId = 12, displayId = 2),
            GbaScreenPlacement.VisibleTask(taskId = 12, displayId = 2),
            // Settings opened from the game, in the game's task
            GbaScreenPlacement.VisibleTask(taskId = 15, displayId = 0),
        )

        assertEquals(setOf(12), GbaScreenPlacement.tasksToClose(gameTaskId = 15, gameDisplayId = 0, visibleTasks = visible))
    }

    @Test
    fun aTaskOnTheGamesDisplayOrInTheGamesTaskStaysOpen() {
        val visible = listOf(GbaScreenPlacement.VisibleTask(taskId = 12, displayId = 2), GbaScreenPlacement.VisibleTask(taskId = 20, displayId = 0))

        // The game in the library's task on the lower panel
        assertEquals(setOf(20), GbaScreenPlacement.tasksToClose(gameTaskId = 12, gameDisplayId = 2, visibleTasks = visible))
        // The game shares the library's task, so nothing of ours is left on the other display
        assertEquals(emptySet<Int>(), GbaScreenPlacement.tasksToClose(gameTaskId = 12, gameDisplayId = 0, visibleTasks = visible.take(1)))
    }

    @Test
    fun theLibraryOpensAgainOnlyAfterAGbaGameStartedFromIt() {
        assertTrue(GbaScreenPlacement.opensLibraryAtExit(keepsOtherScreenFree = true, startedFromLibrary = true, hasOursUnderGame = false, isLibraryInReach = false))
        // A shortcut or a frontend: exit to whatever was there before
        assertFalse(GbaScreenPlacement.opensLibraryAtExit(keepsOtherScreenFree = true, startedFromLibrary = false, hasOursUnderGame = false, isLibraryInReach = false))
        // A DS game, also after a switch from GBA in the same activity
        assertFalse(GbaScreenPlacement.opensLibraryAtExit(keepsOtherScreenFree = false, startedFromLibrary = true, hasOursUnderGame = false, isLibraryInReach = false))
    }

    @Test
    fun theLibraryIsNotOpenedTwice() {
        // The game ran in the library's task, which shows the library when the game finishes
        assertFalse(GbaScreenPlacement.opensLibraryAtExit(keepsOtherScreenFree = true, startedFromLibrary = true, hasOursUnderGame = true, isLibraryInReach = false))
        // The player opened the library again with the app icon while the game ran
        assertFalse(GbaScreenPlacement.opensLibraryAtExit(keepsOtherScreenFree = true, startedFromLibrary = true, hasOursUnderGame = false, isLibraryInReach = true))
    }

    @Test
    fun aTaskWithALayoutEditorOrAnotherAppsRootStaysOpen() {
        val visible = listOf(
            // Backgrounds opened from a layout editor, which sits under it in the same task
            GbaScreenPlacement.VisibleTask(taskId = 30, displayId = 2, canClose = false),
            // Shortcut setup in the launcher's task
            GbaScreenPlacement.VisibleTask(taskId = 31, displayId = 2, canClose = false),
            GbaScreenPlacement.VisibleTask(taskId = 12, displayId = 2),
        )

        assertEquals(setOf(12), GbaScreenPlacement.tasksToClose(gameTaskId = 15, gameDisplayId = 0, visibleTasks = visible))
    }

    @Test
    fun aLiveEmulatorKeepsItsDisplayForAnyStartFromOurUi() {
        // A game an external launcher started on the second screen, then a GBA, DS or firmware start from the library
        assertEquals(2, GbaScreenPlacement.launchDisplayId(gbaDisplayId = 0, liveEmulatorDisplayId = 2))
        assertEquals(2, GbaScreenPlacement.launchDisplayId(gbaDisplayId = null, liveEmulatorDisplayId = 2))
        // DS alive on display 0: display 0, as defaultDisplayLaunchOptions gave before step 5
        assertEquals(0, GbaScreenPlacement.launchDisplayId(gbaDisplayId = 0, liveEmulatorDisplayId = 0))
    }

    @Test
    fun withoutALiveEmulatorAGbaGameStartsOnDisplayZeroAndDsAsBefore() {
        assertEquals(0, GbaScreenPlacement.launchDisplayId(gbaDisplayId = 0, liveEmulatorDisplayId = null))
        // Null: defaultDisplayLaunchOptions, as before step 5
        assertNull(GbaScreenPlacement.launchDisplayId(gbaDisplayId = null, liveEmulatorDisplayId = null))
    }

    @Test
    fun theFreeScreenIsReportedOnAChangeWhileStartedAndNotAsking() {
        assertTrue(GbaScreenPlacement.reportsFreeScreen(isChanged = true, isStarted = true, isStopQuestionPending = false))
        assertFalse(GbaScreenPlacement.reportsFreeScreen(isChanged = false, isStarted = true, isStopQuestionPending = false))
        assertFalse(GbaScreenPlacement.reportsFreeScreen(isChanged = true, isStarted = false, isStopQuestionPending = false))
        // A stopped GBA game brought forward only to ask about a DS start does not close the library
        assertFalse(GbaScreenPlacement.reportsFreeScreen(isChanged = true, isStarted = true, isStopQuestionPending = true))
    }

    @Test
    fun aLibraryOpenedDuringAGbaGameGoesBesideIt() {
        assertEquals(2, GbaScreenPlacement.otherDisplayId(gameDisplayId = 0, secondScreenId = 2))
        assertEquals(0, GbaScreenPlacement.otherDisplayId(gameDisplayId = 2, secondScreenId = 2))
        // The second screen went away
        assertNull(GbaScreenPlacement.otherDisplayId(gameDisplayId = 0, secondScreenId = null))
    }

    @Test
    fun aGbaGameOnTwoBuiltInPanelsHasItsOwnWindowModeRule() {
        assertEquals(WindowModeRule.GBA_PANELS, windowModeRule(gameDisplayId = 0))
        assertEquals(WindowModeRule.GBA_PANELS, windowModeRule(gameDisplayId = 2))
        assertEquals(WindowModeRule.GBA_PANELS, windowModeRule(isLock60HzEnabled = false))
    }

    @Test
    fun otherGamesFollowThe60HzLock() {
        // A DS session, a monitor beside two built-in panels, and one panel
        assertEquals(WindowModeRule.LOCK_60HZ, windowModeRule(isGbaSession = false))
        assertEquals(WindowModeRule.LOCK_60HZ, windowModeRule(gameDisplayId = 5))
        assertEquals(WindowModeRule.LOCK_60HZ, windowModeRule(bottomPanelId = null))
        assertEquals(WindowModeRule.NONE, windowModeRule(isGbaSession = false, isLock60HzEnabled = false))
        assertEquals(WindowModeRule.NONE, windowModeRule(gameDisplayId = 5, isLock60HzEnabled = false))
        assertEquals(WindowModeRule.NONE, windowModeRule(bottomPanelId = null, isLock60HzEnabled = false))
    }

    @Test
    fun fastForwardHasNoWindowMode() {
        assertEquals(WindowModeRule.NONE, windowModeRule(isFastForwarding = true))
        assertEquals(WindowModeRule.NONE, windowModeRule(isGbaSession = false, isFastForwarding = true))
    }

    private fun windowModeRule(
        isGbaSession: Boolean = true,
        gameDisplayId: Int = 0,
        bottomPanelId: Int? = 2,
        isLock60HzEnabled: Boolean = true,
        isFastForwarding: Boolean = false,
    ) = GbaScreenPlacement.windowModeRule(isGbaSession, gameDisplayId, bottomPanelId, isLock60HzEnabled, isFastForwarding)
}
