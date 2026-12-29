package com.expstudio.triforge;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
public final class MobileAgentJniSmoke {
    static byte[] u(String s){return s.getBytes(StandardCharsets.UTF_8);}
    static String s(byte[] b){return new String(b,StandardCharsets.UTF_8);}
    static void check(boolean yes){if(!yes)throw new AssertionError();}
    static final class Broker implements MobileAgentNative.Approval {
        int calls=0;
        boolean cancel=false;
        @Override public boolean cancelled(){return cancel;}
        @Override public boolean approve(byte[] tool,byte[] arguments,int risk){
            check(s(tool).equals("entity_create_cube")||s(tool).equals("transform_set_position"));
            check(risk==1);calls++;return true;
        }
    }
    static void reply(long run,String response){
        byte[][] request=MobileAgentNative.next(run);check(request!=null&&request.length==5);
        long ticket=Long.parseUnsignedLong(s(request[0]));
        check(MobileAgentNative.accept(run,ticket,true,u(response)));
    }
    public static void main(String[] args)throws Exception{
        Path file=Files.createTempDirectory("tri-live-jni").resolve("working.tfproj");
        long session=NativeSession.open(u(file.toString()));check(session!=0);
        int original=NativeSession.ids(session).length;
        Broker broker=new Broker();
        long run=MobileAgentNative.open(session,0,1|2|4,false,u("model"),u(""),u("Build a cube"),broker);
        long newId=0;
        try{
            reply(run,"{\"kind\":\"call\",\"tool\":\"scene_summary\",\"arguments\":{}}");check(broker.calls==0);
            reply(run,"{\"kind\":\"call\",\"tool\":\"entity_create_cube\",\"arguments\":{\"name\":\"JNI cube\",\"parent\":null}}");
            check(NativeSession.ids(session).length==original+1&&broker.calls==1);
            long[] ids=NativeSession.ids(session);newId=ids[ids.length-1];
            reply(run,"{\"kind\":\"call\",\"tool\":\"transform_set_position\",\"arguments\":{\"id\":\""+Long.toUnsignedString(newId)+"\",\"value\":[3,1,0]}}");
            check(broker.calls==2);reply(run,"{\"kind\":\"final\",\"text\":\"Done\"}");
            byte[][] info=MobileAgentNative.info(run);check(s(info[0]).equals("3")&&s(info[4]).equals("2"));
            check(NativeSession.select(session,newId)&&NativeSession.transform(session)[0]==3);
            int[] frame=NativeSession.render(session,240,180,1);check(frame.length==240*180);
        }finally{MobileAgentNative.close(run);NativeSession.close(session);}
        long restored=NativeSession.open(u(file.toString()));
        try{check(NativeSession.ids(restored).length==original+1&&NativeSession.select(restored,newId)&&NativeSession.transform(restored)[0]==3);}
        finally{NativeSession.close(restored);}
        System.out.println("Live mobile agent JNI smoke passed: approvals, actual Document edit, render and restore");
    }
}
