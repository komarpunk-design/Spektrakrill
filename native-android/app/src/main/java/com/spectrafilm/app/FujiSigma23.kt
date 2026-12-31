// SPDX-License-Identifier: GPL-3.0-only
package com.spectrafilm.app

import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.FloatBuffer
import java.nio.channels.FileChannel
import kotlin.math.*

/** X-Trans IV RAF raw IFD. Calibration belongs to this exposure, never to a saved preset. */
internal class FujiSigma23 private constructor(
    private val distortion: FloatArray?,
    private val vignette: FloatArray?,
    private val red: FloatArray?,
    private val blue: FloatArray?
) {
    companion object {
        const val ID = "raf:fuji-x:sigma-23-dc-dn"
        const val LABEL = "Sigma 23mm F1.4 DC DN Contemporary · Fujifilm X (RAF)"
        private const val SIZE = 4096
        const val CAMERA = "Fujifilm\nX-S10\n"
        fun supportsCamera(id: String) = id.equals(CAMERA, true)

        fun eligible(c: LensCapture, o: LensCorrectionOptions): Boolean {
            if (c.processedRaw || !c.make.equals("FUJIFILM", true) ||
                !c.model.removePrefix("FUJIFILM ").equals("X-S10", true)) return false
            if (o.cameraId.isNotEmpty() && !supportsCamera(o.cameraId)) return false
            if (o.lensId.isNotEmpty() && o.lensId != ID) return false
            if (c.focal !in 22.75..23.25 || (o.focal != 0.0 && o.focal !in 22.75..23.25)) return false
            val lens = c.lensModel.uppercase().filter(Char::isLetterOrDigit)
            val maker = c.lensMake.uppercase().filter(Char::isLetterOrDigit)
            if (lens.isEmpty()) return o.lensId == ID && (maker.isEmpty() || maker.startsWith("SIGMA"))
            val name = lens.removePrefix("SIGMA")
            // Some EXIF writers omit LensMake. DC DN is Sigma's product designation.
            if (!name.startsWith("23MMF14DCDN")) return false
            if (maker.isNotEmpty() && !maker.startsWith("SIGMA") && !lens.startsWith("SIGMA")) return false
            return name.removePrefix("23MMF14DCDN") in setOf(
                "", "C", "C023", "CONTEMPORARY", "CONTEMPORARY023", "023", "X", "FUJIFILMX"
            )
        }

        fun read(channel: FileChannel): FujiSigma23? {
            fun block(offset: Long, size: Int): ByteBuffer? {
                val buf = ByteBuffer.allocate(size)
                while (buf.hasRemaining()) {
                    if (channel.read(buf, offset + buf.position()) <= 0) return null
                }
                buf.rewind()
                return buf
            }
            val header = block(0, 108) ?: return null
            if (String(header.array(), 0, 16, Charsets.US_ASCII) != "FUJIFILMCCD-RAW ") return null
            val offset = header.getInt(100).toLong()
            if (offset < 108 || header.getInt(104) < SIZE || offset + header.getInt(104) > channel.size()) return null
            return parse(block(offset, SIZE) ?: return null)
        }

        // Only follow the raw TIFF directory, never the embedded JPEG or arbitrary offsets.
        internal fun parse(buf: ByteBuffer): FujiSigma23? {
            if (buf.limit() < SIZE) return null
            buf.order(ByteOrder.LITTLE_ENDIAN)
            if (buf.getInt(0) != 0x002a4949) return null
            fun field(ifd: Int, tag: Int, type: Int, count: Int): Int? {
                if (ifd !in 8..SIZE-2) return null
                val n = buf.getShort(ifd).toInt()
                if (n !in 1..128 || ifd + 2 + 12*n > SIZE) return null
                for (i in 0 until n) {
                    val p = ifd + 2 + i*12
                    if ((buf.getShort(p).toInt() and 65535) == tag &&
                        buf.getShort(p+2).toInt() == type && buf.getInt(p+4) == count)
                        return buf.getInt(p+8)
                }
                return null
            }
            val raw = field(buf.getInt(4), 0xf000, 13, 1) ?: return null
            fun table(tag: Int, count: Int, start: Int, range: ClosedFloatingPointRange<Float>): FloatArray? {
                val base = field(raw, tag, 10, count) ?: return null
                if (base !in 8..SIZE-8*count) return null
                fun value(i: Int) = buf.getInt(base+8*i).toFloat() / buf.getInt(base+8*i+4)
                val knots = FloatArray(10)
                val samples = FloatArray(10)
                for (i in 1..9) {
                    knots[i] = value(i)
                    samples[i] = value(start+i-1)
                    if (!(knots[i] > knots[i-1] && knots[i] <= 1.5f && samples[i] in range)) return null
                }
                if (knots.last() < .99f || samples.all { it == 0f }) return null
                if (tag == 0xf010) {
                    samples[0] = 100f
                    if (samples.all { it == 100f }) return null
                }
                // Sample source radius on a dense grid. Distortion stores percent magnification.
                var j = 1
                return FloatArray(SIZE + 1) { k ->
                    val r = k.toFloat()/SIZE
                    while (j < 9 && knots[j] < r) j++
                    val t = ((r-knots[j-1])/(knots[j]-knots[j-1])).coerceAtMost(1f)
                    val y = samples[j-1] + t*(samples[j]-samples[j-1])
                    when (tag) {
                        0xf010 -> 100f/y
                        0xf00b -> 1f+y/100f
                        else -> 1f+y
                    }
                }
            }
            val d = table(0xf00b,19,10,-25f..25f)?.takeIf { m ->
                (1..SIZE).all { it / m[it] > (it-1) / m[it-1] }
            }
            val v = table(0xf010,19,10,10f..150f)
            val r = table(0xf00f,29,10,-.02f.. .02f)
            val b = table(0xf00f,29,19,-.02f.. .02f)
            if (d == null && v == null && r == null && b == null) return null
            return FujiSigma23(d,v,r,b)
        }
    }

    fun geometry(o: LensCorrectionOptions) = o.distortion && (distortion != null || red != null || blue != null)
    fun shading(o: LensCorrectionOptions) = o.vignetting && vignette != null

    fun features(o: LensCorrectionOptions) = listOfNotNull(
        "дисторсия".takeIf { o.distortion && distortion != null },
        "поперечные ХА".takeIf { o.distortion && (red != null || blue != null) },
        "виньетирование".takeIf { o.vignetting && vignette != null }
    )

    fun render(src: FloatBuffer, dst: FloatBuffer, w: Int, h: Int, o: LensCorrectionOptions, check: () -> Unit) {
        val cx = (w-1)*.5f
        val cy = (h-1)*.5f
        val norm = SIZE / hypot(cx, cy).coerceAtLeast(1f)
        val gains = if (o.vignetting) vignette else null
        // Invert the monotonic source-radius curve once, outside the pixel loop.
        var source = 0
        val radial = FloatArray(SIZE+1) { k ->
            if (distortion == null || !o.distortion) 1f else {
                while (source < SIZE && source / distortion[source] < k) source++
                distortion[source]
            }
        }
        val map = Array(3) { ch ->
            val ca = when (ch) { 0 -> red; 2 -> blue; else -> null }
            FloatArray(SIZE+1) { k ->
                val sensor = (k * radial[k]).roundToInt().coerceAtMost(SIZE)
                radial[k] * (if (o.distortion && ca != null) ca[sensor] else 1f)
            }
        }
        val scale = if (o.autoCrop) 1f/map.maxOf { it.maxOrNull()!! }.coerceAtLeast(1f) else 1f
        // Precompute vignetting gain at each channel's source radius.
        val gain = Array(3) { ch ->
            FloatArray(SIZE+1) { k ->
                gains?.get((k * map[ch][k]).roundToInt().coerceAtMost(SIZE)) ?: 1f
            }
        }
        fun sample(x: Int, y: Int, ch: Int) = src.get((y*w+x)*3+ch)
        for (y in 0 until h) {
            if (y % 16 == 0) check()
            for (x in 0 until w) {
                val index = (hypot(x-cx,y-cy)*norm*scale).roundToInt().coerceAtMost(SIZE)
                for (ch in 0..2) {
                    val m = scale*map[ch][index]
                    val u = x+(x-cx)*(m-1)
                    val v = y+(y-cy)*(m-1)
                    val p = (y*w+x)*3+ch
                    if (u < 0 || v < 0 || u > w-1 || v > h-1) {
                        dst.put(p,0f)
                        continue
                    }
                    val a = u.toInt()
                    val b = v.toInt()
                    val a1 = min(a+1,w-1)
                    val b1 = min(b+1,h-1)
                    val top = sample(a,b,ch)*(1-(u-a)) + sample(a1,b,ch)*(u-a)
                    val bottom = sample(a,b1,ch)*(1-(u-a)) + sample(a1,b1,ch)*(u-a)
                    dst.put(p,(top*(1-(v-b))+bottom*(v-b))*gain[ch][index])
                }
            }
        }
    }
}
