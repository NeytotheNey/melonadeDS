package me.magnum.melonds.migrations

import android.content.SharedPreferences
import androidx.core.content.edit

class Migration40to41(private val sharedPreferences: SharedPreferences) : Migration {

    override val from = 40
    override val to = 41

    override fun migrate() {
        // Trim usernames: they were stored with whitespace that the backend accepted but that broke signatures
        val raUsername = sharedPreferences.getString("ra_username", null)
        if (raUsername != null && raUsername.trim() != raUsername) {
            sharedPreferences.edit {
                putString("ra_username", raUsername.trim())
            }
        }
    }
}