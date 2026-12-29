package com.expstudio.triforge;

import javax.net.ssl.HttpsURLConnection;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.Proxy;
import java.net.URI;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.ScheduledThreadPoolExecutor;
import java.util.concurrent.ScheduledFuture;

/** One explicit provider operation. Uses Android/JVM platform TLS verification.
 * No disk cache, ambient proxy, redirect follow, or request/response logging. */
class ProviderTransport {
    private static final int LIMIT=4*1024*1024;
    private static final int CONNECT_MS=10_000, READ_MS=15_000;
    private static final ScheduledThreadPoolExecutor WATCHDOG=new ScheduledThreadPoolExecutor(1,r->{
        Thread t=new Thread(r,"TriForge provider deadline");t.setDaemon(true);return t;
    });
    static { WATCHDOG.setRemoveOnCancelPolicy(true); }
    private final String base;
    private final ScheduledFuture<?> watchdog;
    private final URI baseUri;
    private final long deadline=System.nanoTime()+TimeUnit.SECONDS.toNanos(90);
    private volatile boolean cancelled;
    private HttpsURLConnection active;
    static final class Result {
        final int status;
        final byte[] body;
        Result(int status, byte[] body){this.status=status;this.body=body;}
    }
    ProviderTransport(String approvedBase) {
        URI u=URI.create(approvedBase);
        if(!secureUri(u)||u.getRawQuery()!=null||approvedBase.endsWith("/"))throw new IllegalArgumentException("Invalid approved destination");
        base=approvedBase;baseUri=u;
        watchdog=WATCHDOG.schedule(this::cancel,90,TimeUnit.SECONDS);
    }
    private static boolean secureUri(URI u){
        return u!=null&&"https".equals(u.getScheme())&&u.getHost()!=null&&u.getRawUserInfo()==null&&u.getRawFragment()==null&&(u.getPort()==-1||u.getPort()==443);
    }
    boolean accepts(URI u){
        // Native Session already enforces a fixed base; duplicate the check at
        // the network boundary so credentials cannot cross origin or path.
        if(!secureUri(u)||u.getPort()!=baseUri.getPort()||!u.getHost().equalsIgnoreCase(baseUri.getHost()))return false;
        String path=u.getRawPath();
        return path!=null&&!path.contains("%")&&path.equals(u.normalize().getRawPath())&&
               u.toASCIIString().startsWith(base+"/")&&path.startsWith(baseUri.getRawPath()+"/");
    }
    private int remaining(int cap) {
        long left=TimeUnit.NANOSECONDS.toMillis(deadline-System.nanoTime());
        return cancelled||left<=0?0:(int)Math.min(left,cap);
    }
    void cancel(){
        HttpsURLConnection c;
        synchronized(this){cancelled=true;c=active;}
        if(c!=null)WATCHDOG.execute(c::disconnect);
    }
    void finish(){watchdog.cancel(false);cancel();}
    private boolean attach(HttpsURLConnection c){
        synchronized(this){if(cancelled)return false;active=c;return true;}
    }
    private void detach(HttpsURLConnection c){
        synchronized(this){if(active==c)active=null;}
    }
    static boolean cleanKey(byte[] bytes){
        if(bytes==null||bytes.length<1||bytes.length>8192)return false;
        for(byte b:bytes)if((b&255)<=32||(b&255)>=127)return false;
        return true;
    }
    static byte[] encode(String s){return s.getBytes(StandardCharsets.UTF_8);}
    // JNI calls this method synchronously. The key array is a disposable copy
    // of native key bytes and always zeroed; Java/network-header strings cannot
    // be reliably wiped, so none are stored or logged by this class.
    Result exchange(byte[] urlBytes,int auth,int dialect,byte[] key,byte[] body){
        HttpsURLConnection connection=null;
        try{
            if(!cleanKey(key)||urlBytes==null||urlBytes.length>8192||body==null||body.length>LIMIT||auth<0||auth>2||dialect<0||dialect>3)return failure();
            URI uri=URI.create(new String(urlBytes,StandardCharsets.UTF_8));
            if(!accepts(uri)||remaining(CONNECT_MS)==0)return failure();
            connection=(HttpsURLConnection)uri.toURL().openConnection(Proxy.NO_PROXY);
            if(!attach(connection))return failure();
            connection.setInstanceFollowRedirects(false);
            connection.setUseCaches(false);
            int connect=remaining(CONNECT_MS),read=remaining(READ_MS);
            if(connect==0||read==0)return failure();
            connection.setConnectTimeout(connect);
            connection.setReadTimeout(read);
            connection.setRequestProperty("Accept","application/json");
            connection.setRequestProperty("Accept-Encoding","identity");
            connection.setRequestProperty("Cache-Control","no-store");
            connection.setRequestProperty("Connection","close");
            connection.setRequestProperty("Content-Type","application/json");
            String secret=new String(key,StandardCharsets.US_ASCII);
            if(auth==0)connection.setRequestProperty("Authorization","Bearer "+secret);
            else if(auth==1)connection.setRequestProperty("x-goog-api-key",secret);
            else connection.setRequestProperty("x-api-key",secret);
            if(auth==2)connection.setRequestProperty("anthropic-version","2026-10-21");
            if(auth==1&&dialect==1)connection.setRequestProperty("Api-Revision","2026-05-20");
            Arrays.fill(key,(byte)0);
            if(body.length!=0){
                connection.setRequestMethod("POST");connection.setDoOutput(true);connection.setFixedLengthStreamingMode(body.length);
                if(remaining(CONNECT_MS)==0)return failure();
                try(OutputStream out=connection.getOutputStream()){out.write(body);}
            }else connection.setRequestMethod("GET");
            if(remaining(READ_MS)==0)return failure();
            int status=connection.getResponseCode();
            // Never read error bodies, which may echo credentials or prompts.
            if(status<200||status>=300)return new Result(status,new byte[0]);
            if(connection.getContentLengthLong()>LIMIT)return failure();
            byte[] buf=new byte[8192];
            try(InputStream in=connection.getInputStream();ByteArrayOutputStream out=new ByteArrayOutputStream()){
                while(true){
                    if(remaining(READ_MS)==0)return failure();
                    int n=in.read(buf);
                    if(n==-1)break;
                    if(n==0||out.size()>LIMIT-n)return failure();
                    out.write(buf,0,n);
                }
                if(remaining(READ_MS)==0)return failure();
                return new Result(status,out.toByteArray());
            }
        }catch(Exception e){return failure();}
        finally{
            if(key!=null)Arrays.fill(key,(byte)0);
            if(connection!=null){detach(connection);connection.disconnect();}
        }
    }
    private Result failure(){return new Result(0,new byte[0]);}
}
