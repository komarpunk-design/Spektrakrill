package com.spectrafilm.app
import androidx.compose.material3.MaterialTheme
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.v2.createComposeRule
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk=[35], qualifiers="w320dp-h640dp")
class LensCorrectionControlsUiTest {
 @get:Rule(order=0) val host=ComposeHostActivityRule()
 @get:Rule(order=1) val compose=createComposeRule()
 @Test fun captureLensControlsAreVisibleAndSwitchesChangeTheDecodeOptions(){
  val s=ParamsState()
  compose.setContent{MaterialTheme{LensCorrectionControls(s,null,true)}}
  compose.onNodeWithText("Коррекция объектива · Lensfun").assertIsDisplayed()
  compose.onNodeWithText("Дисторсия").performClick();compose.runOnIdle{assertFalse(s.lensCorrections.distortion)}
  compose.onNodeWithText("Автокоррекция по профилю").performClick();compose.runOnIdle{assertFalse(s.lensCorrections.enabled)}
  compose.onNodeWithText("Дисторсия").assertDoesNotExist()
 }
}
