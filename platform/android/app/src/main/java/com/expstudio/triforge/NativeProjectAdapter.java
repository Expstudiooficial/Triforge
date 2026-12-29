package com.expstudio.triforge;

import java.nio.charset.StandardCharsets;
import java.nio.file.Path;

/** Kept on the editor owner worker; adapts existing JNI APIs with canAutosave readiness getter. */
final class NativeProjectAdapter implements ProjectSessionController.NativeAdapter {
    @Override public long open(Path scene){return NativeSession.open(scene.toAbsolutePath().toString().getBytes(StandardCharsets.UTF_8));}
    @Override public boolean canAutosave(long handle){return NativeSession.canAutosave(handle);}
    @Override public boolean save(long handle){return NativeSession.save(handle);}
    @Override public void close(long handle){NativeSession.close(handle);}
}

