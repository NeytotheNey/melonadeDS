package me.magnum.melonds.ui.common

import android.content.Context
import android.graphics.Rect
import android.util.AttributeSet
import android.widget.FrameLayout
import androidx.core.view.isVisible
import me.magnum.melonds.domain.model.input.ControllerStyle
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.domain.model.layout.PositionedLayoutComponent
import me.magnum.melonds.domain.model.layout.UILayout
import me.magnum.melonds.ui.layouteditor.model.LayoutTarget

open class LayoutView(context: Context, attrs: AttributeSet?) : FrameLayout(context, attrs) {

    protected lateinit var viewBuilderFactory: LayoutComponentViewBuilderFactory
    protected val views = mutableMapOf<LayoutComponent, LayoutComponentView>()

    var controllerStyle = ControllerStyle.CLASSIC

    /** LayoutConfiguration.areButtonsSwapped of the layout shown. */
    var areButtonsSwapped = false
        set(value) {
            if (value == field) return
            field = value
            views.values.forEach { viewBuilderFactory.getLayoutComponentViewBuilder(it.component).arrangeButtons(it.view, it.spacing, value) }
        }

    /** Whether a swipe from the screen edge that starts on a control stays with the control, instead of being the back gesture. */
    var areControlsKeptFromBackGesture = true
        set(value) {
            if (value == field) return
            field = value
            updateGestureExclusion()
        }

    init {
        layoutDirection = LAYOUT_DIRECTION_LTR
    }

    // Component views draw their own pressed state, so the layout being pressed shouldn't propagate to them
    override fun dispatchSetPressed(pressed: Boolean) {}

    fun setLayoutComponentViewBuilderFactory(factory: LayoutComponentViewBuilderFactory) {
        viewBuilderFactory = factory
    }

    open fun instantiateLayout(layoutConfiguration: UILayout, layoutTarget: LayoutTarget = LayoutTarget.MAIN_SCREEN) {
        destroyLayout()
        loadLayout(layoutConfiguration, layoutTarget)
    }

    open fun destroyLayout() {
        views.clear()
        removeAllViews()
    }

    fun getInstantiatedComponents(): List<LayoutComponent> {
        return views.keys.toList()
    }

    fun getLayoutComponentViews(): List<LayoutComponentView> {
        return views.values.toList()
    }

    fun getLayoutComponentView(layoutComponent: LayoutComponent): LayoutComponentView? {
        return views[layoutComponent]
    }

    private fun loadLayout(layout: UILayout, layoutTarget: LayoutTarget) {
        val components = when(layoutTarget) {
            LayoutTarget.MAIN_SCREEN -> layout.mainScreenLayout.components
            LayoutTarget.SECONDARY_SCREEN -> layout.secondaryScreenLayout.components
        }
        if (components == null) return

        val screens = components.filter { it.isScreen() }.sortedBy { if (it.onTop) 0 else 1 }
        val others = components.filterNot { it.isScreen() }

        (screens + others).forEach {
            views[it.component] = addPositionedLayoutComponent(it)
        }
    }

    protected fun addPositionedLayoutComponent(layoutComponent: PositionedLayoutComponent): LayoutComponentView {
        val viewBuilder = viewBuilderFactory.getLayoutComponentViewBuilder(layoutComponent.component)
        val view = viewBuilder.build(context, controllerStyle, layoutComponent.spacing, areButtonsSwapped)

        val viewParams = LayoutParams(layoutComponent.rect.width, layoutComponent.rect.height).apply {
            leftMargin = layoutComponent.rect.x
            topMargin = layoutComponent.rect.y
        }

        val viewLayoutComponent = LayoutComponentView(view, viewBuilder.getAspectRatio(), layoutComponent.component).apply {
            baseAlpha = layoutComponent.alpha
            setHighlighted(false)
            onTop = layoutComponent.onTop
            spacing = layoutComponent.spacing
        }

        if (layoutComponent.isScreen()) {
            // Screens should be below other views
            addView(view, 0, viewParams)
        } else {
            addView(view, viewParams)
        }

        onLayoutComponentViewAdded(viewLayoutComponent)
        return viewLayoutComponent
    }

    protected open fun onLayoutComponentViewAdded(layoutComponentView: LayoutComponentView) {
    }

    override fun onLayout(changed: Boolean, left: Int, top: Int, right: Int, bottom: Int) {
        super.onLayout(changed, left, top, right, bottom)
        updateGestureExclusion()
    }

    // Set here for all controls: with a rect on each control's own view, Android misses the move of one that was at the window's top left
    private fun updateGestureExclusion() {
        systemGestureExclusionRects = if (areControlsKeptFromBackGesture) {
            // Not the screens: they can cover a whole edge, which would leave no place for the back gesture
            views.values.filter { !it.component.isScreen() && it.view.isVisible }.map { Rect(it.view.left, it.view.top, it.view.right, it.view.bottom) }
        } else {
            emptyList()
        }
    }
}