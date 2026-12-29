package com.expstudio.triforge;

/** JNI entry points, owned by AgentPanel's single worker. No static keys. */
final class ProviderNative {
    static { System.loadLibrary("triforge_android"); }
    private ProviderNative() {}
    static native long open(int provider,byte[] key,byte[] customBase,boolean approved);
    static native byte[] destination(long handle);
    // First row: empty for success, or sanitized error. Subsequent rows are
    // UTF-8 "id\ndisplayName\nexactEffort1\n..."; provider IDs/names cannot contain LF.
    static native byte[][] refresh(long handle,ProviderTransport transport);
    // Two rows: "ok"/"error", then final text or sanitized error.
    static native byte[][] text(long handle,ProviderTransport transport,byte[] model,byte[] prompt,int outputTokens,byte[] effort);
    static native void close(long handle);
}
