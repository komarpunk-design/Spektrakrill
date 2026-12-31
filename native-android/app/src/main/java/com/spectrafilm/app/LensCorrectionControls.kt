/* GPL-3.0-only. Capture-lens calibration in Camera > Lens. */
package com.spectrafilm.app
import android.net.Uri
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

@Composable internal fun LensCorrectionControls(s:ParamsState,uri:Uri?,raw:Boolean){
 val ctx=LocalContext.current;val options=s.lensCorrections
 val reports by LensCorrections.reports.collectAsState()
 val inspected by produceState<LensCorrectionInfo?>(null,uri,raw,options){
  value=null
  if(uri!=null)value=withContext(Dispatchers.IO){LensCorrections.describe(ctx,uri,raw,options)}
 }
 val info=if(uri==null)null else reports[LensCorrections.Key(uri.toString(),options)]?:inspected
 var manual by remember{mutableStateOf(false)};var picker by remember{mutableStateOf("")}
 Column(Modifier.fillMaxWidth()) {
 Text("Коррекция объектива · Lensfun",style=MaterialTheme.typography.titleMedium)
 LabNote("Исправляет оптику исходного снимка до плёнки. Профиль выбирается по EXIF; произвольные коэффициенты не используются.")
 SwitchRow("Автокоррекция по профилю",options.enabled,{s.lensCorrections=options.copy(enabled=it)},"Автоматически применяется к RAW при однозначном совпадении камеры и объектива.",parameterPath="input.lensCorrection")
 if(options.enabled){
  LabNote(if(uri==null)"Импортируйте RAW, чтобы определить камеру и объектив."else info?.message?:"Определяем объектив…")
  val match=info?.match
  val camera=match?.optString("cameraName").orEmpty().ifBlank{info?.capture?.let{listOf(it.make,it.model).filter(String::isNotBlank).joinToString(" ")}.orEmpty()}
  val lens=match?.optString("lensName").orEmpty().ifBlank{info?.capture?.lensModel.orEmpty()}
  if(camera.isNotBlank())Text(camera,style=MaterialTheme.typography.bodyMedium)
  if(lens.isNotBlank())Text(lens,style=MaterialTheme.typography.bodyMedium)
  if (match?.optString("lensId") == FujiSigma23.ID) LabNote("Встроенные данные RAF. Дисторсия также включает коррекцию поперечных ХА при наличии таблицы.")
  SwitchRow("Дисторсия",options.distortion,{s.lensCorrections=options.copy(distortion=it)},"Корректирует геометрию по измеренному профилю; исходная проекция сохраняется.")
  SwitchRow("Виньетирование",options.vignetting,{s.lensCorrections=options.copy(vignetting=it)},"Компенсирует затемнение краёв с учётом фокусного расстояния и диафрагмы.")
  TextButton(onClick={manual=!manual}){Text(if(manual)"Свернуть данные объектива"else"Уточнить профиль и данные")}
  if(manual){
   OutlinedButton(onClick={picker="camera"},modifier=Modifier.fillMaxWidth()){Text(if(options.cameraId.isBlank())"Выбрать камеру вручную"else"Заменить ручной профиль камеры")}
   val cameraId=options.cameraId.ifBlank{match?.optString("cameraId").orEmpty()}
   OutlinedButton(onClick={picker="lens"},enabled=cameraId.isNotBlank(),modifier=Modifier.fillMaxWidth()){Text(if(options.lensId.isBlank())"Выбрать объектив вручную"else"Заменить ручной профиль объектива")}
   if(options.cameraId.isNotBlank()||options.lensId.isNotBlank())TextButton(onClick={s.lensCorrections=options.copy(cameraId="",lensId="")}){Text("Автовыбор камеры и объектива")}
   CaptureNumber("Фокусное расстояние · мм",options.focal,5000.0){s.lensCorrections=options.copy(focal=it)}
   CaptureNumber("Диафрагма · f/",options.aperture,256.0){s.lensCorrections=options.copy(aperture=it)}
   CaptureNumber("Дистанция · м",options.distance,100000.0){s.lensCorrections=options.copy(distance=it)}
   LabNote("0 / пустое поле = EXIF. Неизвестная дистанция считается бесконечностью. Без диафрагмы виньетирование пропускается.")
   SwitchRow("Заполнять края после исправления",options.autoCrop,{s.lensCorrections=options.copy(autoCrop=it)},"Lensfun слегка увеличивает изображение, сохраняя размер файла и убирая пустые края.")
   SwitchRow("Обрабатывать готовые изображения",options.correctPhotos,{s.lensCorrections=options.copy(correctPhotos=it)},"JPEG/TIFF, линейный DNG и уменьшенный RAW могли быть уже исправлены. Включайте только для неисправленного оригинала.")
  }
  if(picker.isNotBlank())LensProfilePicker(picker,if(picker=="camera")null else cameraIdFor(options,info),onDismiss={picker=""}){id->
   s.lensCorrections=if(picker=="camera")options.copy(cameraId=id,lensId="")else options.copy(cameraId=cameraIdFor(options,info),lensId=id)
   picker=""
  }
 }
 HorizontalDivider(Modifier.padding(vertical=12.dp))
 Text("Оптика плёночной модели",style=MaterialTheme.typography.titleMedium)
 if(s.labString("workflow","normal")!="normal")LabNote("Lensfun исправляет объектив съёмки и при сканировании негатива. Виртуальные съёмочные эффекты этого маршрута обходятся.")
 }
}
private fun cameraIdFor(o:LensCorrectionOptions,i:LensCorrectionInfo?)=o.cameraId.ifBlank{i?.match?.optString("cameraId").orEmpty()}
@Composable private fun CaptureNumber(label:String,value:Double,max:Double,onChange:(Double)->Unit){
 var text by remember{mutableStateOf(if(value==0.0)""else value.toString())}
 fun parsed()=if(text.isBlank())0.0 else text.replace(',','.').toDoubleOrNull()
 LaunchedEffect(value){if(parsed()!=value)text=if(value==0.0)""else value.toString()}
 val number=parsed();val invalid=number==null||!number.isFinite()||number !in 0.0..max
 OutlinedTextField(text,{input->text=input;val next=if(input.isBlank())0.0 else input.replace(',','.').toDoubleOrNull();if(next!=null&&next.isFinite()&&next in 0.0..max)onChange(next)},label={Text(label)},singleLine=true,isError=invalid,keyboardOptions=KeyboardOptions(keyboardType=KeyboardType.Decimal),supportingText={Text(if(invalid)"Введите число от 0 до $max"else"Пусто = автоматически")},modifier=Modifier.fillMaxWidth())
}
@Composable private fun LensProfilePicker(kind:String,cameraId:String?,onDismiss:()->Unit,onPick:(String)->Unit){
 val ctx=LocalContext.current;var query by remember{mutableStateOf("")}
 var error by remember{mutableStateOf("")}
 val rows by produceState<List<Pair<String,String>>?>(null,kind,cameraId){value=try{withContext(Dispatchers.IO){LensCorrections.catalog(ctx,cameraId)}}catch(e:Exception){error=e.message.orEmpty();emptyList()}catch(_:LinkageError){error="Библиотека недоступна";emptyList()}}
 AlertDialog(onDismissRequest=onDismiss,title={Text(if(kind=="camera")"Профиль камеры"else"Совместимый объектив")},text={Column{
  OutlinedTextField(query,{query=it},label={Text("Поиск по названию")},singleLine=true)
  if(rows==null)Text("Загрузка базы…")
  if(error.isNotBlank())Text(error)
  val filtered=rows.orEmpty().filter{it.second.contains(query,true)}
  if(rows!=null&&filtered.isEmpty())Text("Подходящих профилей нет")
  LazyColumn(Modifier.heightIn(max=400.dp)){items(filtered,key={it.first}){(id,label)->Text(label,modifier=Modifier.fillMaxWidth().clickable{onPick(id)}.padding(vertical=14.dp))}}
 }},confirmButton={TextButton(onClick=onDismiss){Text("Закрыть")}})
}
