package com.expstudio.triforge;

import android.app.Activity;
import android.app.AlertDialog;
import android.os.Build;
import android.text.Editable;
import android.text.InputFilter;
import android.text.InputType;
import android.view.View;
import android.view.WindowManager;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Spinner;
import android.widget.TextView;

import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Opt-in text panel. Provider results are untrusted display text, not tool calls.
 * All network and native session access is serialized on this panel's worker. */
final class AgentPanel {
    private static final String[] BASES={
        "https://api.openai.com/v1",
        "https://generativelanguage.googleapis.com/v1beta",
        "https://api.anthropic.com/v1",
        "https://api.groq.com/openai/v1"
    };
    private final Activity activity;
    private final ExecutorService worker=Executors.newSingleThreadExecutor();
    private AlertDialog dialog;
    private Spinner providers,models,efforts;
    private EditText custom,key,prompt;
    private TextView status,output,destination;
    private Button connect,refresh,disconnect,send;
    private final ArrayList<Model> catalog=new ArrayList<>();
    private boolean busy,connected,rebuilding,closed;
    private int lastProvider=-1;
    private long session; // worker only
    private String approvedDestination=""; // UI thread only
    private volatile ProviderTransport activeTransport;
    private volatile boolean closing;
    private RemoteAgentControls remote;
    private static final class Model {
        final String id,name;
        final String[] levels;
        Model(String id,String name,String[] levels){this.id=id;this.name=name;this.levels=levels;}
    }
    private interface Operation { Result run() throws Exception; }
    private static final class Result {
        boolean connected;
        String destination="",status="",reply;
        ArrayList<Model> catalog;
    }
    AgentPanel(Activity activity){this.activity=activity;}
    private String t(int id,Object...args){return activity.getString(id,args);}
    private static byte[] utf8(String value){return value.getBytes(StandardCharsets.UTF_8);}
    private static String text(byte[] value){return value==null?"":new String(value,StandardCharsets.UTF_8);}
    private int dp(int size){return Math.round(size*activity.getResources().getDisplayMetrics().density);}
    private TextView label(int textId){
        TextView view=new TextView(activity);view.setText(textId);view.setTextSize(13);view.setPadding(0,dp(6),0,dp(4));return view;
    }
    private Button button(int id,Runnable action){
        Button b=new Button(activity);b.setAllCaps(false);b.setText(id);b.setOnClickListener(v->action.run());return b;
    }
    private void list(Spinner spinner,String[] values){
        ArrayAdapter<String> a=new ArrayAdapter<>(activity,android.R.layout.simple_spinner_item,values);
        a.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);spinner.setAdapter(a);
    }
    private static void noPersistence(View v){
        v.setSaveEnabled(false);
        if(Build.VERSION.SDK_INT>=26)v.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
    }
    void show(){
        if(closed)return;
        LinearLayout box=new LinearLayout(activity);box.setOrientation(LinearLayout.VERTICAL);box.setPadding(dp(18),dp(8),dp(18),dp(12));
        box.addView(label(R.string.agent_notice));
        providers=new Spinner(activity);list(providers,new String[]{"OpenAI","Gemini","Claude","Groq",t(R.string.agent_custom)});
        box.addView(label(R.string.agent_provider));box.addView(providers);
        custom=new EditText(activity);custom.setSingleLine(true);custom.setHint("https://provider.example/v1");
        custom.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_URI);custom.setFilters(new InputFilter[]{new InputFilter.LengthFilter(1024)});
        noPersistence(custom);box.addView(custom);
        destination=label(R.string.agent_destination_none);destination.setTextIsSelectable(true);box.addView(destination);
        providers.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener(){
            @Override public void onNothingSelected(AdapterView<?> p){}
            @Override public void onItemSelected(AdapterView<?> p,View v,int pos,long id){
                if(!connected&&!busy&&key!=null){
                    if(lastProvider!=-1&&lastProvider!=pos){eraseKey();custom.setText("");}
                    lastProvider=pos;updateProviderChoice();
                }
            }
        });
        key=new EditText(activity);key.setSingleLine(true);key.setHint(R.string.agent_key);
        key.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_PASSWORD|InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        key.setImeOptions(android.view.inputmethod.EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING);
        key.setFilters(new InputFilter[]{new InputFilter.LengthFilter(8192)});key.setFreezesText(false);noPersistence(key);
        box.addView(key);
        connect=button(R.string.agent_connect,this::confirmConnect);box.addView(connect);
        LinearLayout control=new LinearLayout(activity);
        refresh=button(R.string.agent_refresh,this::refreshModels);disconnect=button(R.string.agent_disconnect,this::disconnect);
        control.addView(refresh,new LinearLayout.LayoutParams(0,-2,1));control.addView(disconnect,new LinearLayout.LayoutParams(0,-2,1));box.addView(control);
        status=label(R.string.agent_destination_none);box.addView(status);
        box.addView(label(R.string.agent_model));models=new Spinner(activity);list(models,new String[]{t(R.string.agent_model_none)});box.addView(models);
        box.addView(label(R.string.agent_effort));efforts=new Spinner(activity);list(efforts,new String[]{t(R.string.agent_default)});box.addView(efforts);
        models.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener(){
            @Override public void onNothingSelected(AdapterView<?> p){}
            @Override public void onItemSelected(AdapterView<?> p,View v,int pos,long id){if(!rebuilding)updateEfforts();}
        });
        prompt=new EditText(activity);prompt.setHint(R.string.agent_prompt);
        prompt.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_FLAG_MULTI_LINE|InputType.TYPE_TEXT_FLAG_CAP_SENTENCES);
        prompt.setMinLines(3);prompt.setMaxLines(8);prompt.setFilters(new InputFilter[]{new InputFilter.LengthFilter(12000)});noPersistence(prompt);
        box.addView(prompt);
        if(activity instanceof MainActivity){
            remote=new RemoteAgentControls((MainActivity)activity,box,new RemoteAgentControls.Hooks(){
                @Override public boolean ready(){return connected&&!busy&&!closed&&model()!=null;}
                @Override public RemoteAgentControls.Settings settings(){
                    Model current=model();if(current==null)return null;
                    return new RemoteAgentControls.Settings(current.id,selectedEffort(),prompt.getText().toString(),approvedDestination);
                }
                @Override public void running(boolean running){
                    busy=running;if(running)status.setText(R.string.remote_working);setControls();
                }
                @Override public byte[][] request(byte[] model,byte[] effort,byte[] prompt,int tokens,java.util.function.BooleanSupplier cancelled) throws Exception{
                    if(closing||cancelled.getAsBoolean())return new byte[][]{utf8("error"),utf8("Cancelled")};
                    java.util.concurrent.Future<byte[][]> task=worker.submit(()->{
                        if(closing||cancelled.getAsBoolean()||session==0)return new byte[][]{utf8("error"),utf8("Cancelled")};
                        ProviderTransport transport=new ProviderTransport(text(ProviderNative.destination(session)));
                        activeTransport=transport;
                        try{
                            if(closing||cancelled.getAsBoolean()){transport.cancel();return new byte[][]{utf8("error"),utf8("Cancelled")};}
                            return ProviderNative.text(session,transport,model,prompt,tokens,effort);
                        }finally{activeTransport=null;transport.finish();}
                    });
                    try{return task.get(110,java.util.concurrent.TimeUnit.SECONDS);}
                    catch(Exception failure){
                        cancelNetwork();task.cancel(true);throw failure;
                    }
                }
                @Override public void cancelNetwork(){ProviderTransport t=activeTransport;if(t!=null)t.cancel();}
                @Override public void result(String message,String reply){if(!closed){status.setText(message);if(reply!=null)output.setText(reply);}}
            });
        }
        send=button(R.string.agent_send,this::confirmSend);box.addView(send);
        box.addView(label(R.string.agent_reply));output=label(R.string.agent_reply_empty);output.setTextIsSelectable(true);noPersistence(output);box.addView(output);
        ScrollView scroll=new ScrollView(activity);scroll.addView(box);
        dialog=new AlertDialog.Builder(activity).setTitle(R.string.agent_title).setView(scroll).setNegativeButton(android.R.string.cancel,null).create();
        dialog.setOnDismissListener(d->close());
        // Protect key entry and selected replies against incidental screenshots and
        // recents snapshots. This cannot prevent all OS/keyboard memory copies.
        dialog.show();
        if(dialog.getWindow()!=null){dialog.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);dialog.getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);}
        lastProvider=providers.getSelectedItemPosition();updateProviderChoice();setControls();
    }
    private void updateProviderChoice(){
        int p=providers.getSelectedItemPosition();
        custom.setVisibility(p==4?View.VISIBLE:View.GONE);
        destination.setText(p>=0&&p<BASES.length?BASES[p]:t(R.string.agent_destination_none));
    }
    private String chosenBase(){
        int p=providers.getSelectedItemPosition();
        return p>=0&&p<BASES.length?BASES[p]:custom.getText().toString().trim();
    }
    private void setControls(){
        if(closed)return;
        providers.setEnabled(!busy&&!connected);custom.setEnabled(!busy&&!connected);key.setEnabled(!busy&&!connected);
        connect.setEnabled(!busy&&!connected);
        refresh.setEnabled(!busy&&connected);disconnect.setEnabled(!busy&&connected);
        boolean has=!catalog.isEmpty();
        models.setEnabled(!busy&&connected&&has);
        Model model=model();
        efforts.setEnabled(!busy&&connected&&model!=null&&model.levels.length>0);
        prompt.setEnabled(!busy&&connected&&has);send.setEnabled(!busy&&connected&&has);
        if(remote!=null)remote.refreshEnabled();
    }
    private Model model(){
        int at=models.getSelectedItemPosition();return at>=0&&at<catalog.size()?catalog.get(at):null;
    }
    private String selectedEffort(){
        Model m=model();int index=efforts.getSelectedItemPosition()-1;
        return m!=null&&index>=0&&index<m.levels.length?m.levels[index]:"";
    }
    private void updateEfforts(){
        if(closed)return;
        Model m=model();String[] values=new String[1+(m==null?0:m.levels.length)];
        values[0]=t(R.string.agent_default);
        if(m!=null)System.arraycopy(m.levels,0,values,1,m.levels.length);
        list(efforts,values);efforts.setSelection(0);setControls();
    }
    private void setCatalog(ArrayList<Model> entries){
        rebuilding=true;
        catalog.clear();if(entries!=null)catalog.addAll(entries);
        String[] names=new String[Math.max(1,catalog.size())];
        if(catalog.isEmpty())names[0]=t(R.string.agent_model_none);
        else for(int i=0;i<catalog.size();i++){Model m=catalog.get(i);names[i]=m.name.equals(m.id)?m.id:m.name+" ("+m.id+")";}
        list(models,names);models.setSelection(0);rebuilding=false;updateEfforts();
    }
    private byte[] takeKey(){
        // Avoid a Java String containing the key; copy only allowed ASCII chars.
        Editable editable=key.getText();int length=editable.length();
        if(length==0||length>8192)return null;
        byte[] bytes=new byte[length];
        for(int i=0;i<length;++i){
            char c=editable.charAt(i);
            if(c<=32||c>=127){Arrays.fill(bytes,(byte)0);return null;}
            bytes[i]=(byte)c;
        }
        // Overwrite editable content before clearing; OS input buffers still
        // cannot be guaranteed to have been erased.
        eraseKey();return bytes;
    }
    private void eraseKey(){
        if(key==null)return;
        Editable editable=key.getText();int length=editable.length();
        char[] zero=new char[length];Arrays.fill(zero,'0');
        editable.replace(0,length,new String(zero));Arrays.fill(zero,'\0');editable.clear();
    }
    private void confirmConnect(){
        if(busy||connected||closed)return;
        int p=providers.getSelectedItemPosition();String base=chosenBase();
        if(p<0||p>4||base.isEmpty()||key.length()==0){status.setText(R.string.agent_config_needed);return;}
        new AlertDialog.Builder(activity).setTitle(R.string.agent_confirm_connect)
                .setMessage(t(R.string.agent_connect_disclosure,base)).setNegativeButton(android.R.string.cancel,null)
                .setPositiveButton(R.string.agent_allow,(d,w)->{
                    if(closed||busy)return;
                    byte[] secret=takeKey();if(secret==null){status.setText(R.string.agent_key_invalid);return;}
                    byte[] customBase=utf8(p==4?base:"");
                    submit(()->{
                        try{
                            session=ProviderNative.open(p,secret,customBase,p==4);
                            if(session==0)throw new IllegalStateException();
                        }finally{Arrays.fill(secret,(byte)0);}
                        try{
                            return discover();
                        }catch(Exception|LinkageError e){
                            closeNative();
                            Result failed=new Result();failed.status=t(R.string.agent_operation_failed);return failed;
                        }
                    },secret);
                }).show();
    }
    private Result discover(){
        Result r=new Result();r.connected=true;r.destination=text(ProviderNative.destination(session));
        if(closing)return r;
        ProviderTransport transport=new ProviderTransport(r.destination);activeTransport=transport;
        try{
            if(closing){transport.cancel();return r;}
            byte[][] rows=ProviderNative.refresh(session,transport);
            if(rows==null||rows.length<1)throw new IllegalStateException();
            String error=text(rows[0]);r.catalog=new ArrayList<>();
            if(!error.isEmpty()){r.status=error;return r;}
            for(int i=1;i<rows.length;i++){
                String[] parts=text(rows[i]).split("\n",-1);
                if(parts.length<2||parts[0].isEmpty())throw new IllegalStateException();
                r.catalog.add(new Model(parts[0],parts[1],Arrays.copyOfRange(parts,2,parts.length)));
            }
            r.status=t(R.string.agent_models_loaded,r.catalog.size());return r;
        }finally{activeTransport=null;transport.finish();}
    }
    private void refreshModels(){
        if(closed||busy||!connected)return;
        submit(this::discover,null);
    }
    private void confirmSend(){
        if(busy||closed||!connected)return;
        Model m=model();if(m==null)return;
        String content=prompt.getText().toString();
        if(content.trim().isEmpty()){status.setText(R.string.agent_prompt_needed);return;}
        String effort=selectedEffort();
        String dest=approvedDestination;
        new AlertDialog.Builder(activity).setTitle(R.string.agent_confirm_send)
                .setMessage(t(R.string.agent_send_disclosure,dest,m.id))
                .setNegativeButton(android.R.string.cancel,null)
                .setPositiveButton(R.string.agent_send,(d,w)->{
                    if(closed||busy)return;
                    submit(()->{
                        Result r=new Result();r.connected=true;r.destination=dest;
                        ProviderTransport transport=new ProviderTransport(dest);activeTransport=transport;
                        try{
                            if(closing){transport.cancel();return r;}
                            byte[][] result=ProviderNative.text(session,transport,utf8(m.id),utf8(content),2048,utf8(effort));
                            if(result==null||result.length!=2)throw new IllegalStateException();
                            if("ok".equals(text(result[0]))){r.reply=text(result[1]);r.status=t(R.string.agent_complete);}
                            else r.status=text(result[1]);
                            return r;
                        }finally{activeTransport=null;transport.finish();}
                    },null);
                }).show();
    }
    private void disconnect(){
        if(busy||closed||!connected)return;
        submit(()->{closeNative();Result r=new Result();r.status=t(R.string.agent_disconnected);r.catalog=new ArrayList<>();return r;},null);
    }
    private void closeNative(){
        if(session!=0){long h=session;session=0;ProviderNative.close(h);}
    }
    private void submit(Operation operation,byte[] disposer){
        busy=true;status.setText(R.string.agent_working);setControls();
        try{worker.execute(()->{
            Result result;
            try{result=operation.run();}
            catch(Exception|LinkageError e){
                result=new Result();result.connected=session!=0;
                if(result.connected){
                    try{result.destination=text(ProviderNative.destination(session));}catch(Exception|LinkageError ignored){}
                }
                result.status=t(R.string.agent_operation_failed);
                // Failed catalog/configuration must not keep stale model IDs.
                result.catalog=new ArrayList<>();
            }finally{if(disposer!=null)Arrays.fill(disposer,(byte)0);}
            final Result r=result;
            activity.runOnUiThread(()->{
                if(closed)return;
                busy=false;connected=r.connected;approvedDestination=r.destination;
                if(r.catalog!=null)setCatalog(r.catalog);
                if(!connected){approvedDestination="";eraseKey();updateProviderChoice();output.setText(R.string.agent_reply_empty);prompt.getText().clear();}
                else destination.setText(r.destination);
                if(r.reply!=null)output.setText(r.reply);
                status.setText(r.status);setControls();
            });
        });}catch(RuntimeException e){
            if(disposer!=null)Arrays.fill(disposer,(byte)0);
            busy=false;status.setText(R.string.agent_operation_failed);setControls();
        }
    }
    void close(){
        if(closed)return;closed=true;closing=true;
        if(remote!=null)remote.close();
        eraseKey();if(prompt!=null)prompt.getText().clear();if(output!=null)output.setText("");
        catalog.clear();ProviderTransport transport=activeTransport;if(transport!=null)transport.cancel();
        try{worker.execute(this::closeNative);}finally{worker.shutdown();}
        if(dialog!=null&&dialog.isShowing())dialog.dismiss();
    }
}
