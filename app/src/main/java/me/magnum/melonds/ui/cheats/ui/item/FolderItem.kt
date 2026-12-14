package me.magnum.melonds.ui.cheats.ui.item

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Folder
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.CheatFolder
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.theme.MelonTheme

@Composable
fun FolderItem(
    modifier: Modifier,
    folder: CheatFolder,
    onClick: () -> Unit,
    onDeleteClick: () -> Unit,
) {
    var showFolderOptions by remember { mutableStateOf(false) }
    val (mainFocusRequester, optionsFocusRequester) = remember { FocusRequester.createRefs() }

    Row(
        modifier = modifier
            .focusRequester(mainFocusRequester)
            .focusProperties {
                end = optionsFocusRequester
            }
            .clickable { onClick() }
            .onKeyEvent {
                if (it.type == KeyEventType.KeyDown && it.key == Key.Menu) {
                    showFolderOptions = true
                    true
                } else {
                    false
                }
            }
            .padding(start = 16.dp),
        horizontalArrangement = Arrangement.spacedBy(32.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Icon(
            modifier = Modifier.padding(vertical = 12.dp).size(24.dp),
            imageVector = Icons.Filled.Folder,
            contentDescription = null,
            tint = MaterialTheme.colorScheme.primary,
        )
        Text(
            modifier = Modifier.weight(1f),
            text = folder.name,
        )

        IconButton(
            modifier = Modifier
                .focusRequester(optionsFocusRequester)
                .focusProperties {
                    start = mainFocusRequester
                },
            onClick = { showFolderOptions = true },
        ) {
            Icon(
                imageVector = Icons.Default.MoreVert,
                contentDescription = stringResource(R.string.options),
            )

            DropdownMenu(
                expanded = showFolderOptions,
                onDismissRequest = { showFolderOptions = false },
            ) {
                DropdownMenuItem(
                    text = { Text(stringResource(R.string.delete)) },
                    onClick = {
                        showFolderOptions = false
                        onDeleteClick()
                    },
                )
            }
        }
    }
}

@MelonPreviewSet
@Composable
private fun PreviewFolderItem() {
    MelonTheme {
        FolderItem(
            modifier = Modifier.fillMaxWidth(),
            folder = CheatFolder(0, "Some random cheats", emptyList()),
            onClick = { },
            onDeleteClick = { },
        )
    }
}
