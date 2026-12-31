// SPDX-License-Identifier: GPL-3.0-only
package com.spectrafilm.app

import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.FloatBuffer
import org.junit.Assert.*
import org.junit.Test

class FujiSigma23Test {
    private val sigma = LensCapture("FUJIFILM", "X-S10", "SIGMA", "SIGMA 23mm F1.4 DC DN | Contemporary 023", 23.0)
    private val options = LensCorrectionOptions()

    @Test fun onlyExactCombination() {
        assertTrue(FujiSigma23.eligible(sigma, options))
        assertTrue(FujiSigma23.eligible(sigma.copy(lensMake="", lensModel="SIGMA 23mm F1.4 DC DN | C"), options))
        assertTrue(FujiSigma23.eligible(sigma.copy(lensMake="", lensModel="23mm F1.4 DC DN"), options))
        assertTrue(FujiSigma23.supportsCamera("Fujifilm\nX-S10\n"))
        assertFalse(FujiSigma23.supportsCamera("Sony\nILCE-6000\n"))
        assertFalse(FujiSigma23.eligible(sigma.copy(lensModel=""),options))
        assertTrue(FujiSigma23.eligible(sigma.copy(lensModel=""),options.copy(lensId=FujiSigma23.ID)))
        assertFalse(FujiSigma23.eligible(sigma.copy(model="X-T4"), options))
        assertFalse(FujiSigma23.eligible(sigma.copy(processedRaw=true), options))
        assertFalse(FujiSigma23.eligible(sigma.copy(focal=30.0), options))
        assertFalse(FujiSigma23.eligible(sigma, options.copy(lensId="other")))
        for (lens in listOf("XF23mmF1.4 R","30mm F1.4 DC DN","56mm F1.4 DC DN","23mm F1.4 DC DN Sony E"))
            assertFalse(FujiSigma23.eligible(sigma.copy(lensModel=lens), options.copy(lensId=FujiSigma23.ID)))
    }

    // Synthetic arithmetic fixture only. No calibration constants are shipped with the app.
    private fun data(): ByteBuffer {
        val b = ByteBuffer.allocate(4096).order(ByteOrder.LITTLE_ENDIAN)
        b.putInt(0,0x002a4949).putInt(4,8).putShort(8,1).putShort(32,3)
        fun field(p:Int, tag:Int, type:Int, n:Int, offset:Int) {
            b.putShort(p,tag.toShort()).putShort(p+2,type.toShort()).putInt(p+4,n).putInt(p+8,offset)
        }
        field(10,0xf000,13,1,32)
        field(34,0xf00b,10,19,128)
        field(46,0xf00f,10,29,320)
        field(58,0xf010,10,19,576)
        for (i in 1..9) {
            for (p in listOf(128,320,576)) b.putInt(p+i*8,i).putInt(p+i*8+4,9)
            b.putInt(128+(i+9)*8,-5).putInt(132+(i+9)*8,1)
            b.putInt(320+(i+9)*8,1).putInt(324+(i+9)*8,100)
            b.putInt(320+(i+18)*8,-1).putInt(324+(i+18)*8,100)
            b.putInt(576+(i+9)*8,100-5*i).putInt(580+(i+9)*8,1)
        }
        return b
    }

    @Test fun rejectsMissingAndInvalidTables() {
        assertNull(FujiSigma23.parse(ByteBuffer.allocate(32)))
        assertNull(FujiSigma23.parse(data().putInt(18,Int.MAX_VALUE)))
        val broken=data().putInt(42,-1).putInt(54,Int.MAX_VALUE).putInt(576+10*8+4,0)
        assertNull(FujiSigma23.parse(broken))
    }

    @Test fun readsOnlyTheDeclaredRawDirectory() {
        val file = java.io.File.createTempFile("fuji-test", ".RAF")
        try {
            val header = ByteBuffer.allocate(128)
            header.put("FUJIFILMCCD-RAW ".toByteArray(Charsets.US_ASCII))
            header.putInt(100,128).putInt(104,4096)
            fun read() = file.inputStream().use { FujiSigma23.read(it.channel) }
            file.writeBytes(header.array() + data().array())
            assertNotNull(read())
            file.writeBytes(header.array() + ByteArray(4096))
            assertNull(read())
            file.writeBytes(header.array() + ByteArray(100))
            assertNull(read())
            header.put(0,0)
            file.writeBytes(header.array() + data().array())
            assertNull(read())
        } finally {
            file.delete()
        }
    }

    @Test fun independentChannelsAndSourceGain() {
        val profile = FujiSigma23.parse(data())!!
        val src = FloatBuffer.wrap(FloatArray(101*101*3){ (it/3%101)/100f })
        val dst = FloatBuffer.allocate(src.capacity())
        val edge = (50*101+100)*3
        profile.render(src,dst,101,101,options.copy(vignetting=false,autoCrop=false)) {}
        assertEquals(.975f,dst[edge+1],1e-5f)
        assertTrue(dst[edge] > dst[edge+1] && dst[edge+2] < dst[edge+1])
        profile.render(src,dst,101,101,options.copy(distortion=false)) {}
        assertEquals(1f/.55f,dst[300],1e-5f)
        assertEquals(.5f,dst[(50*101+50)*3],1e-6f)
        assertEquals(1f,src[300],0f)
    }
}
