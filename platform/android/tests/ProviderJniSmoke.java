package com.expstudio.triforge;

import java.net.URI;
import java.nio.charset.StandardCharsets;

public final class ProviderJniSmoke {
    private static byte[] utf8(String value){return value.getBytes(StandardCharsets.UTF_8);}
    private static String text(byte[] value){return new String(value,StandardCharsets.UTF_8);}
    private static void check(boolean yes,String message){if(!yes)throw new AssertionError(message);}
    private static boolean wiped(byte[] b){for(byte c:b)if(c!=0)return false;return true;}
    static final class Mock extends ProviderTransport {
        int calls=0;
        byte[] disposableKey;
        Mock(){super("https://api.openai.com/v1");}
        @Override Result exchange(byte[] url,int auth,int dialect,byte[] key,byte[] body){
            calls++;disposableKey=key;
            check(auth==0&&dialect==0&&text(key).equals("synthetic-key-for-smoke"),"provider auth/dialect");
            if(body.length==0){
                check(text(url).startsWith("https://api.openai.com/v1/models?"),"catalog scope");
                return new Result(200,utf8("{\"data\":[{\"id\":\"gpt-5.5\"},{\"id\":\"custom-model\"}]}"));
            }
            check(text(url).equals("https://api.openai.com/v1/responses"),"inference scope");
            String request=text(body);
            check(request.contains("\"effort\":\"high\"")&&request.contains("hello from synthetic test")&&request.contains("\"max_output_tokens\":100")&&!request.contains("synthetic-key"),"correct request fields");
            return new Result(200,utf8("{\"status\":\"completed\",\"output\":[{\"type\":\"message\",\"content\":[{\"type\":\"output_text\",\"text\":\"verified response\"}]}]}"));
        }
    }
    public static void main(String[] args) {
        ProviderTransport actual=new ProviderTransport("https://api.openai.com/v1");
        try{
            check(actual.accepts(URI.create("https://api.openai.com/v1/models?limit=100")),"allowed URI");
            for(String s:new String[]{"http://api.openai.com/v1/models","https://api.openai.com.evil.example/v1/models","https://api.openai.com/v10/models","https://api.openai.com:443/v1/models","https://user@api.openai.com/v1/models","https://api.openai.com/v1/models#frag","https://api.openai.com/v1/../other","https://api.openai.com/v1/%2e%2e/other"})
                check(!actual.accepts(URI.create(s)),"reject URI");
            byte[] offOrigin=utf8("throwaway-key");
            check(actual.exchange(utf8("https://not-approved.example/v1/models"),0,0,offOrigin,new byte[0]).status==0&&wiped(offOrigin),"reject off-origin without network and wipe key");
        }finally{actual.finish();}
        byte[] input=utf8("synthetic-key-for-smoke");
        long h=ProviderNative.open(0,input,new byte[0],false);
        check(h!=0&&wiped(input),"JNI native ownership and initial input wipe");
        Mock mock=new Mock();
        try{
            check(text(ProviderNative.destination(h)).equals("https://api.openai.com/v1"),"fixed destination");
            byte[][] rows=ProviderNative.refresh(h,mock);
            check(rows.length==3&&rows[0].length==0,"catalog");
            check(text(rows[1]).equals("gpt-5.5\ngpt-5.5\nnone\nlow\nmedium\nhigh\nxhigh"),"exact effort levels");
            check(text(rows[2]).equals("custom-model\ncustom-model"),"unknown model default only");
            check(wiped(mock.disposableKey),"per-request JNI key wiped");
            byte[][] denied=ProviderNative.text(h,mock,utf8("custom-model"),utf8("hello"),100,utf8("high"));
            check(text(denied[0]).equals("error")&&mock.calls==1,"unsupported effort never sent");
            byte[][] response=ProviderNative.text(h,mock,utf8("gpt-5.5"),utf8("hello from synthetic test"),100,utf8("high"));
            check(response.length==2&&text(response[0]).equals("ok")&&text(response[1]).equals("verified response"),"one-turn response");
            check(mock.calls==2&&wiped(mock.disposableKey),"one inference only and key wiped");
        }finally{ProviderNative.close(h);mock.finish();}
        byte[] blocked=utf8("another-synthetic-key");
        boolean rejected=false;
        try{ProviderNative.open(4,blocked,utf8("https://custom.example/v1"),false);}
        catch(IllegalArgumentException ex){rejected=true;}
        check(rejected&&wiped(blocked),"custom endpoint owner approval required");
        System.out.println("Provider JNI smoke passed: exact catalog/effort, one-turn text, URI policies, ephemeral keys");
    }
}
