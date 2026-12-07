package com.spectrafilm.app
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
@RunWith(RobolectricTestRunner::class)
@Config(sdk=[35])
class NoritsuPositiveStateTest {
 @Test fun positiveRouteKeepsNoritsuAvailableAndNegativeDataIntact(){
  val s=ParamsState();LabCatalog.initialize(RuntimeEnvironment.getApplication());s.filmProfile="fujifilm_velvia_100";s.chooseScanReceiver("noritsu-ls600")
  s.useBuiltinFactoryNoritsuJob();s.setLab("outputModel.noritsuUo",3);val before=s.labJson
  assertEquals("noritsu-ls600",slideScanReceiver(s.labString("outputModel.mode"),true));assertEquals(before,s.labJson)
  assertEquals("noritsu-ls600",slideScanReceiver(s.labString("outputModel.mode"),false));assertTrue(s.labBoolean("outputModel.noritsuJobEnabled"))
 }
 @Test fun positiveAutoIsOptInAndSurvivesHistoryRecipeAndReset(){
  val ctx=RuntimeEnvironment.getApplication();LabCatalog.initialize(ctx);val s=ParamsState();s.chooseScanReceiver("noritsu-ls600")
  assertFalse(s.labBoolean("outputModel.noritsuSlideAuto"));s.setLab("outputModel.noritsuSlideAuto",true);s.setLab("outputModel.noritsuGamma",1.2)
  val restored=ParamsState();Presets.decode(Presets.encode(s),restored)
  assertTrue(restored.labBoolean("outputModel.noritsuSlideAuto"));assertEquals(1.2f,restored.labNumber("outputModel.noritsuGamma"),.00001f)
  restored.resetScanCorrections();assertFalse(restored.labBoolean("outputModel.noritsuSlideAuto"));assertEquals(1f,restored.labNumber("outputModel.noritsuGamma"),0f);assertEquals("noritsu-ls600",restored.labString("outputModel.mode"))
 }
}
