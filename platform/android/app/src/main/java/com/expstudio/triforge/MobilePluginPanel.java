package com.expstudio.triforge;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.util.Base64;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.concurrent.atomic.AtomicReference;

/** Explicitly reviewed declarative scene plugins, scoped to one stable project ID. */
final class MobilePluginPanel {
    static final int IMPORT_REQUEST=4107;
    private static final int MAX_FILE=32*1024,MAX_PLUGINS=12,MAX_STORE=600*1024;
    private static final int BG=0xff121619,CARD=0xff21282d,TEXT=0xffedf5f7,MUTED=0xffa4b4bc,ACCENT=0xff65def3;
    private final MainActivity activity;
    private final String projectId,key;
    private final SharedPreferences preferences;
    private final ArrayList<Entry> entries=new ArrayList<>();
    private boolean closed,storageValid=true,reading=false,running=false;
    private AlertDialog dialog;
    private LinearLayout body;

    private static final class Entry {
        final byte[] bytes;
        final JSONObject summary;
        final String digest,id;
        final boolean enabled;
        Entry(byte[] bytes,JSONObject summary,String digest,boolean enabled) throws Exception {
            this.bytes=bytes.clone();this.summary=summary;this.digest=digest;this.id=summary.getString("id");this.enabled=enabled;
        }
        Entry enabled(boolean value)throws Exception {return new Entry(bytes,summary,digest,value);}
    }
    private MobilePluginPanel(MainActivity host,String id){
        activity=host;projectId=id;
        if(id==null||id.isEmpty()||id.length()>1024)throw new IllegalArgumentException("Invalid project ID");
        key="project-"+digest(utf8(id));
        preferences=activity.getSharedPreferences("triforge_declarative_plugins_v1",Activity.MODE_PRIVATE);
        load();
    }
    static MobilePluginPanel show(MainActivity activity,String projectId){
        MobilePluginPanel panel=new MobilePluginPanel(activity,projectId);panel.show();return panel;
    }
    private String tr(int id){return activity.getString(id);}
    private static byte[] utf8(String s){return s.getBytes(StandardCharsets.UTF_8);}
    private static String text(byte[] bytes){return bytes==null?"":new String(bytes,StandardCharsets.UTF_8);}
    private static String digest(byte[] bytes){
        try {
            byte[] hash=MessageDigest.getInstance("SHA-256").digest(bytes);
            StringBuilder result=new StringBuilder(64);
            for(byte b:hash)result.append(Character.forDigit((b>>>4)&15,16)).append(Character.forDigit(b&15,16));
            return result.toString();
        }catch(Exception e){throw new IllegalStateException("SHA-256 unavailable",e);}
    }
    private boolean active(){return !closed&&!activity.isFinishing()&&!activity.isDestroyed()&&projectId.equals(activity.currentProjectId());}
    private static JSONObject admitted(byte[] data)throws Exception {
        if(data==null||data.length==0||data.length>MAX_FILE)throw new IllegalArgumentException("Manifest exceeds 32 KiB");
        JSONObject summary=new JSONObject(text(MobilePluginNative.inspect(data)));
        if(!summary.optBoolean("ok"))throw new IllegalArgumentException(summary.optString("error","Invalid manifest"));
        return summary;
    }
    private void load(){
        try{
            String encoded=preferences.getString(key,"[]");
            if(encoded==null||encoded.length()>MAX_STORE)throw new IllegalStateException();
            JSONArray rows=new JSONArray(encoded);if(rows.length()>MAX_PLUGINS)throw new IllegalStateException();
            for(int i=0;i<rows.length();++i){
                JSONObject row=rows.getJSONObject(i);
                byte[] bytes=Base64.decode(row.getString("manifest"),Base64.NO_WRAP);
                String actual=digest(bytes);
                if(!actual.equals(row.getString("sha256")))throw new IllegalStateException();
                Entry e=new Entry(bytes,admitted(bytes),actual,row.getBoolean("enabled"));
                for(Entry previous:entries)if(previous.id.equals(e.id))throw new IllegalStateException();
                entries.add(e);
            }
        }catch(Exception|LinkageError failure){
            // Preserve a damaged store in place. Never silently reset or execute.
            entries.clear();storageValid=false;
        }
    }
    private boolean persist(ArrayList<Entry> proposed){
        try{
            JSONArray rows=new JSONArray();
            for(Entry e:proposed){
                JSONObject row=new JSONObject();
                row.put("manifest",Base64.encodeToString(e.bytes,Base64.NO_WRAP));
                row.put("sha256",e.digest);row.put("enabled",e.enabled);rows.put(row);
            }
            String encoded=rows.toString();
            if(encoded.length()>MAX_STORE||!preferences.edit().putString(key,encoded).commit())throw new IllegalStateException();
            entries.clear();entries.addAll(proposed);render();return true;
        }catch(Exception failure){message(tr(R.string.plugins_store_error));return false;}
    }
    private int dp(int n){return Math.round(n*activity.getResources().getDisplayMetrics().density);}
    private GradientDrawable rounded(int fill){
        GradientDrawable d=new GradientDrawable();d.setColor(fill);d.setCornerRadius(dp(14));return d;
    }
    private LinearLayout column(){LinearLayout l=new LinearLayout(activity);l.setOrientation(LinearLayout.VERTICAL);return l;}
    private TextView label(String text,int size,int color){
        TextView v=new TextView(activity);v.setText(text);v.setTextSize(size);v.setTextColor(color);v.setPadding(0,dp(3),0,dp(3));return v;
    }
    private void add(LinearLayout target,View child){
        LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-1,-2);lp.bottomMargin=dp(8);target.addView(child,lp);
    }
    private Button button(String text,Runnable action){
        Button b=new Button(activity);b.setText(text);b.setTextColor(TEXT);b.setAllCaps(false);b.setTextSize(14);
        b.setMinHeight(dp(48));b.setBackground(rounded(0xff30434d));b.setPadding(dp(12),dp(8),dp(12),dp(8));
        b.setOnClickListener(v->{if(active()&&!reading&&!running)action.run();});return b;
    }
    private void show(){
        ScrollView scroll=new ScrollView(activity);body=column();body.setPadding(dp(16),dp(16),dp(16),dp(16));body.setBackgroundColor(BG);
        scroll.addView(body);scroll.setFillViewport(true);
        dialog=new AlertDialog.Builder(activity).setTitle(R.string.plugins_title).setView(scroll).setNegativeButton(R.string.plugins_close,null).create();
        dialog.setOnDismissListener(d->closed=true);render();dialog.show();
    }
    void close(){closed=true;if(dialog!=null)dialog.dismiss();}
    private void message(String message){
        if(!active())return;
        new AlertDialog.Builder(activity).setTitle(R.string.plugins_title).setMessage(message).setPositiveButton(android.R.string.ok,null).show();
    }
    private void render(){
        if(body==null)return;body.removeAllViews();
        add(body,label(tr(R.string.plugins_intro),14,TEXT));
        if(!storageValid){add(body,label(tr(R.string.plugins_store_corrupt),14,ACCENT));return;}
        add(body,label(activity.getString(R.string.plugins_count,entries.size(),MAX_PLUGINS),12,MUTED));
        Button importButton=button(tr(R.string.plugins_import),this::chooseImport);importButton.setEnabled(!reading&&!running);add(body,importButton);
        Button sampleButton=button(tr(R.string.plugins_install_sample),()->review(utf8(SAMPLE)));sampleButton.setEnabled(!reading&&!running);add(body,sampleButton);
        if(reading||running)add(body,label(tr(R.string.plugins_working),13,ACCENT));
        if(entries.isEmpty())add(body,label(tr(R.string.plugins_empty),13,MUTED));
        for(Entry e:entries){
            LinearLayout card=column();card.setBackground(rounded(CARD));card.setPadding(dp(14),dp(12),dp(14),dp(12));
            TextView title=label(e.summary.optString("name"),19,TEXT);title.setTypeface(null,Typeface.BOLD);add(card,title);
            add(card,label(e.id+" • "+e.summary.optString("release")+" • "+tr(e.enabled?R.string.plugins_enabled:R.string.plugins_disabled),13,ACCENT));
            add(card,label(e.summary.optString("description"),13,MUTED));
            Button inspect=button(tr(R.string.plugins_review),()->reviewExisting(e));inspect.setEnabled(!running&&!reading);add(card,inspect);
            Button toggle=button(tr(e.enabled?R.string.plugins_disable:R.string.plugins_enable),()->toggle(e));toggle.setEnabled(!running&&!reading);add(card,toggle);
            JSONArray commands=e.summary.optJSONArray("commands");
            if(commands!=null)for(int i=0;i<commands.length();++i){
                JSONObject cmd=commands.optJSONObject(i);if(cmd==null)continue;
                add(card,label(cmd.optString("name")+" — "+cmd.optString("action"),14,TEXT));
                add(card,label(cmd.optString("description"),12,MUTED));
                Button run=button(activity.getString(R.string.plugins_run,cmd.optString("name")),()->askRun(e,cmd));
                run.setEnabled(e.enabled&&!reading&&!running);add(card,run);
            }
            Button remove=button(tr(R.string.plugins_remove),()->confirmRemove(e));remove.setEnabled(!running&&!reading);add(card,remove);
            add(body,card);
        }
    }
    private String summary(JSONObject summary)throws Exception{
        StringBuilder s=new StringBuilder(summary.getString("name")).append("\n").append(summary.getString("id")).append(" • ").append(summary.getString("release")).append("\n")
            .append(summary.getString("description")).append("\n\n").append(tr(R.string.plugins_capability_warning)).append("\n");
        JSONArray commands=summary.getJSONArray("commands");
        for(int i=0;i<commands.length();++i){JSONObject c=commands.getJSONObject(i);
            s.append("\n").append(c.getString("name")).append(" — ").append(c.getString("action")).append("\n").append(c.getString("description")).append("\n")
                .append(c.getBoolean("selectedEntity")?tr(R.string.plugins_selected_scope):tr(R.string.plugins_root_scope)).append("\n")
                .append(c.getJSONObject("args").toString(2)).append("\n");
        }
        return s.toString();
    }
    private void reviewExisting(Entry e){
        try{message(summary(e.summary)+"\nSHA-256: "+e.digest);}
        catch(Exception failure){message(tr(R.string.plugins_manifest_invalid));}
    }
    private void chooseImport(){
        if(!active()||!storageValid)return;
        Intent intent=new Intent(Intent.ACTION_OPEN_DOCUMENT);intent.setType("*/*");intent.addCategory(Intent.CATEGORY_OPENABLE);
        try{activity.startActivityForResult(intent,IMPORT_REQUEST);}catch(RuntimeException failure){message(tr(R.string.plugins_import_error));}
    }
    boolean onActivityResult(int requestCode,int resultCode,Intent data){
        if(requestCode!=IMPORT_REQUEST)return false;
        if(resultCode!=Activity.RESULT_OK||data==null||data.getData()==null||!active())return true;
        if(reading||running)return true;
        reading=true;render();Uri uri=data.getData();
        Thread reader=new Thread(()->{
            byte[] result=null;String error=null;
            try(InputStream input=activity.getContentResolver().openInputStream(uri)){
                if(input==null)throw new IllegalStateException();
                ByteArrayOutputStream buffer=new ByteArrayOutputStream();byte[] part=new byte[4096];int n;
                while((n=input.read(part))!=-1){if(n==0)continue;if(buffer.size()+n>MAX_FILE)throw new IllegalArgumentException("Manifest exceeds 32 KiB");buffer.write(part,0,n);}
                result=buffer.toByteArray();admitted(result);
            }catch(Exception|LinkageError failure){error=tr(R.string.plugins_import_error);}
            final byte[] bytes=result;final String problem=error;
            activity.runOnUiThread(()->{
                reading=false;if(!active())return;render();
                if(problem!=null||bytes==null)message(problem==null?tr(R.string.plugins_import_error):problem);
                else review(bytes);
            });
        },"TriForge plugin manifest reader");
        reader.setDaemon(true);reader.start();return true;
    }
    private void review(byte[] data){
        if(!active()||!storageValid)return;
        try{
            JSONObject parsed=admitted(data);Entry candidate=new Entry(data,parsed,digest(data),false);
            Entry old=find(candidate.id);
            if(old!=null&&old.digest.equals(candidate.digest)){message(tr(R.string.plugins_already_installed));return;}
            if(entries.size()>=MAX_PLUGINS&&old==null){message(tr(R.string.plugins_limit));return;}
            String review=summary(parsed)+"\nSHA-256: "+candidate.digest+"\n\n"+tr(old==null?R.string.plugins_trust_note:R.string.plugins_replace_note);
            new AlertDialog.Builder(activity).setTitle(R.string.plugins_trust_title).setMessage(review)
                .setNegativeButton(android.R.string.cancel,null).setPositiveButton(R.string.plugins_trust_install,(dialog,which)->{
                    if(!active())return;
                    ArrayList<Entry> next=new ArrayList<>(entries);Entry existing=find(candidate.id);
                    if(existing!=null)next.set(next.indexOf(existing),candidate);else if(next.size()<MAX_PLUGINS)next.add(candidate);else return;
                    persist(next);
                }).show();
        }catch(Exception|LinkageError failure){message(tr(R.string.plugins_manifest_invalid));}
    }
    private Entry find(String id){for(Entry e:entries)if(e.id.equals(id))return e;return null;}
    private boolean sameInstalled(Entry e){Entry current=find(e.id);return current!=null&&current.digest.equals(e.digest)&&Arrays.equals(current.bytes,e.bytes);}
    private void toggle(Entry e){
        if(!active()||!sameInstalled(e))return;
        try{
            ArrayList<Entry> next=new ArrayList<>(entries);Entry current=find(e.id);next.set(next.indexOf(current),current.enabled(!current.enabled));persist(next);
        }catch(Exception failure){message(tr(R.string.plugins_store_error));}
    }
    private void confirmRemove(Entry e){
        new AlertDialog.Builder(activity).setTitle(R.string.plugins_remove).setMessage(R.string.plugins_remove_note)
            .setNegativeButton(android.R.string.cancel,null).setPositiveButton(R.string.plugins_remove,(dialog,which)->{
                if(!active()||!sameInstalled(e))return;ArrayList<Entry> next=new ArrayList<>(entries);next.remove(find(e.id));persist(next);
            }).show();
    }
    private void askRun(Entry e,JSONObject cmd){
        if(!active()||!sameInstalled(e)||!e.enabled)return;
        try{
            String review=cmd.getString("action")+"\n"+cmd.getString("description")+"\n"+
                tr(cmd.getBoolean("selectedEntity")?R.string.plugins_selected_scope:R.string.plugins_root_scope)+"\n\n"+cmd.getJSONObject("args").toString(2);
            new AlertDialog.Builder(activity).setTitle(R.string.plugins_confirm_run).setMessage(review)
                .setNegativeButton(android.R.string.cancel,null).setPositiveButton(R.string.plugins_execute,(dialog,which)->run(e,cmd.optString("id"))).show();
        }catch(Exception failure){message(tr(R.string.plugins_manifest_invalid));}
    }
    private void run(Entry e,String commandId){
        if(!active()||running||reading||!sameInstalled(e))return;
        Entry actual=find(e.id);if(!actual.enabled||!digest(actual.bytes).equals(actual.digest))return;
        byte[] reviewed=actual.bytes.clone();AtomicReference<String> result=new AtomicReference<>(tr(R.string.plugins_execute_error));
        running=true;render();
        boolean accepted=activity.runMobileAgent(handle->{
            JSONObject response=new JSONObject(text(MobilePluginNative.invoke(handle,reviewed,utf8(commandId),true)));
            result.set(response.optString("message",tr(R.string.plugins_execute_error)));
        },()->{running=false;if(active()){render();message(result.get());}});
        if(!accepted){running=false;render();message(tr(R.string.plugins_busy));}
    }
    // A real, reviewable built-in example; no commands execute on installation.
    private static final String SAMPLE="{\"format\":\"triforge-mobile-plugin\",\"version\":1,\"id\":\"expstudio.neon-tools\",\"name\":\"Neon Tools\",\"release\":\"1.0.0\",\"description\":\"Three editor commands for a neon scene.\",\"commands\":["
      +"{\"id\":\"create-neon-cube\",\"name\":\"Create neon cube\",\"description\":\"Create a glowing cyan cube at origin height.\",\"action\":\"spawn_primitive\",\"args\":{\"kind\":\"cube\",\"name\":\"Neon cube\",\"position\":[0,1.5,0],\"rotationDegrees\":[0,0,0],\"scale\":[1,1,1],\"material\":{\"albedo\":[0.05,0.2,0.3],\"roughness\":0.3,\"metallic\":0.2,\"emissive\":[0.02,0.6,1],\"emissiveIntensity\":5}}},"
      +"{\"id\":\"gold\",\"name\":\"Apply gold\",\"description\":\"Apply a gold surface to the selected entity.\",\"action\":\"apply_material\",\"args\":{\"albedo\":[1,0.65,0.2],\"roughness\":0.22,\"metallic\":1,\"emissive\":[0,0,0],\"emissiveIntensity\":1}},"
      +"{\"id\":\"raise\",\"name\":\"Raise object\",\"description\":\"Move selection up 1 m.\",\"action\":\"transform_delta\",\"args\":{\"translation\":[0,1,0],\"rotationDegrees\":[0,0,0],\"scaleFactor\":[1,1,1]}}]}";
}
