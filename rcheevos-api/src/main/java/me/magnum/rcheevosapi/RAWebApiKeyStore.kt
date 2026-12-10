package me.magnum.rcheevosapi

/** Where the user's own Web API key is kept; it is as sensitive as a password, so nothing may log it. */
interface RAWebApiKeyStore {
    fun getApiKey(): String?
    fun storeApiKey(apiKey: String)
    fun clearApiKey()
}
