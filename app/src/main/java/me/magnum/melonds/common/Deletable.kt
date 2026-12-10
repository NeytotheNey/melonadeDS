package me.magnum.melonds.common

/** An entity that can be soft-deleted but kept in memory. */
data class Deletable<T>(val data: T, val isDeleted: Boolean)

fun <T> List<Deletable<T>>.filterNotDeleted(): List<T> {
    return mapNotNull {
        if (it.isDeleted) {
            null
        } else {
            it.data
        }
    }
}