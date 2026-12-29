package com.expstudio.triforge;

/** Trusted Android plugin panel and its serialized editor-worker entry points only. */
final class MobilePluginNative {
    static { System.loadLibrary("triforge_android"); }
    private MobilePluginNative(){}
    /** Pure inspection, no scene or IO effects. */
    static native byte[] inspect(byte[] manifest);
    /** Call on the same editor worker as NativeSession; never expose to provider tools. */
    static native byte[] invoke(long editorHandle,byte[] manifest,byte[] commandId,boolean trustedEnabled);
}
