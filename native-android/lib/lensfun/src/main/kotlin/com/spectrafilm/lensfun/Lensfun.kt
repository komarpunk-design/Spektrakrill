/* GPL-3.0-only. Android bridge; correction algorithms are original Lensfun. */
package com.spectrafilm.lensfun

import java.nio.ByteBuffer

object Lensfun {
 init { System.loadLibrary("lensfun"); System.loadLibrary("sflensfun") }
 external fun cameras(database: String): String
 external fun lenses(database: String, cameraId: String): String
 external fun resolve(database: String, make: String, model: String, lensMake: String, lensModel: String, cameraOverride: String, lensOverride: String): String
 external fun prepare(database: String, cameraId: String, lensId: String, focal: Double, aperture: Double, distance: Double, width: Int, height: Int, orientation: Int, distortion: Boolean, vignetting: Boolean, autoCrop: Boolean): Long
 external fun flags(token: Long): Int
 external fun colorRows(token: Long, pixels: ByteBuffer, first: Int, count: Int)
 external fun geometryRows(token: Long, source: ByteBuffer, destination: ByteBuffer, first: Int, count: Int)
 external fun close(token: Long)
}
