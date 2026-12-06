package com.spectrafilm.app

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import com.spectrafilm.engine.ColorSpace
import com.spectrafilm.engine.SimResult
import java.io.ByteArrayOutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import kotlin.math.abs
import kotlin.math.roundToInt

/** Real Skia encode/decode, after the production grade, pack, payload and resize. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
@GraphicsMode(GraphicsMode.Mode.NATIVE)
class ExportImageIntegrityTest {
    private fun preset(): ParamsState = ParamsState().also { state ->
        val text = requireNotNull(javaClass.getResourceAsStream("/slide-export-preset.json"))
            .bufferedReader().use { it.readText() }
        Presets.decode(Presets.parseImportJson(text), state)
    }

    @Test fun importedSlidePresetKeepsItsActualEngineDependencies() {
        val state = preset()
        val params = state.toParams()
        assertEquals("fujifilm_provia_100f", params.filmProfile)
        assertTrue("Frontier bypasses paper even when stored scanFilm is false", params.io.scanFilm)
        val lab = JSONObject(params.experimentalJson)
        assertEquals("arctic2026beta04", lab.getString("spectralMethod"))
        assertTrue(lab.getBoolean("grainRms"))
        assertTrue(lab.getBoolean("dirLangmuir"))
        assertEquals("layered", lab.getJSONObject("layeredTransport").getString("model"))
        assertFalse("dormant Noritsu job must not be sent to Frontier", lab.has("noritsuJobId"))
        assertEquals(25f, state.saturation, 0f)
        assertEquals(25f, state.vibrance, 0f)
    }

    @Test fun savedFilesKeepEveryRowAfterMultiBandPackingAndPayloadRestore() {
        // Odd width, more than four display-pack bands, non-constant row and
        // column markers. No source pixels are black, so a missing tail fails.
        val width = 1351
        val height = 1009
        val data = ByteBuffer.allocateDirect(width * height * 12).order(ByteOrder.nativeOrder())
        val floats = data.asFloatBuffer()
        for (y in 0 until height) for (x in 0 until width) {
            val v = .1f + .6f * y / (height - 1) + .15f * x / (width - 1)
            repeat(3) { floats.put(v) }
        }
        val state = preset()
        val root = java.nio.file.Files.createTempDirectory("export-integrity").toFile()
        val store = RenderPayloadCache(root, "test", allocate = { size ->
            OwnedPayload(ByteBuffer.allocateDirect(size.toInt()).order(ByteOrder.nativeOrder())) {}
        }, log = { _, _ -> })
        try {
            SimResult.fromExternalBuffer(data, width, height, ColorSpace.SRGB) {}.use { result ->
                assertTrue(store.put("slide", result))
            }
            requireNotNull(store.get("slide")).use { result ->
                val bitmap = simResultToBitmapGraded(
                    result, true, state.saturation, state.vibrance, state.gamutCompress,
                )
                try {
                    val resized = scaleBitmapToLongEdge(bitmap, 1025)
                    try {
                        for (format in listOf(Bitmap.CompressFormat.PNG, Bitmap.CompressFormat.JPEG)) {
                            val bytes = ByteArrayOutputStream().use { output ->
                                assertTrue(resized.compress(format, 98, output))
                                output.toByteArray()
                            }
                            val decoded = requireNotNull(BitmapFactory.decodeByteArray(bytes, 0, bytes.size))
                            try {
                                assertEquals(resized.width, decoded.width)
                                assertEquals(resized.height, decoded.height)
                                // All rows, both edges and centre: detects a shifted image,
                                // wrapped top stripe, lost tail or swapped RGB channels.
                                for (y in 0 until decoded.height) for (x in listOf(0, decoded.width/2, decoded.width-1)) {
                                    val expected = ((.1 + .6 * y / (decoded.height-1) +
                                        .15 * x / (decoded.width-1)) * 255).roundToInt()
                                    val pixel = decoded.getPixel(x,y)
                                    for (shift in listOf(16,8,0)) assertTrue(
                                        "$format row=$y col=$x channel=$shift expected=$expected pixel=$pixel",
                                        abs(((pixel ushr shift) and 255) - expected) <= 3,
                                    )
                                }
                            } finally { decoded.recycle() }
                        }
                    } finally { if (resized !== bitmap) resized.recycle() }
                } finally { bitmap.recycle() }
            }
        } finally { root.deleteRecursively() }
    }
}
