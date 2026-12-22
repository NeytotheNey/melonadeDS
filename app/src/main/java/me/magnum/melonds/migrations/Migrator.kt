package me.magnum.melonds.migrations

import android.content.Context
import android.content.SharedPreferences
import androidx.core.content.edit
import androidx.core.content.pm.PackageInfoCompat
import me.magnum.melonds.utils.PackageManagerCompat

class Migrator(
    context: Context,
    private val sharedPreferences: SharedPreferences,
    private val getCurrentVersion: () -> Long = {
        PackageInfoCompat.getLongVersionCode(PackageManagerCompat.getPackageInfo(context.packageManager, context.packageName, 0))
    },
) {
    private val migrations = mutableListOf<Migration>()

    fun registerMigration(migration: Migration) {
        if (migrations.find { it.from == migration.from } != null) {
            throw Exception("Migration from version ${migration.from} already exists")
        }

        migrations.add(migration)
    }

    fun performMigrations() {
        if (!mustPerformMigrations())
            return

        getMigrationsToPerform().forEach {
            it.migrate()
        }
        sharedPreferences.edit {
            putLong("last_version", getCurrentVersion())
        }
    }

    private fun mustPerformMigrations(): Boolean {
        return !sharedPreferences.contains("last_version") || getLastVersion() < getCurrentVersion()
    }

    private fun getMigrationsToPerform(): List<Migration> {
        val fromVersion = getLastVersion()
        val toVersion = getCurrentVersion()

        return migrations
                .sortedBy { it.from }
                .filter { it.from >= fromVersion && it.to <= toVersion }
    }

    private fun getLastVersion(): Long {
        // Without a stored version no migration runs: an old one would empty current-format data files.
        // The cost: a migration added later is skipped once if the preferences are lost on the first start after that update.
        return sharedPreferences.getLong("last_version", getCurrentVersion())
    }
}