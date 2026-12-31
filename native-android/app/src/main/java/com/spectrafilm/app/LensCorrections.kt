/* GPL-3.0-only. Lensfun is applied once, in linear capture RGB, before film. */
package com.spectrafilm.app
import android.content.Context
import android.net.Uri
import androidx.exifinterface.media.ExifInterface
import com.spectrafilm.engine.LinearImage
import com.spectrafilm.lensfun.Lensfun
import com.spectrafilm.libraw.RawDecoder
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.nio.ByteOrder
import java.security.MessageDigest
import java.util.concurrent.CancellationException

internal data class LensCapture(val make:String="",val model:String="",val lensMake:String="",val lensModel:String="",val focal:Double=0.0,val aperture:Double=0.0,val distance:Double=0.0,val orientation:Int=1,val processedRaw:Boolean=false)
internal data class LensCorrectionInfo(val capture:LensCapture=LensCapture(),val match:JSONObject=JSONObject(),val message:String="",val appliedDistortion:Boolean=false,val appliedVignetting:Boolean=false,val embedded:FujiSigma23?=null)
internal data class LensCorrectedSource(val image:LinearImage,val cacheable:Boolean=true)
internal object LensCorrections {
 const val DATABASE_REVISION="bc5615d6278cb5fb75dd53e74015367453d5591d"
 data class Key(val uri:String,val options:LensCorrectionOptions)
 val reports=MutableStateFlow<Map<Key,LensCorrectionInfo>>(emptyMap())
 private fun report(uri:Uri,options:LensCorrectionOptions,info:LensCorrectionInfo){reports.update{old->(old-Key(uri.toString(),options)).entries.takeLastEntries(7)+ (Key(uri.toString(),options) to info)}}
 private fun Set<Map.Entry<Key,LensCorrectionInfo>>.takeLastEntries(n:Int):Map<Key,LensCorrectionInfo> = toList().takeLast(n).associate{it.key to it.value}
 private var installed:File?=null
 @Synchronized fun database(ctx:Context):String {
  installed?.takeIf{it.isDirectory}?.let{return it.absolutePath}
  val dir=File(ctx.filesDir,"lensfun/$DATABASE_REVISION");dir.mkdirs()
  val manifest=JSONObject(ctx.assets.open("lensfun/manifest.json").bufferedReader().use{it.readText()}).getJSONObject("files")
  for(name in manifest.keys()){
   require(name.endsWith(".xml")&&!name.contains('/')&&!name.contains('\\'))
   val dest=File(dir,name);val bytes=ctx.assets.open("lensfun/$name").use{it.readBytes()}
   val expected=manifest.getString(name)
   fun digest(b:ByteArray)=MessageDigest.getInstance("SHA-256").digest(b).joinToString(""){"%02x".format(it.toInt()and 255)}
   check(digest(bytes)==expected){"Lensfun calibration asset integrity failure"}
   if(!dest.isFile||digest(dest.readBytes())!=expected){val temp=File(dir,"$name.tmp");temp.writeBytes(bytes);check(temp.renameTo(dest)){"Cannot install Lensfun database"}}
  }
  installed=dir;return dir.absolutePath
 }
 fun readCapture(ctx:Context,uri:Uri,raw:Boolean):LensCapture {
  var value=LensCapture()
  try {ctx.contentResolver.openInputStream(uri)?.use {stream->
   val e=ExifInterface(stream)
   fun number(tag:String)=e.getAttributeDouble(tag,0.0).takeIf{it.isFinite()&&it>0}?:0.0
   value=LensCapture(e.getAttribute(ExifInterface.TAG_MAKE).orEmpty().trim(),e.getAttribute(ExifInterface.TAG_MODEL).orEmpty().trim(),e.getAttribute(ExifInterface.TAG_LENS_MAKE).orEmpty().trim(),e.getAttribute(ExifInterface.TAG_LENS_MODEL).orEmpty().trim(),number(ExifInterface.TAG_FOCAL_LENGTH),number(ExifInterface.TAG_F_NUMBER),number(ExifInterface.TAG_SUBJECT_DISTANCE),e.getAttributeInt(ExifInterface.TAG_ORIENTATION,1).coerceIn(1,8))
  }}catch(_:Exception){ /* Native metadata below supports RAWs outside ExifInterface. */ }
  if(raw)try{ctx.contentResolver.openFileDescriptor(uri,"r")?.use{fd->RawDecoder.captureMetadata(fd.fd)?.takeIf{it.size>=7}?.let{a->
   fun numeric(i:Int)=a[i].toDoubleOrNull()?.takeIf{it.isFinite()&&it>0}?:0.0
   value=value.copy(make=value.make.ifBlank{a[0]},model=value.model.ifBlank{a[1]},lensMake=value.lensMake.ifBlank{a[2]},lensModel=value.lensModel.ifBlank{a[3]},focal=value.focal.takeIf{it>0}?:numeric(4),aperture=value.aperture.takeIf{it>0}?:numeric(5),orientation=a[6].toIntOrNull()?.takeIf{it in 1..8}?:value.orientation,processedRaw=a.getOrNull(7)=="processed")
  }}}catch(_:Exception){}catch(_:LinkageError){}
  return value.copy(focal=value.focal.takeIf{it in .01..5000.0}?:0.0,aperture=value.aperture.takeIf{it in .01..256.0}?:0.0,distance=value.distance.takeIf{it in .001..100000.0}?:0.0)
 }
 fun describe(ctx:Context,uri:Uri,raw:Boolean,options:LensCorrectionOptions):LensCorrectionInfo {
  if(!options.enabled)return LensCorrectionInfo(message="Коррекция объектива выключена")
  if(!raw&&!options.correctPhotos)return LensCorrectionInfo(message="Автокоррекция включена для RAW. JPEG/TIFF могли быть уже исправлены камерой.")
  val capture=readCapture(ctx,uri,raw)
  if(raw&&capture.processedRaw&&!options.correctPhotos)return LensCorrectionInfo(capture,JSONObject().put("status","processed-raw"),"Линейный или уменьшенный RAW мог быть исправлен ранее. Автокоррекция пропущена; её можно разрешить для готовых изображений.")
  if (raw && FujiSigma23.eligible(capture, options)) {
   val match = JSONObject().put("cameraId", FujiSigma23.CAMERA)
       .put("lensId", FujiSigma23.ID).put("lensName", FujiSigma23.LABEL)
   val profile = try {
    ctx.contentResolver.openFileDescriptor(uri, "r")?.let { fd ->
     android.os.ParcelFileDescriptor.AutoCloseInputStream(fd).use { FujiSigma23.read(it.channel) }
    }
   } catch (_: java.io.IOException) { null } catch (_: SecurityException) { null }
   if (profile == null) return LensCorrectionInfo(capture, match.put("status","raf-unavailable"),
       "В RAF нет доступных таблиц коррекции Sigma. Снимок оставлен без коррекции.")
   val features = profile.features(options)
   val message = if (features.isEmpty()) "Нет данных для выбранных исправлений"
       else "Калибровка из RAF: " + features.joinToString()
   return LensCorrectionInfo(capture, match.put("status","embedded"), message, embedded=profile)
  }
  if (options.lensId == FujiSigma23.ID) return LensCorrectionInfo(capture,
      JSONObject().put("status","lens-mismatch"), "Нужен исходный RAF с X-S10 и Sigma 23mm F1.4 DC DN.")
  return try {
   val match=JSONObject(Lensfun.resolve(database(ctx),capture.make,capture.model,capture.lensMake,capture.lensModel,options.cameraId,options.lensId))
   val message=when(match.optString("status")){
    "matched"->"Профиль подобран по камере и объективу"
    "camera-mismatch","lens-mismatch"->"Ручной профиль не совпадает с EXIF этого снимка. Коррекция пропущена; вернитесь к автоматическому подбору."
    "camera-ambiguous"->"Несколько профилей камеры. Выберите камеру вручную."
    "lens-ambiguous"->"Объектив определяется неоднозначно. Выберите профиль вручную."
    "camera-not-found"->"Камера не найдена в базе или отсутствует в EXIF. Автокоррекция пропущена."
    else->"Профиль объектива не найден. Автокоррекция пропущена; можно выбрать профиль вручную."
   }
   LensCorrectionInfo(capture,match,message)
  }catch(e:Exception){LensCorrectionInfo(capture,message="Lensfun недоступен: ${e.message}")}catch(_:LinkageError){LensCorrectionInfo(capture,message="Нативная библиотека Lensfun недоступна")}
 }
 fun catalog(ctx:Context,cameraId:String?=null):List<Pair<String,String>> {
  val a=JSONArray(if(cameraId==null)Lensfun.cameras(database(ctx))else Lensfun.lenses(database(ctx),cameraId))
  val entries = (0 until a.length()).map{a.getJSONObject(it).let{j->j.getString("id") to j.getString("label")}}
  return if (cameraId != null && FujiSigma23.supportsCamera(cameraId))
      entries + (FujiSigma23.ID to FujiSigma23.LABEL) else entries
 }
 /** Consumes input only when producing a replacement; caller still owns it on preparation failure. */
 fun apply(ctx:Context,uri:Uri,kind:SourceKind,options:LensCorrectionOptions,input:LinearImage,platformFallback:Boolean,isCancelled:()->Boolean):LensCorrectedSource {
  if(!options.appliesTo(kind,platformFallback)){
   if(options.enabled&&kind==SourceKind.RAW&&platformFallback)report(uri,options,LensCorrectionInfo(message="Коррекция пропущена для встроенного RAW-предпросмотра: он мог быть уже исправлен камерой."))
   return LensCorrectedSource(input)
  }
  val info=describe(ctx,uri,kind==SourceKind.RAW,options)
  info.embedded?.let { profile ->
   if (profile.features(options).isEmpty()) {
    report(uri,options,info)
    return LensCorrectedSource(input)
   }
   val (buf, owner) = allocRotBuf(checkedRotationBytes(input.width,input.height)/4)
   val result = if (owner == null) LinearImage(buf,input.width,input.height,input.colorSpace)
       else LinearImage.fromDataLease(buf,input.width,input.height,input.colorSpace,owner)
   try {
    input.acquireDataLease().use { source ->
     result.acquireDataLease().use { dest ->
      profile.render(input.checkedRotationSourceWindow(source.data).asFloatBuffer(),
          result.checkedRotationSourceWindow(dest.data).asFloatBuffer(),input.width,input.height,options) {
       if (isCancelled()) throw CancellationException("RAF correction cancelled")
      }
     }
    }
    report(uri,options,info.copy(embedded=null, appliedDistortion=profile.geometry(options),
        appliedVignetting=profile.shading(options)))
    input.close()
    return LensCorrectedSource(result)
   } catch (failure: Throwable) {
    result.close()
    throw failure
   }
  }
  if (info.match.optString("status") == "raf-unavailable") {
   report(uri,options,info)
   return LensCorrectedSource(input,false)
  }
  if(info.match.optString("status")!="matched"){report(uri,options,info);return LensCorrectedSource(input,info.match.optString("status")=="processed-raw"||(info.match.optString("status").isNotBlank()&&info.capture.make.isNotBlank()&&info.capture.model.isNotBlank()&&info.capture.lensModel.isNotBlank()))}
  val capture=info.capture;val min=info.match.optDouble("minFocal",0.0);val max=info.match.optDouble("maxFocal",0.0)
  val focal=options.focal.takeIf{it>0}?:capture.focal.takeIf{it>0}?:min.takeIf{it>0&&kotlin.math.abs(it-max)<.001}?:0.0
  if(focal<=0){report(uri,options,info.copy(message="Нет фокусного расстояния для зума. Укажите его вручную; коррекция пропущена."));return LensCorrectedSource(input,false)}
  if(min>0&&max>=min&&(focal<min*.99||focal>max*1.01)){report(uri,options,info.copy(message="Фокусное расстояние не соответствует выбранному объективу. Коррекция пропущена."));return LensCorrectedSource(input,false)}
  val aperture=options.aperture.takeIf{it>0}?:capture.aperture
  val distance=options.distance.takeIf{it>0}?:capture.distance.takeIf{it>0}?:1000.0
  val orientation=if(kind==SourceKind.RAW)capture.orientation else 1
  val token=Lensfun.prepare(database(ctx),info.match.getString("cameraId"),info.match.getString("lensId"),focal,aperture,distance,input.width,input.height,orientation,options.distortion,options.vignetting,options.autoCrop)
  var output:LinearImage?=null
  try{
   val flags=Lensfun.flags(token);val distort=flags and 1!=0;val vignette=flags and 2!=0
   val rows=if(orientation>=5)input.width else input.height
   fun checkCancelled(){if(isCancelled())throw CancellationException("Lensfun correction cancelled")}
   checkCancelled()
   if(distort){val(buf,owner)=allocRotBuf(checkedRotationBytes(input.width,input.height)/4);output=if(owner==null)LinearImage(buf,input.width,input.height,input.colorSpace)else LinearImage.fromDataLease(buf,input.width,input.height,input.colorSpace,owner)}
   input.acquireDataLease().use {source->
    val src=input.checkedRotationSourceWindow(source.data)
    if(vignette)for(first in 0 until rows step 32){checkCancelled();Lensfun.colorRows(token,src,first,minOf(32,rows-first))}
    output?.acquireDataLease()?.use{dest->val dst=output!!.checkedRotationSourceWindow(dest.data);for(first in 0 until rows step 32){checkCancelled();Lensfun.geometryRows(token,src,dst,first,minOf(32,rows-first))}}
   }
   checkCancelled()
   val messages=buildList{
    if(distort)add("Дисторсия исправлена")else if(options.distortion)add("Нет калибровки дисторсии для этих параметров")
    if(vignette)add("Виньетирование исправлено")else if(options.vignetting)add(if(aperture<=0)"Нет диафрагмы: виньетирование пропущено" else "Нет калибровки виньетирования для этих параметров")
   }
   report(uri,options,info.copy(message=messages.joinToString(". "),appliedDistortion=distort,appliedVignetting=vignette))
   val cacheable=!(options.vignetting&&aperture<=0)
   if(output!=null){input.close();return LensCorrectedSource(output!!.also{output=null},cacheable)}
   return LensCorrectedSource(input,cacheable)
  }finally{output?.close();Lensfun.close(token)}
 }
}
