package com.spectrafilm.app
import org.junit.Assert.*
import org.junit.Test
class SlideScanCompatibilityTest {
 @Test fun allNegativeModesSurviveAStockRoundTrip() {
  for(mode in SCAN_RECEIVER_MODES){
   assertEquals(mode,slideScanReceiver(mode,false))
   assertEquals(if(mode in SLIDE_SCAN_RECEIVER_MODES)mode else "digital",slideScanReceiver(mode,true))
   assertEquals(mode,slideScanReceiver(mode,false))
  }
  assertEquals("paper",slideScanReceiver("paper",true))
  assertEquals("negative",slideScanReceiver("negative",true))
 }
}
