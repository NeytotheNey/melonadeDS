package android.net

import android.os.Parcel

/**
 * A Uri a JVM test can build, since Uri.parse is a stub there; it is in android.net because Uri's constructor is package-private.
 * Only toString() works: every part throws, so a test of code that reads a part fails. Do not compare two with ==.
 */
class FakeUri(private val text: String) : Uri() {
    override fun buildUpon(): Builder = throw UnsupportedOperationException()
    override fun getAuthority(): String? = unsupported()
    override fun getEncodedAuthority(): String? = unsupported()
    override fun getEncodedFragment(): String? = unsupported()
    override fun getEncodedPath(): String? = unsupported()
    override fun getEncodedQuery(): String? = unsupported()
    override fun getEncodedSchemeSpecificPart(): String? = unsupported()
    override fun getEncodedUserInfo(): String? = unsupported()
    override fun getFragment(): String? = unsupported()
    override fun getHost(): String? = unsupported()
    override fun getLastPathSegment(): String? = unsupported()
    override fun getPath(): String? = unsupported()
    override fun getPathSegments(): List<String> = unsupported()
    override fun getPort(): Int = unsupported()
    override fun getQuery(): String? = unsupported()
    override fun getScheme(): String? = unsupported()
    override fun getSchemeSpecificPart(): String? = unsupported()
    override fun getUserInfo(): String? = unsupported()
    override fun isHierarchical(): Boolean = unsupported()
    override fun isRelative(): Boolean = unsupported()
    override fun toString(): String = text
    override fun describeContents(): Int = 0
    override fun writeToParcel(dest: Parcel, flags: Int) = throw UnsupportedOperationException()

    private fun unsupported(): Nothing = throw UnsupportedOperationException()
}
