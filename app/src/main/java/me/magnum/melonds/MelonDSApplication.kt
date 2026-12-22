package me.magnum.melonds

import android.app.Activity
import android.app.Application
import android.content.Context
import android.content.pm.ActivityInfo
import android.os.Bundle
import androidx.appcompat.app.AppCompatDelegate
import androidx.core.app.NotificationChannelCompat
import androidx.core.app.NotificationManagerCompat
import androidx.preference.PreferenceManager
import androidx.hilt.work.HiltWorkerFactory
import androidx.work.Configuration
import com.google.android.material.color.DynamicColors
import com.google.android.material.color.DynamicColorsOptions
import dagger.hilt.android.HiltAndroidApp
import kotlinx.coroutines.DelicateCoroutinesApi
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.GlobalScope
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.drop
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch
import me.magnum.melonds.impl.uridelegates.UriFileHandler
import me.magnum.melonds.impl.uridelegates.UriHandler
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.lua.LuaScriptStorage
import me.magnum.melonds.impl.backup.PendingSettingsRestore
import me.magnum.melonds.impl.diagnostics.DebugLogRecorder
import me.magnum.melonds.ui.common.DualScreenLayoutController
import me.magnum.melonds.ui.theme.applyTerminalAccent
import me.magnum.melonds.migrations.Migrator
import javax.inject.Inject

@HiltAndroidApp
class MelonDSApplication : Application(), Configuration.Provider {
    companion object {
        const val NOTIFICATION_CHANNEL_ID_BACKGROUND_TASKS = "channel_cheat_importing"

        init {
            System.loadLibrary("melonDS-android-frontend")
        }
    }

    @Inject lateinit var workerFactory: HiltWorkerFactory
    @Inject lateinit var settingsRepository: SettingsRepository
    @Inject lateinit var migrator: Migrator
    @Inject lateinit var uriHandler: UriHandler
    @Inject lateinit var debugLogRecorder: DebugLogRecorder
    @Inject lateinit var luaScriptStorage: LuaScriptStorage
    @Inject lateinit var dualScreenLayoutController: DualScreenLayoutController

    private val activeActivities = mutableSetOf<Activity>()

    val dynamicColorsOptions: DynamicColorsOptions by lazy {
        DynamicColorsOptions.Builder()
            .setThemeOverlay(R.style.ThemeOverlay_MelonDS_DynamicColors)
            .setPrecondition { _, _ -> settingsRepository.isDynamicColorsEnabled() }
            .build()
    }

    override fun attachBaseContext(base: Context) {
        super.attachBaseContext(base)
        // Built by hand: a settings restore must run before content providers, Hilt injection and migrations
        PendingSettingsRestore(this, PreferenceManager.getDefaultSharedPreferences(this)).applyIfPending()
    }

    override fun onCreate() {
        super.onCreate()
        // First, so that the debug log (if it's on) covers the rest of the start-up
        debugLogRecorder.start()
        createNotificationChannels()
        applyTheme()
        trackActivities()
        applyTerminalAccent()
        applyDynamicColors()
        dualScreenLayoutController.register(this)
        performMigrations()
        deleteOldLuaScriptCopies()
        MelonDSAndroidInterface.setup(UriFileHandler(this, uriHandler))
    }

    private fun createNotificationChannels() {
        val defaultChannel = NotificationChannelCompat.Builder(NOTIFICATION_CHANNEL_ID_BACKGROUND_TASKS, NotificationManagerCompat.IMPORTANCE_LOW)
            .setName(getString(R.string.notification_channel_background_tasks))
            .build()

        val notificationManager = NotificationManagerCompat.from(this)
        notificationManager.createNotificationChannel(defaultChannel)
    }

    @OptIn(DelicateCoroutinesApi::class)
    private fun applyTheme() {
        GlobalScope.launch(Dispatchers.Main) {
            settingsRepository.observeTheme().collect {
                AppCompatDelegate.setDefaultNightMode(it.nightMode)
            }
        }
    }

    private fun trackActivities() {
        registerActivityLifecycleCallbacks(object : ActivityLifecycleCallbacks {
            override fun onActivityPreCreated(activity: Activity, savedInstanceState: Bundle?) {
                activity.theme.applyTerminalAccent(settingsRepository.getTerminalStyle().accent)
            }

            override fun onActivityCreated(activity: Activity, savedInstanceState: Bundle?) {
                activeActivities.add(activity)
            }

            override fun onActivityDestroyed(activity: Activity) {
                activeActivities.remove(activity)
            }

            override fun onActivityStarted(activity: Activity) {}
            override fun onActivityResumed(activity: Activity) {}
            override fun onActivityPaused(activity: Activity) {}
            override fun onActivityStopped(activity: Activity) {}
            override fun onActivitySaveInstanceState(activity: Activity, outState: Bundle) {}
        })
    }

    @OptIn(DelicateCoroutinesApi::class)
    private fun applyTerminalAccent() {
        // Views made with the application context read this theme
        theme.applyTerminalAccent(settingsRepository.getTerminalStyle().accent)
        // Changed in place, so that the settings screen keeps its place; dialogs opened later read the new color
        GlobalScope.launch(Dispatchers.Main) {
            settingsRepository.observeTerminalStyle().map { it.accent }.distinctUntilChanged().drop(1).collect { accent ->
                theme.applyTerminalAccent(accent)
                activeActivities.forEach { it.theme.applyTerminalAccent(accent) }
            }
        }
    }

    @OptIn(DelicateCoroutinesApi::class)
    private fun applyDynamicColors() {
        DynamicColors.applyToActivitiesIfAvailable(this, dynamicColorsOptions)

        if (!DynamicColors.isDynamicColorAvailable()) {
            return
        }

        // Dynamic colors apply at creation, so recreate activities on change except those handling UI mode changes
        GlobalScope.launch(Dispatchers.Main) {
            settingsRepository.observeDynamicColorsEnabled().distinctUntilChanged().drop(1).collect {
                activeActivities.filterNot { it.handlesUiModeChanges() }.forEach { it.recreate() }
            }
        }
    }

    private fun Activity.handlesUiModeChanges(): Boolean {
        val activityInfo = packageManager.getActivityInfo(componentName, 0)
        return activityInfo.configChanges and ActivityInfo.CONFIG_UI_MODE != 0
    }

    private fun performMigrations() {
        migrator.performMigrations()
    }

    @OptIn(DelicateCoroutinesApi::class)
    private fun deleteOldLuaScriptCopies() {
        GlobalScope.launch(Dispatchers.IO) {
            luaScriptStorage.deleteOldScriptCopies()
        }
    }

    override fun onTerminate() {
        super.onTerminate()
        MelonDSAndroidInterface.cleanup()
    }

    override val workManagerConfiguration: Configuration get() {
        return Configuration.Builder()
            .setWorkerFactory(workerFactory)
            .build()
    }
}