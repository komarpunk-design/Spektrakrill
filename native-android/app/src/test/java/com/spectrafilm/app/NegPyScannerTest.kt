package com.spectrafilm.app

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.ui.Modifier
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.v2.createComposeRule
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk=[35], qualifiers="w320dp-h640dp")
class NegPyScannerTest {
 @get:Rule(order=0) val host=ComposeHostActivityRule()
 @get:Rule(order=1) val compose=createComposeRule()

 @Test fun allReceiversPreserveFilmNoritsuAndPreciseCorrectionsAcrossRecipes() {
  LabCatalog.initialize(RuntimeEnvironment.getApplication())
  val s=ParamsState().apply {
   setLab("outputModel.noritsuGamma",1.37)
   setLab("outputModel.exposure",.123)
   setLab("outputModel.cyan",-.173)
  }
  val film=s.toParams().filmRender
  for(mode in NEGPY_SCANNER_MODES) {
   s.chooseScanReceiver(mode)
   assertTrue(s.toParams().io.scanFilm)
   assertEquals(film,s.toParams().filmRender)
   assertEquals(mode,org.json.JSONObject(s.labEngineJson()).getJSONObject("outputModel").getString("mode"))
   val restored=ParamsState();Presets.decode(Presets.encode(s),restored)
   assertEquals(s.toParams(),restored.toParams())
  }
  s.chooseScanReceiver("noritsu-ls600")
  assertEquals(1.37f,s.labNumber("outputModel.noritsuGamma"),1e-6f)
  assertEquals(.123f,s.labNumber("outputModel.exposure"),1e-6f)
 }

 @Test fun frontierIsDiscoverableAndAutoExposureIsInteractiveOnSmallScreen() {
  LabCatalog.initialize(RuntimeEnvironment.getApplication())
  val s=ParamsState().apply{chooseScanReceiver("lab-scan")}
  compose.setContent{MaterialTheme{Column(Modifier.verticalScroll(rememberScrollState())){ScanWorkspace(s)}}}
  compose.onNodeWithText("Режим сканирования").performScrollTo().performClick()
  compose.onNodeWithText("Fujifilm Frontier 350/370 · NegPy").performClick()
  compose.onNodeWithText("Автоэкспозиция NegPy").performScrollTo().performClick()
  compose.runOnIdle {
   assertEquals("negpy-frontier",s.labString("outputModel.mode"))
   assertFalse(s.labBoolean("outputModel.autoSetup"))
  }
  compose.onNodeWithText("Профильные стадии Noritsu").assertDoesNotExist()
 }
}
