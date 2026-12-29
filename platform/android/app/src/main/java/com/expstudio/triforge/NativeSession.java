package com.expstudio.triforge;

final class NativeSession {
    static { System.loadLibrary("triforge_android"); }
    private NativeSession() {}
    static native long open(byte[] privateFilePath);
    static native void close(long handle);
    static native byte[] status(long handle);
    static native long[] ids(long handle);
    static native byte[][] names(long handle);
    static native long selection(long handle);
    static native double[] transform(long handle);
    static native boolean applyTransform(long handle, double[] transform);
    static native boolean rename(long handle, byte[] nameUtf8);
    static native boolean select(long handle, long entity);
    static native boolean create(long handle, int primitive);
    static native boolean remove(long handle);
    static native boolean duplicate(long handle);
    static native boolean undo(long handle);
    static native boolean redo(long handle);
    static native boolean save(long handle);
    static native boolean canAutosave(long handle);
    static native boolean preset(long handle, int kind);
    static native boolean importProject(long handle, byte[] project);
    static native byte[] exportProject(long handle);
    static native boolean pick(long handle, double u, double v, long displayedRevision);
    static native boolean orbit(long handle, double dx, double dy);
    static native boolean zoom(long handle, double wheel);
    static native int[] render(long handle, int width, int height, int quality);
    static native int[] frameSize(long handle);
    static native long frameRevision(long handle);
    static native int renderScale(long handle);
    static native byte[] renderBackend(long handle);
    static native double renderMilliseconds(long handle);
}
