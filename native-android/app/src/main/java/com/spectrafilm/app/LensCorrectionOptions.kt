/* GPL-3.0-only. Decode-time capture optics, independent of simulated film optics. */
package com.spectrafilm.app
import org.json.JSONObject

data class LensCorrectionOptions(
 val enabled:Boolean=true,
 val distortion:Boolean=true,
 val vignetting:Boolean=true,
 val correctPhotos:Boolean=false,
 val autoCrop:Boolean=true,
 val cameraId:String="",
 val lensId:String="",
 val focal:Double=0.0,
 val aperture:Double=0.0,
 val distance:Double=0.0,
){
 init {
  require(cameraId.length<=1024&&lensId.length<=1024){"Lensfun profile name is too long"}
  require(focal.isFinite()&&focal in 0.0..5000.0){"Lensfun focal length is invalid"}
  require(aperture.isFinite()&&aperture in 0.0..256.0){"Lensfun aperture is invalid"}
  require(distance.isFinite()&&distance in 0.0..100000.0){"Lensfun distance is invalid"}
 }
 internal fun appliesTo(kind:SourceKind,platformFallback:Boolean=false)=enabled&&(distortion||vignetting)&&kind!=SourceKind.DEMO&&!platformFallback&&(kind==SourceKind.RAW||correctPhotos)
 /** Length-delimited, platform-free identity used by all source/render caches. */
 fun cacheIdentity()=buildString {
  if (enabled) append("raf1:")
  append(if(enabled)'1' else '0');append(if(distortion)'1' else '0');append(if(vignetting)'1' else '0');append(if(correctPhotos)'1' else '0');append(if(autoCrop)'1' else '0')
  append(':').append(cameraId.length).append(':').append(cameraId)
  append(':').append(lensId.length).append(':').append(lensId)
  append(':').append(focal.toRawBits()).append(':').append(aperture.toRawBits()).append(':').append(distance.toRawBits())
 }
 fun toJson()=JSONObject().apply{
  put("enabled",enabled);put("distortion",distortion);put("vignetting",vignetting);put("correctPhotos",correctPhotos);put("autoCrop",autoCrop)
  put("cameraId",cameraId);put("lensId",lensId);put("focal",focal);put("aperture",aperture);put("distance",distance)
 }
 companion object {
  fun fromJson(j:JSONObject?):LensCorrectionOptions {
   // Missing field means a recipe made before this feature. Preserve its pixels.
   if(j==null)return LensCorrectionOptions(enabled=false)
   fun flag(k:String,d:Boolean):Boolean {if(!j.has(k))return d;require(j.get(k) is Boolean){"Lensfun $k must be Boolean"};return j.getBoolean(k)}
   fun value(k:String):Double {if(!j.has(k))return 0.0;require(j.get(k) is Number){"Lensfun $k must be numeric"};return j.getDouble(k)}
   fun name(k:String):String {if(!j.has(k))return "";require(j.get(k) is String){"Lensfun $k must be text"};return j.getString(k)}
   return LensCorrectionOptions(flag("enabled",true),flag("distortion",true),flag("vignetting",true),flag("correctPhotos",false),flag("autoCrop",true),name("cameraId"),name("lensId"),value("focal"),value("aperture"),value("distance"))
  }
 }
}
