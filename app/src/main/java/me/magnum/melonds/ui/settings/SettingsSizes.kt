package me.magnum.melonds.ui.settings

// The Duo's lower screen, about 555dp wide, is the smallest that has room for both sides
private const val TWO_SIDES_MIN_WIDTH = 520
private const val COMPACT_MAX_HEIGHT = 480
private const val MENU_WIDTH = 270
private const val MENU_MAX_SHARE = 0.4f
private const val PREVIEW_WIDTH = 300
private const val PAGE_WITH_PREVIEW_MIN_WIDTH = 560
private const val PREVIEW_CARD_MIN_HEIGHT = 640
private const val PREVIEW_CARD_WITH_RESUME_MIN_HEIGHT = 800

/** Where Settings puts its parts in a window [widthDp] by [heightDp]; all sizes are in dp. */
internal class SettingsSizes(private val widthDp: Int, private val heightDp: Int) {

    /** Whether the main page and the open page are side by side. */
    val isTwoSides = widthDp >= TWO_SIDES_MIN_WIDTH

    /** Whether the window is so low that the header has to be small. */
    val isCompact = isTwoSides && heightDp < COMPACT_MAX_HEIGHT

    /** The space at the window's sides, over the header and under the pages. */
    val sideMargin = if (isTwoSides) 20 else 12
    val topMargin = if (isCompact) 8 else if (isTwoSides) 16 else 12
    val bottomMargin = if (isCompact) 8 else if (isTwoSides) 18 else 12

    /** The space between the menu, the page and the preview. */
    val gap = if (isTwoSides) 16 else 12

    /** The corner cut of the page's panel. */
    val panelCut = if (isTwoSides) 24 else 20

    /** The space between a page and its panel's frame; the rows add their own, and the focus stays clear of the cut corners. */
    val pagePadding = if (isTwoSides) 14 else 8
    val pagePaddingVertical = if (isTwoSides) 12 else 14

    /** The width of the main page beside the open page. */
    val menuWidth = minOf(MENU_WIDTH, (widthDp * MENU_MAX_SHARE).toInt())

    /** Whether the Appearance page keeps enough width with its preview beside it. */
    val hasPreviewColumn = isTwoSides && widthDp - 2 * sideMargin - menuWidth - 2 * gap - PREVIEW_WIDTH >= PAGE_WITH_PREVIEW_MIN_WIDTH

    /** Whether there is room for the Appearance page's preview over it, and for the RESUME block under that. */
    val hasPreviewCard = !isTwoSides && heightDp >= PREVIEW_CARD_MIN_HEIGHT
    val hasResumeInCard = hasPreviewCard && heightDp >= PREVIEW_CARD_WITH_RESUME_MIN_HEIGHT
}
