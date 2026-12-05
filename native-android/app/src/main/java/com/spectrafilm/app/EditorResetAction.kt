/* Spektrafilm — discoverable, undoable processing reset. GPLv3. */
package com.spectrafilm.app

import androidx.compose.foundation.layout.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp

/** A labelled action below the toolbar, available from every photographic stage. */
@Composable
internal fun EditorResetAction(enabled: Boolean, onReset: () -> Unit) {
    var confirm by remember { mutableStateOf(false) }
    Row(Modifier.fillMaxWidth().padding(horizontal = 8.dp), horizontalArrangement = Arrangement.End) {
        TextButton(onClick = { confirm = true }, enabled = enabled) {
            Text(stringResource(R.string.editor_reset_processing))
        }
    }
    if (confirm) AlertDialog(
        onDismissRequest = { confirm = false },
        title = { Text(stringResource(R.string.editor_reset_processing)) },
        text = { Text(stringResource(R.string.editor_reset_processing_body)) },
        confirmButton = {
            TextButton(enabled = enabled, onClick = { confirm = false; onReset() }) {
                Text(stringResource(R.string.editor_reset_processing_confirm))
            }
        },
        dismissButton = {
            TextButton(onClick = { confirm = false }) { Text(stringResource(R.string.editor_cancel)) }
        },
    )
}
