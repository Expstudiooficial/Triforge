package com.expstudio.triforge;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;

public final class JniSmoke {
    private static void require(boolean value,String what){if(!value)throw new AssertionError(what);}
    private static byte[] utf8(String value){return value.getBytes(StandardCharsets.UTF_8);}
    public static void main(String[] args) throws Exception {
        Path path=Files.createTempDirectory("triforge-mobile-jni").resolve("working.tfproj");
        long h=NativeSession.open(utf8(path.toString()));
        require(h!=0,"open");
        try {
            int original=NativeSession.ids(h).length;
            int[] before=NativeSession.render(h,240,180,1);
            require(before.length==240*180,"RGBA frame");
            require(NativeSession.create(h,0),"create");
            require(NativeSession.ids(h).length==original+1,"added entity");
            require(NativeSession.rename(h,utf8("Žltá kocka")),"UTF-8 rename");
            boolean found=false;
            for(byte[] b:NativeSession.names(h)){
                if(new String(b,StandardCharsets.UTF_8).equals("Žltá kocka"))found=true;
            }
            require(found,"UTF-8 entity names");
            double[] t=NativeSession.transform(h);t[0]=1.25;
            require(NativeSession.applyTransform(h,t),"transform");
            int[] after=NativeSession.render(h,240,180,1);
            require(!Arrays.equals(before,after),"render changed");
            require(NativeSession.undo(h)&&NativeSession.redo(h),"undo/redo");
            require(NativeSession.exportProject(h).length>0,"serialize");
            int[] high=NativeSession.render(h,240,180,2);
            long previous=NativeSession.frameRevision(h);
            int[] ultra=NativeSession.render(h,240,180,3);
            require(NativeSession.renderScale(h)==2&&!Arrays.equals(high,ultra),"real Ultra");
            require(!NativeSession.pick(h,.5,.5,previous),"stale picking");
        } finally {NativeSession.close(h);}
        long restored=NativeSession.open(utf8(path.toString()));
        try {require(NativeSession.ids(restored).length>0,"restore");}
        finally {NativeSession.close(restored);}
        System.out.println("JNI mobile host smoke passed");
    }
}
