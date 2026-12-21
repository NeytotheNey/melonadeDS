package me.magnum.melonds.playstore

import me.magnum.melonds.domain.model.appupdate.AppUpdate
import me.magnum.melonds.domain.repositories.UpdatesRepository

class PlayStoreUpdatesRepository : UpdatesRepository {
    override suspend fun checkNewUpdate(): Result<AppUpdate?> {
        return Result.success(null)
    }

    override fun skipUpdate(update: AppUpdate) {
        // The Play Store version has no update checks
    }

    override fun notifyUpdateDownloaded(update: AppUpdate) {
        // Do nothing
    }
}