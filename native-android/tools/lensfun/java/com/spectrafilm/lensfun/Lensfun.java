/* GPL-3.0-only. Test declarations for the real, unchanged JNI entry points. */
package com.spectrafilm.lensfun;
import java.nio.ByteBuffer;
public class Lensfun {
 static { System.loadLibrary("lensfun");System.loadLibrary("sflensfun"); }
 public native String cameras(String database);
 public native String lenses(String database,String cameraId);
 public native String resolve(String db,String make,String model,String lensMake,String lens,String camId,String lensId);
 public native long prepare(String db,String cameraId,String lensId,double focal,double aperture,double distance,int w,int h,int orientation,boolean dist,boolean vign,boolean crop);
 public native int flags(long token);
 public native void colorRows(long token,ByteBuffer data,int first,int count);
 public native void geometryRows(long token,ByteBuffer src,ByteBuffer dst,int first,int count);
 public native void close(long token);
}
