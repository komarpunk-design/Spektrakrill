package com.spectrafilm.app

import androidx.compose.material3.MaterialTheme
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.v2.createComposeRule
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RuntimeEnvironment
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk=[35], qualifiers="w320dp-h640dp")
class EditorResetActionUiTest {
    @get:Rule(order=0) val host=ComposeHostActivityRule()
    @get:Rule(order=1) val compose=createComposeRule()

    @Test fun resetIsLabelledVisibleAndNeedsConfirmation() {
        var resets=0
        compose.setContent { MaterialTheme { EditorResetAction(true) { resets++ } } }
        compose.onNodeWithText("Сбросить обработку").assertIsDisplayed().performClick()
        compose.onNodeWithText(RuntimeEnvironment.getApplication().getString(R.string.editor_cancel)).performClick()
        compose.runOnIdle { assertEquals(0,resets) }
        compose.onNodeWithText("Сбросить обработку").performClick()
        compose.onNodeWithText("Сбросить всё").assertIsDisplayed().performClick()
        compose.runOnIdle { assertEquals(1,resets) }
        compose.onNodeWithText("Сбросить всё").assertDoesNotExist()
    }

    @Test fun busyEditorCannotReset() {
        compose.setContent { MaterialTheme { EditorResetAction(false) { error("busy") } } }
        compose.onNodeWithText("Сбросить обработку").assertIsDisplayed().assertIsNotEnabled()
    }
}
