package com.expstudio.triforge;

import android.app.AlertDialog;
import android.content.Context;
import android.view.View;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.Spinner;
import android.widget.TextView;

import java.nio.charset.StandardCharsets;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicReference;

/** Explicitly initiated, bounded editor agent; model calls and editor mutation
 * run on different serialized workers. Every approval is a trusted UI event. */
final class RemoteAgentControls {
    static final class Settings {
        final String model,effort,goal,destination;
        Settings(String m,String e,String g,String d){model=m;effort=e;goal=g;destination=d;}
    }
    interface Hooks {
        boolean ready();
        Settings settings();
        void running(boolean running);
        byte[][] request(byte[] model,byte[] effort,byte[] prompt,int tokens,java.util.function.BooleanSupplier cancelled) throws Exception;
        void cancelNetwork();
        void result(String status,String output);
    }
    private final MainActivity activity;
    private final Hooks hooks;
    private final Spinner mode;
    private final CheckBox summary,build,transform,materials,delete,selected;
    private final Button start,cancel;
    private boolean running,closed;
    private Broker broker;
    RemoteAgentControls(MainActivity a,LinearLayout box,Hooks h){
        activity=a;hooks=h;
        TextView heading=new TextView(a);heading.setText(R.string.remote_heading);heading.setTextSize(15);box.addView(heading);
        TextView notice=new TextView(a);notice.setText(R.string.remote_scope_notice);notice.setTextSize(12);box.addView(notice);
        mode=new Spinner(a);
        ArrayAdapter<String> modes=new ArrayAdapter<>(a,android.R.layout.simple_spinner_item,new String[]{t(R.string.remote_ask),t(R.string.remote_auto),t(R.string.remote_full)});
        modes.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);mode.setAdapter(modes);box.addView(mode);
        summary=check(box,R.string.remote_summary,true);
        build=check(box,R.string.remote_create,true);
        transform=check(box,R.string.remote_transform,true);
        materials=check(box,R.string.remote_materials,false);
        selected=check(box,R.string.remote_selected,false);
        delete=check(box,R.string.remote_delete,false);
        selected.setOnCheckedChangeListener((v,isChecked)->{if(isChecked)delete.setChecked(false);refreshEnabled();});
        mode.setOnItemSelectedListener(new android.widget.AdapterView.OnItemSelectedListener(){
            @Override public void onNothingSelected(android.widget.AdapterView<?> p){}
            @Override public void onItemSelected(android.widget.AdapterView<?> p,View v,int pos,long id){
                if(pos==1)delete.setChecked(false);refreshEnabled();
            }
        });
        LinearLayout row=new LinearLayout(a);
        start=new Button(a);start.setAllCaps(false);start.setText(R.string.remote_run);start.setOnClickListener(v->confirm());
        cancel=new Button(a);cancel.setAllCaps(false);cancel.setText(R.string.remote_cancel);cancel.setOnClickListener(v->cancel());
        row.addView(start,new LinearLayout.LayoutParams(0,-2,1));row.addView(cancel,new LinearLayout.LayoutParams(0,-2,1));box.addView(row);
        refreshEnabled();
    }
    private String t(int id,Object...args){return activity.getString(id,args);}
    private static byte[] utf8(String value){return value.getBytes(StandardCharsets.UTF_8);}
    private static String text(byte[] value){return value==null?"":new String(value,StandardCharsets.UTF_8);}
    private CheckBox check(LinearLayout box,int id,boolean yes){
        CheckBox b=new CheckBox(activity);b.setText(id);b.setChecked(yes);b.setSaveEnabled(false);box.addView(b);return b;
    }
    void refreshEnabled(){
        if(closed||start==null||cancel==null)return;
        boolean ready=hooks.ready()&&!running;
        mode.setEnabled(ready);summary.setEnabled(ready);build.setEnabled(ready);transform.setEnabled(ready);
        materials.setEnabled(ready);selected.setEnabled(ready);delete.setEnabled(ready&&!selected.isChecked()&&mode.getSelectedItemPosition()!=1);
        start.setEnabled(ready);cancel.setEnabled(running);
    }
    private int groups(){return(summary.isChecked()?1:0)|(build.isChecked()?2:0)|(transform.isChecked()?4:0)|(materials.isChecked()?8:0)|(delete.isChecked()&&!selected.isChecked()&&mode.getSelectedItemPosition()!=1?16:0);}
    private void confirm(){
        if(closed||running||!hooks.ready())return;
        Settings settings=hooks.settings();int groups=groups(),modeId=mode.getSelectedItemPosition();boolean selection=selected.isChecked();
        if(settings==null||settings.goal.trim().isEmpty()||utf8(settings.goal).length>16384||groups==0){hooks.result(t(R.string.remote_invalid),null);return;}
        String scope=(groups&1)!=0?t(R.string.remote_summary)+"\n":"";
        if((groups&2)!=0)scope+=t(R.string.remote_create)+"\n";
        if((groups&4)!=0)scope+=t(R.string.remote_transform)+"\n";
        if((groups&8)!=0)scope+=t(R.string.remote_materials)+"\n";
        if((groups&16)!=0)scope+=t(R.string.remote_delete)+"\n";
        if(selection)scope+=t(R.string.remote_selected)+"\n";
        String chosenMode=mode.getSelectedItem().toString();
        new AlertDialog.Builder(activity).setTitle(R.string.remote_confirm)
            .setMessage(t(R.string.remote_disclosure,settings.destination,settings.model,chosenMode,scope))
            .setNegativeButton(android.R.string.cancel,null)
            .setPositiveButton(R.string.remote_run,(dialog,w)->launch(settings,modeId,groups,selection)).show();
    }
    private void launch(Settings settings,int modeId,int groups,boolean selected){
        if(closed||running||!hooks.ready())return;
        running=true;broker=new Broker(activity);
        Broker thisBroker=broker;hooks.running(true);refreshEnabled();
        AtomicReference<String[]> result=new AtomicReference<>();
        boolean accepted=activity.runMobileAgent(editorHandle->{
            long run=0;
            try{
                run=MobileAgentNative.open(editorHandle,modeId,groups,selected,utf8(settings.model),utf8(settings.effort),utf8(settings.goal),thisBroker);
                if(run==0)throw new IllegalStateException();
                for(int turn=0;turn<8&&!thisBroker.cancelled();++turn){
                    byte[][] request=MobileAgentNative.next(run);
                    if(request==null)break;
                    if(request.length!=5)throw new IllegalStateException();
                    long ticket=Long.parseUnsignedLong(text(request[0]));
                    int tokens=Integer.parseInt(text(request[4]));
                    if(thisBroker.cancelled())break;
                    byte[][] response=hooks.request(request[1],request[2],request[3],tokens,thisBroker::cancelled);
                    if(thisBroker.cancelled())break;
                    if(response==null||response.length!=2||response[1]==null||response[1].length>64*1024)throw new IllegalStateException();
                    if(!MobileAgentNative.accept(run,ticket,"ok".equals(text(response[0])),response[1]))break;
                }
                if(thisBroker.cancelled())MobileAgentNative.cancel(run);
                result.set(info(run,thisBroker.cancelled()));
            }catch(Exception|LinkageError failure){
                if(run!=0){
                    try{MobileAgentNative.cancel(run);result.set(info(run,thisBroker.cancelled()));}
                    catch(Exception|LinkageError ignored){}
                }
                if(result.get()==null)result.set(new String[]{t(R.string.remote_failed),""});
            }finally{if(run!=0)MobileAgentNative.close(run);}
        },()->{
            thisBroker.cancel();running=false;broker=null;
            if(closed)return;
            hooks.running(false);String[] done=result.get();
            if(done==null)hooks.result(t(R.string.remote_failed),null);else hooks.result(done[0],done[1]);
            refreshEnabled();
        });
        if(!accepted){
            thisBroker.cancel();running=false;broker=null;hooks.running(false);hooks.result(t(R.string.remote_failed),null);refreshEnabled();
        }
    }
    private String[] info(long run,boolean cancelled){
        byte[][] rows=MobileAgentNative.info(run);
        if(rows==null||rows.length!=7)throw new IllegalStateException();
        String status=t(R.string.remote_result_counts,text(rows[2]),text(rows[3]),text(rows[4]),text(rows[5]));
        String result=text(rows[1]);
        if(cancelled)result=t(R.string.remote_cancelled)+"\n"+result;
        // Status/audit are local registry records; final model answer is
        // separately labeled untrusted, never rendered as an executable link.
        String audit=t(R.string.remote_audit)+"\n"+text(rows[6]);
        if(!result.isEmpty())audit+="\n"+t(R.string.remote_model_message)+"\n"+result;
        return new String[]{status,audit};
    }
    private void cancel(){
        if(broker!=null)broker.cancel();hooks.cancelNetwork();
    }
    void close(){closed=true;cancel();}
    private static final class Broker implements MobileAgentNative.Approval {
        private final MainActivity activity;
        private final AtomicBoolean stopped=new AtomicBoolean();
        private final AtomicReference<Pending> pending=new AtomicReference<>();
        private static final class Pending {
            final CountDownLatch latch=new CountDownLatch(1);
            final AtomicBoolean approved=new AtomicBoolean();
            AlertDialog dialog; // UI-only
        }
        Broker(MainActivity a){activity=a;}
        @Override public boolean cancelled(){return stopped.get();}
        @Override public boolean approve(byte[] tool,byte[] arguments,int risk){
            if(cancelled())return false;
            Pending request=new Pending();
            if(!pending.compareAndSet(null,request))return false;
            activity.runOnUiThread(()->{
                if(cancelled()||pending.get()!=request||activity.isFinishing()||activity.isDestroyed()){request.latch.countDown();return;}
                String label=activity.getString(risk==2?R.string.remote_risk_destructive:R.string.remote_risk_edit);
                request.dialog=new AlertDialog.Builder(activity).setTitle(R.string.remote_approve_title)
                    .setMessage(label+"\n"+text(tool)+"\n"+text(arguments))
                    .setNegativeButton(R.string.remote_deny,(d,w)->request.latch.countDown())
                    .setPositiveButton(R.string.remote_approve,(d,w)->{if(!cancelled())request.approved.set(true);request.latch.countDown();})
                    .create();
                request.dialog.setOnDismissListener(d->request.latch.countDown());request.dialog.show();
            });
            boolean signalled=false;
            try{signalled=request.latch.await(60,TimeUnit.SECONDS);}
            catch(InterruptedException e){Thread.currentThread().interrupt();}
            finally{
                pending.compareAndSet(request,null);
                activity.runOnUiThread(()->{if(request.dialog!=null&&request.dialog.isShowing())request.dialog.dismiss();});
            }
            return signalled&&request.approved.get()&&!cancelled();
        }
        void cancel(){
            stopped.set(true);Pending p=pending.get();
            if(p!=null){p.latch.countDown();activity.runOnUiThread(()->{if(p.dialog!=null&&p.dialog.isShowing())p.dialog.dismiss();});}
        }
    }
}
