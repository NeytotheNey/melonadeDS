package me.magnum.melonds.domain.model

import android.net.Uri
import com.google.gson.annotations.SerializedName
import java.util.UUID

// The alternates are the obfuscated names that the 1.0.0 release stored
data class Background(
    @SerializedName("id", alternate = ["a"])
    val id: UUID?,
    @SerializedName("name", alternate = ["b"])
    val name: String,
    @SerializedName("uri", alternate = ["c"])
    val uri: Uri,
)