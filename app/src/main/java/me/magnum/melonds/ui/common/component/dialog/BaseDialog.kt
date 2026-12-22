package me.magnum.melonds.ui.common.component.dialog

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialogDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import me.magnum.melonds.ui.common.DetachedDialog

@Composable
fun BaseDialog(
    title: String,
    onDismiss: () -> Unit,
    content: @Composable (PaddingValues) -> Unit,
    buttons: (@Composable () -> Unit)? = null,
    allowContentScroll: Boolean = true,
) {
    DetachedDialog(
        onDismissRequest = onDismiss,
        //properties = DialogProperties(decorFitsSystemWindows = false),
    ) {
        Card(
            modifier = Modifier.fillMaxWidth().safeDrawingPadding(),
            shape = AlertDialogDefaults.shape,
            colors = CardDefaults.cardColors(containerColor = AlertDialogDefaults.containerColor),
            border = dialogBorder(),
        ) {
            Column(Modifier.fillMaxWidth()) {
                Box(
                    modifier = Modifier
                        .heightIn(min = 64.dp)
                        .padding(horizontal = 24.dp),
                    contentAlignment = Alignment.CenterStart,
                ) {
                    Text(
                        text = title,
                        style = MaterialTheme.typography.titleLarge,
                        fontWeight = FontWeight.Bold,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis,
                    )
                }

                Column(modifier = if (allowContentScroll) Modifier.verticalScroll(rememberScrollState()) else Modifier) {
                    if (allowContentScroll) {
                        content(PaddingValues(horizontal = 24.dp))
                    } else {
                        Box(Modifier.weight(1f, fill = false)) {
                            content(PaddingValues(horizontal = 24.dp))
                        }
                    }

                    buttons?.let {
                        Row(
                            modifier = Modifier.fillMaxWidth()
                                .padding(start = 24.dp, top = 8.dp, end = 8.dp, bottom = 8.dp),
                            horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End)
                        ) {
                            buttons()
                        }
                    }
                }
            }
        }
    }
}

/** The line around dialogs, which keeps them apart from a black screen. */
@Composable
fun dialogBorder() = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant)

@Composable
fun DialogButton(
    text: String,
    enabled: Boolean = true,
    onClick: () -> Unit,
) {
    TextButton(
        onClick = onClick,
        enabled = enabled,
        shape = MaterialTheme.shapes.small,
    ) {
        Text(text.uppercase())
    }
}