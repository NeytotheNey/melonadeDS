package me.magnum.melonds

import android.app.Activity
import android.app.Application
import android.app.UiModeManager
import android.content.Context
import android.os.Build
import android.os.Bundle
import androidx.annotation.RequiresApi
import androidx.appcompat.app.AppCompatDelegate
import androidx.core.app.NotificationChannelCompat
import androidx.core.app.NotificationManagerCompat
import androidx.core.content.getSystemService
import androidx.preference.PreferenceManager
import androidx.hilt.work.HiltWorkerFactory
import androidx.work.Configuration
import dagger.hilt.android.HiltAndroidApp
import kotlinx.coroutines.DelicateCoroutinesApi
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.GlobalScope
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.drop
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.impl.emulator.SaveFileWriter
import me.magnum.melonds.impl.uridelegates.UriFileHandler
import me.magnum.melonds.impl.uridelegates.UriHandler
import me.magnum.melonds.domain.model.Theme
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.lua.LuaScriptStorage
import me.magnum.melonds.impl.backup.PendingSettingsRestore
import me.magnum.melonds.impl.diagnostics.DebugLogRecorder
import me.magnum.melonds.impl.system.AppForegroundStateObserver
import me.magnum.melonds.impl.system.AppIconSwitcher
import me.magnum.melonds.ui.common.DualScreenLayoutController
import me.magnum.melonds.ui.theme.applyTerminalStyle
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
    @Inject lateinit var saveFileWriter: SaveFileWriter
    @Inject lateinit var debugLogRecorder: DebugLogRecorder
    @Inject lateinit var luaScriptStorage: LuaScriptStorage
    @Inject lateinit var dualScreenLayoutController: DualScreenLayoutController
    @Inject lateinit var appForegroundStateObserver: AppForegroundStateObserver
    @Inject lateinit var appIconSwitcher: AppIconSwitcher

    private val activeActivities = mutableSetOf<Activity>()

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
        applyTerminalStyle()
        dualScreenLayoutController.register(this)
        applyAppIcon()
        performMigrations()
        deleteOldLuaScriptCopies()
        MelonDSAndroidInterface.setup(UriFileHandler(this, uriHandler, saveFileWriter))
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
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                    applySystemNightMode(it)
                } else {
                    AppCompatDelegate.setDefaultNightMode(it.nightMode)
                }
            }
        }
    }

    /** The system keeps this mode for the next launches, so the splash screen it draws matches the app's theme. */
    @RequiresApi(Build.VERSION_CODES.S)
    private fun applySystemNightMode(theme: Theme) {
        val nightMode = when (theme) {
            Theme.LIGHT, Theme.MANILA -> UiModeManager.MODE_NIGHT_NO
            Theme.DARK -> UiModeManager.MODE_NIGHT_YES
            // Clears the app's own mode, unlike what the name says
            Theme.SYSTEM -> UiModeManager.MODE_NIGHT_AUTO
        }
        getSystemService<UiModeManager>()?.setApplicationNightMode(nightMode)
    }

    private fun trackActivities() {
        registerActivityLifecycleCallbacks(object : ActivityLifecycleCallbacks {
            override fun onActivityPreCreated(activity: Activity, savedInstanceState: Bundle?) {
                activity.theme.applyTerminalStyle(settingsRepository.getTerminalStyle())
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
    private fun applyTerminalStyle() {
        // Views made with the application context read this theme
        theme.applyTerminalStyle(settingsRepository.getTerminalStyle())
        // Changed in place, so that the settings screen keeps its place; dialogs opened later read the new colors
        GlobalScope.launch(Dispatchers.Main) {
            settingsRepository.observeTerminalStyle().distinctUntilChanged().drop(1).collect { style ->
                theme.applyTerminalStyle(style)
                activeActivities.forEach { it.theme.applyTerminalStyle(style) }
            }
        }
    }

    @OptIn(DelicateCoroutinesApi::class)
    private fun applyAppIcon() {
        GlobalScope.launch(Dispatchers.Main) {
            // Not at once: Android closes the task started from the old icon, with the game in it
            appForegroundStateObserver.onAppMovedToBackgroundEvent.collect {
                if (dualScreenLayoutController.canCloseTasks()) {
                    withContext(Dispatchers.IO) { appIconSwitcher.show(settingsRepository.getAppIcon()) }
                }
            }
        }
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