package me.magnum.melonds.impl.system

import android.app.Activity
import android.app.ActivityOptions
import android.content.Context
import android.content.Intent
import android.graphics.drawable.Drawable
import android.graphics.drawable.InsetDrawable
import androidx.core.content.ContextCompat
import dagger.hilt.android.qualifiers.ApplicationContext
import me.magnum.melonds.R
import me.magnum.melonds.impl.diagnostics.DebugLog
import java.text.Collator
import javax.inject.Inject

/** The installed apps with a launcher entry, one of which can change places with a GBA game on a dual-screen handheld. */
class CompanionApps @Inject constructor(@ApplicationContext private val context: Context) {

    data class App(val packageName: String, val name: String)

    /** The icon of the choice [value], a package name or [MASCOT], as data for Coil (`CoilCompanionIconFetcher`). */
    data class Icon(val value: String)

    /** The apps to choose from, by name; slow, since it reads every app's name. */
    fun getChoices(): List<App> {
        val packageManager = context.packageManager
        val launcherEntries = packageManager.queryIntentActivities(Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER), 0)
        return toChoices(launcherEntries.map { App(it.activityInfo.packageName, it.loadLabel(packageManager).toString()) }, context.packageName)
    }

    /** The launcher icon of an app, or the splash screen's drawing of Rind for [MASCOT]; slow, and throws when the app is gone. */
    fun loadIcon(icon: Icon): Drawable {
        // The negative inset cuts off most of the empty margin that the splash screen needs
        if (icon.value == MASCOT) return InsetDrawable(ContextCompat.getDrawable(context, R.drawable.splash_rind)!!, -0.25f)
        val packageManager = context.packageManager
        return packageManager.getActivityIcon(packageManager.getLaunchIntentForPackage(icon.value) ?: error("No launcher entry"))
    }

    /** Starts [packageName] on display [displayId] from [activity], which brings its open task there; false when it is gone, disabled or refuses. */
    fun start(activity: Activity, packageName: String, displayId: Int): Boolean {
        return runCatching {
            val intent = context.packageManager.getLaunchIntentForPackage(packageName) ?: error("No launcher entry")
            activity.startActivity(intent, ActivityOptions.makeBasic().setLaunchDisplayId(displayId).toBundle())
        }.onFailure { DebugLog.warn("CompanionApps", "Could not start the companion app $packageName: $it") }.isSuccess
    }

    companion object {
        /** The setting's value for the mascot in place of an app; no package name can have an @. */
        const val MASCOT = "@rind"

        /** One entry for each app in [launcherEntries] by name, without our own. */
        fun toChoices(launcherEntries: List<App>, ownPackageName: String): List<App> {
            return launcherEntries.filter { it.packageName != ownPackageName }
                .distinctBy { it.packageName }
                .sortedWith(compareBy(Collator.getInstance()) { it.name })
        }
    }
}
