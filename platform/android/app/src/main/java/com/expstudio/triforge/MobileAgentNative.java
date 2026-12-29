package com.expstudio.triforge;

/** The live Document and run are accessed only on MainActivity's editor worker. */
final class MobileAgentNative {
    interface Approval {
        boolean cancelled();
        boolean approve(byte[] tool,byte[] arguments,int risk);
    }
    static { System.loadLibrary("triforge_android"); }
    private MobileAgentNative(){}
    static native long open(long editorHandle,int mode,int groups,boolean selected,byte[] model,byte[] effort,byte[] goal,Approval broker);
    static native byte[][] next(long run);
    static native boolean accept(long run,long ticket,boolean ok,byte[] response);
    static native byte[][] info(long run);
    static native void cancel(long run);
    static native void close(long run);
}
