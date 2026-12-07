package com.spectrafilm.app
import com.spectrafilm.libraw.WhiteBalance
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import org.json.JSONObject
import android.net.Uri
import com.spectrafilm.engine.LinearImage
import java.nio.ByteBuffer
import java.nio.ByteOrder

@RunWith(RobolectricTestRunner::class)
@Config(sdk=[35])
class LensCorrectionContractTest {
 private val ctx get()=RuntimeEnvironment.getApplication()
 private val configured=LensCorrectionOptions(enabled=true,distortion=false,vignetting=true,correctPhotos=true,autoCrop=false,cameraId="Nikon\nNikon D750\n",lensId="Nikon\nAF-S lens\n1\nNikon F",focal=35.0,aperture=2.8,distance=1.5)
 @Test fun automaticCorrectionOnlyTouchesRealRawByDefault(){
  val o=LensCorrectionOptions()
  assertTrue(o.appliesTo(SourceKind.RAW));assertFalse(o.appliesTo(SourceKind.PHOTO));assertFalse(o.appliesTo(SourceKind.DEMO))
  assertFalse(o.appliesTo(SourceKind.RAW,platformFallback=true))
  assertTrue(o.copy(correctPhotos=true).appliesTo(SourceKind.PHOTO))
  assertFalse(o.copy(enabled=false).appliesTo(SourceKind.RAW))
  assertFalse(o.copy(distortion=false,vignetting=false).appliesTo(SourceKind.RAW))
 }
 @Test fun fullRecipeRoundTripsOpticalCaptureData(){
  val s=ParamsState();s.lensCorrections=configured;s.filmProfile="fujifilm_velvia_100"
  val restored=ParamsState();Presets.decode(Presets.encode(s),restored)
  assertEquals(configured,restored.lensCorrections);assertEquals(s.toParams(),restored.toParams())
 }
 @Test fun preFeatureRecipesKeepTheirUncorrectedPixels(){
  val s=ParamsState();val old=Presets.encode(s);old.getJSONObject("input").remove("lensCorrection")
  val target=ParamsState();assertTrue(target.lensCorrections.enabled);Presets.decode(old,target)
  assertFalse(target.lensCorrections.enabled);assertEquals(s.toParams(),target.toParams())
 }
 @Test fun sharedLookDoesNotCopyTheOtherPhotosLens(){
  val look=ParamsState().apply{lensCorrections=configured;filmProfile="kodak_gold_200"}
  val photo=ParamsState().apply{lensCorrections=LensCorrectionOptions(cameraId="camera B",lensId="lens B",focal=85.0)}
  val before=photo.lensCorrections;Presets.decodeLook(Presets.encode(look),photo)
  assertEquals(before,photo.lensCorrections);assertEquals("kodak_gold_200",photo.filmProfile)
 }
 @Test fun malformedOpticsNeverPartlyApplyAPreset(){
  for(bad in listOf(JSONObject().put("enabled","true"),JSONObject().put("focal",-1),JSONObject().put("aperture",1000),JSONObject().put("lensId","x".repeat(1025)))){
   val target=ParamsState().apply{filmProfile="kodak_gold_200";lensCorrections=configured}
   val before=Presets.encode(target).toString();val incoming=Presets.encode(ParamsState());incoming.getJSONObject("input").put("lensCorrection",bad)
   assertThrows(IllegalArgumentException::class.java){Presets.decode(incoming,target)}
   assertEquals(before,Presets.encode(target).toString())
  }
  assertThrows(IllegalArgumentException::class.java){LensCorrectionOptions(focal=Double.NaN)}
 }
 private fun request()=DecodedSourceCache.Request("content://photo/1","RAW",false,WhiteBalance.AS_SHOT,5500f,1f,0f,0f,"",0,1024)
 @Test fun everyOpticalChangeInvalidatesProxyGradeAndExportIdentities(){
  val base=LensCorrectionOptions();val variants=listOf(base.copy(enabled=false),base.copy(distortion=false),base.copy(vignetting=false),base.copy(correctPhotos=true),base.copy(autoCrop=false),base.copy(cameraId="other camera"),base.copy(lensId="other lens"),base.copy(focal=35.0),base.copy(aperture=4.0),base.copy(distance=2.0))
  val key=ProxyDiskCache.cacheKey(request(),"source","build")
  val decode=SourceDecodeRequest(ctx,null,SourceKind.RAW,false,WhiteBalance.AS_SHOT,5500f,1f,SourceRotation.NONE,0f,0f,false,"kodak_portra_400")
  val grade=GradeCache.DecodeKey(null,"RAW",WhiteBalance.AS_SHOT,5500f,1f,0f,0f,"",0,1024)
  for(o in variants){assertNotEquals(key,ProxyDiskCache.cacheKey(request().copy(lensCorrections=o),"source","build"));assertNotEquals(decodeIdentityOf(decode),decodeIdentityOf(decode.copy(lensCorrections=o)));assertNotEquals(grade,grade.copy(lensCorrections=o))}
 }
 @Test fun profileIdsCannotCollideByInjectingCacheDelimiters(){
  val a=LensCorrectionOptions(cameraId="a:1:b",lensId="c")
  val b=LensCorrectionOptions(cameraId="a",lensId="b:1:c")
  assertNotEquals(a.cacheIdentity(),b.cacheIdentity())
 }
 @Test fun choosingFilmDoesNotResetCaptureOptics(){
  val s=ParamsState();s.lensCorrections=configured;s.applyFilmFirstDefaults(ctx,"kodak_gold_200")
  assertEquals(configured,s.lensCorrections)
 }
 @Test fun unavailableNativeMetadataCannotPublishOrPersistACorruptedImage(){
  val buffer=ByteBuffer.allocateDirect(4*3*12).order(ByteOrder.nativeOrder());buffer.asFloatBuffer().put(FloatArray(36){.25f+it/100f})
  val image=LinearImage(buffer,4,3);val before=FloatArray(36).also{buffer.asFloatBuffer().get(it)}
  val result=LensCorrections.apply(ctx,Uri.parse("content://unavailable/image"),SourceKind.PHOTO,LensCorrectionOptions(correctPhotos=true),image,false){false}
  assertSame(image,result.image);assertFalse(result.cacheable)
  image.acquireDataLease().use{assertArrayEquals(before,FloatArray(36).also{a->it.data.asFloatBuffer().get(a)},0f)}
  image.close()
 }
}
