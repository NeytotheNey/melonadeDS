package me.magnum.melonds.common.contracts

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.provider.DocumentsContract
import androidx.activity.result.contract.ActivityResultContract
import me.magnum.melonds.impl.system.DualScreenLayoutController
import me.magnum.melonds.common.Permission

/** Picks a document from the initial Uri and mime types, and returns its Uri or null. */
class FilePickerContract(private val permission: Permission) : ActivityResultContract<Pair<Uri?, Array<String>?>, Uri?>() {

    override fun createIntent(context: Context, input: Pair<Uri?, Array<String>?>): Intent {
        DualScreenLayoutController.onOpeningOtherApp()
        val intent = Intent(Intent.ACTION_OPEN_DOCUMENT)
                .putExtra(Intent.EXTRA_MIME_TYPES, input.second ?: arrayOf("*/*"))
                .setType("*/*")
                .addCategory(Intent.CATEGORY_OPENABLE)
                .addFlags(permission.toFlags())

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && input.first != null) {
            intent.putExtra(DocumentsContract.EXTRA_INITIAL_URI, input.first)
        }

        return intent
    }

    override fun parseResult(resultCode: Int, intent: Intent?): Uri? {
        return if (intent == null || resultCode != Activity.RESULT_OK) {
            null
        } else {
            intent.data
        }
    }
}