/* GPL-3.0-only. Execute the actual JNI buffer/handle boundary on a host JVM. */
package com.spectrafilm.lensfun;
import java.nio.*;
public class JniContract {
 static void check(boolean v,String m){if(!v)throw new AssertionError(m);}
 static void rejected(Runnable action){try{action.run();throw new AssertionError("invalid request accepted");}catch(IllegalArgumentException expected){}}
 public static void main(String[] args){
  Lensfun lf=new Lensfun();String dir=args[0],cam="Fixture\nBody\n",lens="Fixture\nLens 12mm\n1\nfixture";
  check(lf.resolve(dir,"Fixture","Body","","Lens 12mm","","").contains("\"matched\""),"profile resolution");
  check(lf.cameras(dir).contains("Fixture"),"camera catalog");check(lf.lenses(dir,cam).contains("12mm"),"lens catalog");
  int w=301,h=301,bytes=w*h*12,prefix=16;
  long token=lf.prepare(dir,cam,lens,12,4,1000,w,h,1,true,true,true);check(lf.flags(token)==3,"active models");
  ByteBuffer src=ByteBuffer.allocateDirect(prefix+bytes+16).order(ByteOrder.nativeOrder());
  for(int i=0;i<src.capacity()/4;i++)src.putFloat(i*4,2f);src.putFloat(0,-999f);src.putFloat(prefix+bytes,-777f);src.position(prefix).limit(prefix+bytes);
  lf.colorRows(token,src,0,h);check(src.position()==prefix&&src.limit()==prefix+bytes,"buffer cursor changed");check(src.getFloat(0)==-999f,"prefix overwritten");check(src.duplicate().order(ByteOrder.nativeOrder()).clear().getFloat(prefix+bytes)==-777f,"suffix overwritten");check(src.getFloat(prefix)>2,"physical vignetting/HDR");
  ByteBuffer out=ByteBuffer.allocateDirect(bytes).order(ByteOrder.nativeOrder());lf.geometryRows(token,src.asReadOnlyBuffer().order(ByteOrder.nativeOrder()),out,0,h);
  for(int i=0;i<bytes;i+=4)check(Float.isFinite(out.getFloat(i))&&out.getFloat(i)>0,"corrupted output");
  rejected(()->lf.colorRows(token,src.asReadOnlyBuffer(),0,1));
  rejected(()->lf.colorRows(token,ByteBuffer.allocate(bytes),0,1));
  rejected(()->lf.colorRows(token,ByteBuffer.allocateDirect(bytes).limit(bytes-4),0,1));
  rejected(()->lf.colorRows(token,ByteBuffer.allocateDirect(bytes+4).position(1),0,1));
  rejected(()->lf.geometryRows(token,src,src,0,1));
  rejected(()->lf.colorRows(token,src,h-2,3));
  rejected(()->lf.colorRows(token,src,-1,1));
  lf.close(token);lf.close(token);rejected(()->lf.flags(token));
  check(src.duplicate().order(ByteOrder.nativeOrder()).clear().getFloat(0)==-999f,"error path touched source");
  System.out.println("PASS real JNI: matching, catalogs, active flags, logical buffer windows, HDR, read-only sources, rejected read-only destinations/heap/truncated/unaligned/overlap/row ranges and retired handles");
 }
}
