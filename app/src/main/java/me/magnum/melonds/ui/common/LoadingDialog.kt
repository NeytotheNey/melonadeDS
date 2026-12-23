package me.magnum.melonds.ui.common

import android.content.Context
import android.graphics.Color
import android.os.Bundle
import androidx.activity.ComponentDialog
import androidx.compose.ui.platform.ComposeView
import androidx.core.graphics.drawable.toDrawable
import me.magnum.melonds.ui.theme.MelonTheme

class LoadingDialog(context: Context) : ComponentDialog(context) {

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(ComposeView(context).apply { setContent { MelonTheme { TerminalLoadingBox() } } })
        setCancelable(false)
        setCanceledOnTouchOutside(false)
        window?.setBackgroundDrawable(Color.TRANSPARENT.toDrawable())
    }
}
