package com.expstudio.triforge;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.Context;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.WindowInsets;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.EditText;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Spinner;
import android.widget.TextView;
import android.text.InputType;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** App shell; all document operations and rendering run on one worker. */
public final class MainActivity extends Activity {
    private static final int IMPORT=101, EXPORT=102, MAX_FILE=4*1024*1024;
    private static final int BG=0xff151719,PANEL=0xff25292d,TEXT=0xffe6edf2,MUTED=0xff99a8b2,ACCENT=0xff62c6e9;
    private final ExecutorService worker=Executors.newSingleThreadExecutor();
    private AgentPanel agentPanel;
    private final ArrayList<View> controls=new ArrayList<>();
    private long handle; // exclusively on worker
    private boolean busy=true, destroyed=false,rebuilding=false;
    private int quality=1;
    private static final String[] LANGUAGES={"en","sk","cs"};
    private String currentLanguage="en";
    private long visibleSelection;
    private long[] displayedIds=new long[0];
    private TextView status, details;
    private EditText name;
    private final EditText[] channels=new EditText[9];
    private Spinner hierarchy,qualityChoice;
    private PreviewView preview;

    private interface Action { void perform(long h) throws Exception; }
    private static final class Update {
        long[] ids; String[] names; long selected, revision; double[] transform;
        Bitmap frame; double elapsed; int scale; String status;
    }
    private int dp(float n){ return Math.round(n*getResources().getDisplayMetrics().density); }
    private static byte[] utf8(String s){ return s.getBytes(StandardCharsets.UTF_8); }
    private static String text(byte[] b){ return b==null?"":new String(b,StandardCharsets.UTF_8); }
    private TextView label(String value,int sp,int color){
        TextView t=new TextView(this);t.setText(value);t.setTextSize(sp);t.setTextColor(color);return t;
    }
    private LinearLayout column(){ LinearLayout l=new LinearLayout(this);l.setOrientation(LinearLayout.VERTICAL);return l; }
    private LinearLayout row(){ LinearLayout l=new LinearLayout(this);l.setOrientation(LinearLayout.HORIZONTAL);l.setGravity(Gravity.CENTER_VERTICAL);return l; }
    private void margin(LinearLayout l, View v, int height, int marginTop){
        LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-1,height);lp.topMargin=dp(marginTop);l.addView(v,lp);
    }
    private Button button(String title,Runnable invoke){
        Button b=new Button(this);b.setAllCaps(false);b.setText(title);b.setTextSize(13);b.setMinHeight(dp(44));b.setTextColor(TEXT);b.setOnClickListener(v->invoke.run());controls.add(b);return b;
    }
    private void toolbar(LinearLayout parent,Button...buttons){
        HorizontalScrollView sc=new HorizontalScrollView(this);sc.setHorizontalScrollBarEnabled(false);
        LinearLayout r=row();for(Button b:buttons)r.addView(b,new LinearLayout.LayoutParams(-2,-2));
        sc.addView(r);margin(parent,sc,-2,3);
    }
    private void heading(LinearLayout l,String text){TextView t=label(text,16,ACCENT);t.setPadding(0,dp(9),0,dp(4));l.addView(t);}
    private EditText field(String hint){
        EditText e=new EditText(this);e.setSingleLine(true);e.setTextColor(TEXT);e.setTextSize(14);e.setHintTextColor(MUTED);e.setHint(hint);e.setSelectAllOnFocus(true);controls.add(e);return e;
    }
    private ArrayAdapter<String> adapter(String[] values){
        ArrayAdapter<String> a=new ArrayAdapter<>(this,android.R.layout.simple_spinner_item,values);
        a.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);return a;
    }
    @Override protected void attachBaseContext(Context base){
        String code=base.getSharedPreferences("editor_settings",MODE_PRIVATE).getString("language","en");
        if(!code.equals("sk")&&!code.equals("cs"))code="en";
        currentLanguage=code;
        Configuration localized=new Configuration(base.getResources().getConfiguration());
        localized.setLocale(Locale.forLanguageTag(code));
        super.attachBaseContext(base.createConfigurationContext(localized));
    }
    @Override public void onCreate(Bundle state){
        super.onCreate(state);quality=Math.max(0,Math.min(3,getSharedPreferences("editor_settings",MODE_PRIVATE).getInt("quality",1)));buildUi();
        File file=new File(getFilesDir(),"working.tfproj");
        final byte[] initialPath=utf8(file.getAbsolutePath());
        start(h->{},initialPath);
    }
    private void buildUi(){
        LinearLayout root=column(); root.setBackgroundColor(BG);
        root.setOnApplyWindowInsetsListener((view,insets)->{
            int left,top,right,bottom;
            if(Build.VERSION.SDK_INT>=30){
                android.graphics.Insets a=insets.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout());
                left=a.left;top=a.top;right=a.right;bottom=a.bottom;
            }else{
                left=insets.getSystemWindowInsetLeft();top=insets.getSystemWindowInsetTop();
                right=insets.getSystemWindowInsetRight();bottom=insets.getSystemWindowInsetBottom();
            }
            root.setPadding(left,top,right,bottom);return insets;
        });
        LinearLayout header=column();header.setPadding(dp(16),dp(10),dp(16),dp(8));header.setBackgroundColor(PANEL);
        TextView title=label(getString(R.string.editor_title),23,TEXT);title.setTypeface(null,android.graphics.Typeface.BOLD);
        header.addView(title);
        details=label(getString(R.string.mobile_workspace),12,MUTED);header.addView(details);
        LinearLayout languageRow=row();languageRow.addView(label(getString(R.string.language),12,MUTED));
        Spinner languageChoice=new Spinner(this);
        languageChoice.setAdapter(adapter(new String[]{"English","Slovenčina","Čeština"}));
        int languageIndex=currentLanguage.equals("sk")?1:currentLanguage.equals("cs")?2:0;
        languageChoice.setSelection(languageIndex);controls.add(languageChoice);
        languageChoice.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener(){
            @Override public void onNothingSelected(AdapterView<?> p){}
            @Override public void onItemSelected(AdapterView<?> p,View v,int pos,long id){
                if(!busy&&!destroyed&&pos>=0&&pos<LANGUAGES.length&&!currentLanguage.equals(LANGUAGES[pos])){
                    getSharedPreferences("editor_settings",MODE_PRIVATE).edit().putString("language",LANGUAGES[pos]).apply();
                    recreate();
                }
            }
        });
        languageRow.addView(languageChoice,new LinearLayout.LayoutParams(0,-2,1));header.addView(languageRow);
        toolbar(header,button(getString(R.string.agent_open),()->{
            if(agentPanel!=null)agentPanel.close();
            agentPanel=new AgentPanel(this);agentPanel.show();
        }));
        root.addView(header);
        ScrollView scroll=new ScrollView(this);scroll.setFillViewport(true);LinearLayout body=column();body.setPadding(dp(12),dp(8),dp(12),dp(16));
        scroll.addView(body);root.addView(scroll,new LinearLayout.LayoutParams(-1,0,1));
        heading(body,getString(R.string.viewport));
        preview=new PreviewView(this);
        margin(body,preview,previewHeight(),0);
        qualityChoice=new Spinner(this);qualityChoice.setAdapter(adapter(new String[]{getString(R.string.quality_draft),getString(R.string.quality_balanced),getString(R.string.quality_high),getString(R.string.quality_ultra)}));qualityChoice.setSelection(quality);
        qualityChoice.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener(){
            @Override public void onNothingSelected(AdapterView<?> p){}
            @Override public void onItemSelected(AdapterView<?> p,View v,int pos,long id){
                if(!rebuilding&&!busy&&pos!=quality){quality=pos;getSharedPreferences("editor_settings",MODE_PRIVATE).edit().putInt("quality",pos).apply();request(h->{});}
            }
        });
        controls.add(qualityChoice);margin(body,qualityChoice,-2,2);
        body.addView(label(getString(R.string.touch_help),12,MUTED));
        status=label(getString(R.string.opening_editor),13,TEXT);status.setPadding(0,dp(8),0,dp(8));
        margin(body,status,-2,0);
        heading(body,getString(R.string.scene));
        hierarchy=new Spinner(this);hierarchy.setAdapter(adapter(new String[]{getString(R.string.loading)}));controls.add(hierarchy);
        hierarchy.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener(){
            @Override public void onNothingSelected(AdapterView<?> p){}
            @Override public void onItemSelected(AdapterView<?> p,View v,int pos,long id){
                if(!rebuilding&&!busy&&pos>=0&&pos<=displayedIds.length){
                    long selected=pos==0?0:displayedIds[pos-1];
                    if(selected!=visibleSelection)request(h->NativeSession.select(h,selected));
                }
            }
        });
        margin(body,hierarchy,-2,0);
        toolbar(body,button(getString(R.string.add_cube),()->request(h->NativeSession.create(h,0))),
                button(getString(R.string.add_sphere),()->request(h->NativeSession.create(h,1))),
                button(getString(R.string.add_plane),()->request(h->NativeSession.create(h,2))),
                button(getString(R.string.add_light),()->request(h->NativeSession.create(h,3))),
                button(getString(R.string.add_empty),()->request(h->NativeSession.create(h,4))));
        toolbar(body,button(getString(R.string.duplicate),()->request(h->NativeSession.duplicate(h))),
                button(getString(R.string.delete),()->confirm(getString(R.string.delete_question),getString(R.string.undo_help),()->request(h->NativeSession.remove(h)))),
                button(getString(R.string.undo),()->request(h->NativeSession.undo(h))),
                button(getString(R.string.redo),()->request(h->NativeSession.redo(h))));
        heading(body,getString(R.string.inspector));
        name=field(getString(R.string.entity_name));
        LinearLayout nameRow=row();nameRow.addView(name,new LinearLayout.LayoutParams(0,-2,1));
        nameRow.addView(button(getString(R.string.rename),()->{String n=name.getText().toString();request(h->NativeSession.rename(h,utf8(n)));}));
        body.addView(nameRow);
        for(int group=0;group<3;++group){
            final String[] titles={getString(R.string.position),getString(R.string.rotation),getString(R.string.scale)};body.addView(label(titles[group],13,MUTED));
            LinearLayout axisRow=row();String[] axis={"X","Y","Z"};
            for(int i=0;i<3;i++){
                EditText e=field(axis[i]);e.setInputType(InputType.TYPE_CLASS_NUMBER|InputType.TYPE_NUMBER_FLAG_SIGNED|InputType.TYPE_NUMBER_FLAG_DECIMAL);
                channels[group*3+i]=e;axisRow.addView(e,new LinearLayout.LayoutParams(0,-2,1));
            }
            body.addView(axisRow);
        }
        toolbar(body,button(getString(R.string.apply_transform),()->{
            double[] data=new double[9];
            try{for(int i=0;i<9;++i){data[i]=Double.parseDouble(channels[i].getText().toString().trim().replace(',','.'));if(!Double.isFinite(data[i]))throw new NumberFormatException();}}
            catch(NumberFormatException e){status.setText(getString(R.string.numeric_error));return;}
            request(h->NativeSession.applyTransform(h,data));
        }));
        heading(body,getString(R.string.project));
        body.addView(label(getString(R.string.autosave_help),12,MUTED));
        toolbar(body,button(getString(R.string.save),()->request(h->NativeSession.save(h))),
                button(getString(R.string.open_file),()->confirm(getString(R.string.replace_question),getString(R.string.export_first),this::chooseImport)),
                button(getString(R.string.export),this::chooseExport));
        toolbar(body,button(getString(R.string.neon_studio),()->confirm(getString(R.string.neon_question),getString(R.string.replace_working),()->request(h->NativeSession.preset(h,0)))),
                button(getString(R.string.material_studio),()->confirm(getString(R.string.material_question),getString(R.string.replace_working),()->request(h->NativeSession.preset(h,1)))));
        setContentView(root);root.requestApplyInsets();setBusy(true);
    }
    private int previewHeight(){
        int width=getResources().getDisplayMetrics().widthPixels;
        return Math.min(dp(380),Math.max(dp(220),(width-dp(24))*3/4));
    }
    @Override public void onConfigurationChanged(Configuration c){
        super.onConfigurationChanged(c);
        if(preview!=null){android.view.ViewGroup.LayoutParams lp=preview.getLayoutParams();lp.height=previewHeight();preview.setLayoutParams(lp);}
    }
    private void confirm(String title,String message,Runnable action){
        if(busy||destroyed)return;
        new AlertDialog.Builder(this).setTitle(title).setMessage(message).setNegativeButton(getString(R.string.cancel),null)
                .setPositiveButton(getString(R.string.continue_action),(d,w)->action.run()).show();
    }
    private void setBusy(boolean yes){
        busy=yes;
        for(View control:controls)control.setEnabled(!yes);
        if(preview!=null)preview.setEnabled(!yes);
        if(!yes){boolean chosen=visibleSelection!=0;name.setEnabled(chosen);for(EditText field:channels)field.setEnabled(chosen);}
    }
    interface MobileAgentTask { void run(long editorHandle) throws Exception; }
    boolean runMobileAgent(MobileAgentTask task,Runnable complete){
        if(busy||destroyed)return false;
        setBusy(true);status.setText(R.string.remote_working);final int q=quality;
        try{worker.execute(()->{
            Update result=null;String error=null;
            try{
                if(handle==0)throw new IllegalStateException();
                task.run(handle);result=capture(q);
            }catch(Exception|LinkageError failure){error=getString(R.string.remote_failed);}
            final Update update=result;final String failure=error;
            runOnUiThread(()->{
                if(destroyed){if(update!=null&&update.frame!=null)update.frame.recycle();return;}
                if(update!=null)showUpdate(update);else{status.setText(failure);preview.setFrame(null,0);}
                setBusy(false);complete.run();
            });
        });return true;}catch(RuntimeException failure){setBusy(false);return false;}
    }
    private void request(Action action){if(!busy&&!destroyed)start(action,null);}
    private void start(Action action,byte[] initPath){
        setBusy(true);status.setText(getString(R.string.working));
        final int q=quality;
        worker.execute(()->{
            Update result=null;String error=null;
            try{
                if(initPath!=null)handle=NativeSession.open(initPath);
                if(handle==0)throw new IllegalStateException(getString(R.string.native_unavailable));
                action.perform(handle);
                result=capture(q);
            }catch(Exception|LinkageError e){error=e.getMessage()==null?getString(R.string.operation_failed):e.getMessage();}
            final Update update=result;final String failure=error;
            runOnUiThread(()->{
                if(destroyed){if(update!=null&&update.frame!=null)update.frame.recycle();return;}
                if(update!=null)showUpdate(update);else{status.setText(failure);preview.setFrame(null,0);}
                setBusy(false);
            });
        });
    }
    private Update capture(int quality){
        Update u=new Update();
        int w=quality==0?320:quality==1?640:quality==2?960:800,h=w*3/4;
        int[] pixels=NativeSession.render(handle,w,h,quality);
        if(pixels!=null){
            int[] size=NativeSession.frameSize(handle);
            if(size!=null&&size.length==2&&size[0]>0&&size[1]>0&&pixels.length==size[0]*size[1]){
                u.frame=Bitmap.createBitmap(pixels,size[0],size[1],Bitmap.Config.ARGB_8888);
                u.revision=NativeSession.frameRevision(handle);u.elapsed=NativeSession.renderMilliseconds(handle);u.scale=NativeSession.renderScale(handle);
            }
        }
        u.ids=NativeSession.ids(handle);byte[][] names=NativeSession.names(handle);
        if(names.length!=u.ids.length)throw new IllegalStateException(getString(R.string.invalid_snapshot));
        u.names=new String[names.length+1];u.names[0]=getString(R.string.no_selection);
        for(int i=0;i<names.length;++i)u.names[i+1]=text(names[i]);
        u.selected=NativeSession.selection(handle);u.transform=NativeSession.transform(handle);
        u.status=text(NativeSession.status(handle));return u;
    }
    private String translateStatus(String raw){
        if(raw==null||raw.isEmpty()||currentLanguage.equals("en"))return raw;
        if(raw.endsWith(" · Saved"))return translateStatus(raw.substring(0,raw.length()-8))+" · "+getString(R.string.saved);
        if(raw.startsWith("Autosave failed:"))return getString(R.string.autosave_failed)+raw.substring(16);
        if(raw.startsWith("Import rejected:"))return getString(R.string.import_rejected)+raw.substring(16);
        if(raw.startsWith("Preview unavailable:"))return getString(R.string.preview_unavailable)+raw.substring(20);
        if(raw.startsWith("Ultra unavailable:"))return getString(R.string.ultra_unavailable)+raw.substring(18);
        switch(raw){
            case "Saved":return getString(R.string.saved);
            case "Restored working scene":return getString(R.string.restored);
            case "Cannot inspect saved project; autosave disabled":return getString(R.string.cannot_inspect);
            case "Saved project unreadable; original preserved. Import or choose a new project to recover.":return getString(R.string.saved_unreadable);
            case "Original saved project preserved; import or choose a new project first.":return getString(R.string.original_preserved);
            case "Working scene saved":return getString(R.string.working_saved);
            case "Selection not found":return getString(R.string.selection_missing);
            case "Selected entity":return getString(R.string.selected_entity);
            case "Selection cleared":return getString(R.string.selection_cleared);
            case "Preview changed; tap again":return getString(R.string.preview_changed);
            case "Invalid orbit":return getString(R.string.orbit_invalid);
            case "Orbit camera":return getString(R.string.orbit_camera);
            case "Invalid zoom":return getString(R.string.zoom_invalid);
            case "Zoom camera":return getString(R.string.zoom_camera);
            case "Mobile project entity limit reached":return getString(R.string.entity_limit);
            case "Unknown primitive":return getString(R.string.unknown_primitive);
            case "Create failed":return getString(R.string.create_failed);
            case "No entity to delete":return getString(R.string.no_delete);
            case "Deleted entity subtree":return getString(R.string.deleted_subtree);
            case "No entity to duplicate":return getString(R.string.no_duplicate);
            case "Duplicate failed":return getString(R.string.duplicate_failed);
            case "Duplicated subtree":return getString(R.string.duplicated_subtree);
            case "Nothing to undo":return getString(R.string.nothing_undo);
            case "Nothing to redo":return getString(R.string.nothing_redo);
            case "Invalid transform or no selection":return getString(R.string.invalid_transform);
            case "Transform applied":return getString(R.string.transform_applied);
            case "Invalid name or no selection":return getString(R.string.invalid_name);
            case "Renamed entity":return getString(R.string.renamed);
            case "Cannot quarantine unreadable project":return getString(R.string.quarantine_error);
            case "Could not preserve original project":return getString(R.string.preserve_error);
            case "No recovery name available":return getString(R.string.recovery_name);
            case "Unknown scene preset":return getString(R.string.unknown_preset);
            case "New working scene":return getString(R.string.new_working);
            case "Imported project":return getString(R.string.imported);
            case "Project exceeds 4 MiB limit or is empty":return getString(R.string.file_empty_large);
            case "Project serialization failed":return getString(R.string.serialization_failed);
            case "Invalid mobile viewport settings":return getString(R.string.invalid_viewport);
            case "No usable preview camera":return getString(R.string.no_camera);
            case "Created Cube":return getString(R.string.created_cube);
            case "Created Sphere":return getString(R.string.created_sphere);
            case "Created Plane":return getString(R.string.created_plane);
            case "Created Point light":return getString(R.string.created_light);
            case "Created Empty":return getString(R.string.created_empty);
            case "Undo":return getString(R.string.undo);
            case "Redo":return getString(R.string.redo);
            default:return raw;
        }
    }
    private void showUpdate(Update u){
        rebuilding=true;
        try{
            displayedIds=u.ids;visibleSelection=u.selected;hierarchy.setAdapter(adapter(u.names));
            int selection=0;for(int i=0;i<u.ids.length;i++)if(u.ids[i]==u.selected){selection=i+1;break;}
            hierarchy.setSelection(selection);qualityChoice.setSelection(quality);
            name.setText(selection==0?"":u.names[selection].trim());
            for(int i=0;i<channels.length;++i)channels[i].setText(u.transform==null?"":Double.toString(u.transform[i]));
            status.setText(translateStatus(u.status));preview.setFrame(u.frame,u.revision);
            details.setText(getString(R.string.frame_stats,u.ids.length,u.elapsed,u.scale>1?" · "+u.scale+"× SSAA":""));
        } finally {rebuilding=false;}
    }
    private void chooseImport(){
        Intent i=new Intent(Intent.ACTION_OPEN_DOCUMENT);i.setType("*/*");i.addCategory(Intent.CATEGORY_OPENABLE);
        startActivityForResult(i,IMPORT);
    }
    private void chooseExport(){
        if(busy||destroyed)return;
        Intent i=new Intent(Intent.ACTION_CREATE_DOCUMENT);i.setType("application/octet-stream");i.addCategory(Intent.CATEGORY_OPENABLE);
        i.putExtra(Intent.EXTRA_TITLE,"triforge-scene.tfproj");startActivityForResult(i,EXPORT);
    }
    @Override protected void onActivityResult(int code,int result,Intent data){
        super.onActivityResult(code,result,data);
        if(result!=RESULT_OK||data==null||data.getData()==null||busy||destroyed)return;
        final Uri uri=data.getData();
        if(code==IMPORT)request(h->{
            try(InputStream in=getContentResolver().openInputStream(uri)){
                if(in==null)throw new IllegalStateException(getString(R.string.cannot_open));
                ByteArrayOutputStream out=new ByteArrayOutputStream();byte[] buffer=new byte[8192];int n;
                while((n=in.read(buffer))!=-1){if(out.size()+n>MAX_FILE)throw new IllegalStateException(getString(R.string.file_limit));out.write(buffer,0,n);}
                NativeSession.importProject(h,out.toByteArray());
            }
        });
        if(code==EXPORT)request(h->{
            byte[] dataBytes=NativeSession.exportProject(h);if(dataBytes==null)throw new IllegalStateException(getString(R.string.cannot_serialize));
            try(OutputStream out=getContentResolver().openOutputStream(uri,"wt")){
                if(out==null)throw new IllegalStateException(getString(R.string.cannot_write));out.write(dataBytes);
            }
            runOnUiThread(()->{if(!destroyed)android.widget.Toast.makeText(this,getString(R.string.project_exported),android.widget.Toast.LENGTH_SHORT).show();});
        });
    }
    @Override protected void onDestroy(){
        if(agentPanel!=null){agentPanel.close();agentPanel=null;}
        destroyed=true;
        if(preview!=null)preview.setFrame(null,0);
        worker.execute(()->{if(handle!=0){NativeSession.close(handle);handle=0;}});
        worker.shutdown();super.onDestroy();
    }
    private final class PreviewView extends View {
        private Bitmap frame;
        private long revision;
        private final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG|Paint.FILTER_BITMAP_FLAG);
        private final RectF dest=new RectF();
        private final int slop;
        private final ScaleGestureDetector scale;
        private float startX,startY;
        private boolean pinched;
        private double wheel;
        PreviewView(Context context){
            super(context);setBackgroundColor(0xff080a0b);setFocusable(true);setContentDescription(getString(R.string.rendered_scene));
            slop=ViewConfiguration.get(context).getScaledTouchSlop();
            scale=new ScaleGestureDetector(context,new ScaleGestureDetector.SimpleOnScaleGestureListener(){
                @Override public boolean onScale(ScaleGestureDetector d){
                    pinched=true;double factor=d.getScaleFactor();
                    if(factor>0&&Double.isFinite(factor))wheel+=Math.log(factor)/.18;
                    return true;
                }
            });
        }
        void setFrame(Bitmap f,long rev){Bitmap old=frame;frame=f;revision=rev;if(old!=null&&old!=f)old.recycle();invalidate();}
        @Override public void onDraw(Canvas canvas){
            super.onDraw(canvas);
            if(frame==null){paint.setColor(MUTED);paint.setTextSize(dp(14));canvas.drawText(getString(R.string.no_frame),dp(12),dp(24),paint);return;}
            float factor=Math.min((float)getWidth()/frame.getWidth(),(float)getHeight()/frame.getHeight());
            float w=frame.getWidth()*factor,h=frame.getHeight()*factor;
            dest.set((getWidth()-w)/2,(getHeight()-h)/2,(getWidth()+w)/2,(getHeight()+h)/2);
            canvas.drawBitmap(frame,null,dest,paint);
        }
        @Override public boolean onTouchEvent(MotionEvent e){
            if(!isEnabled()||frame==null)return false;
            int action=e.getActionMasked();
            if(action==MotionEvent.ACTION_DOWN){
                getParent().requestDisallowInterceptTouchEvent(true);startX=e.getX();startY=e.getY();pinched=false;wheel=0;
            }
            if(e.getPointerCount()>1)pinched=true;
            scale.onTouchEvent(e);
            if(action==MotionEvent.ACTION_CANCEL){getParent().requestDisallowInterceptTouchEvent(false);return true;}
            if(action==MotionEvent.ACTION_UP){
                getParent().requestDisallowInterceptTouchEvent(false);
                float dx=e.getX()-startX,dy=e.getY()-startY;
                if(pinched){if(Math.abs(wheel)>.01){final double delta=wheel;request(h->NativeSession.zoom(h,delta));}}
                else if(Math.hypot(dx,dy)>slop){
                    double density=getResources().getDisplayMetrics().density;request(h->NativeSession.orbit(h,dx/density,dy/density));
                }else if(dest.contains(e.getX(),e.getY())){
                    final double u=(e.getX()-dest.left)/dest.width(),v=(e.getY()-dest.top)/dest.height();final long r=revision;
                    performClick();request(h->NativeSession.pick(h,u,v,r));
                }
                return true;
            }
            return true;
        }
        @Override public boolean performClick(){super.performClick();return true;}
    }
}
