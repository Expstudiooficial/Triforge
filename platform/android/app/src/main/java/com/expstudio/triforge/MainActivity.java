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
    private final ArrayList<View> controls=new ArrayList<>();
    private long handle; // exclusively on worker
    private boolean busy=true, destroyed=false,rebuilding=false;
    private int quality=1;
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
    @Override public void onCreate(Bundle state){
        super.onCreate(state);buildUi();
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
        TextView title=label("TriForge  /  Editor",23,TEXT);title.setTypeface(null,android.graphics.Typeface.BOLD);
        header.addView(title);
        details=label("Exp_studio · Mobile workspace",12,MUTED);header.addView(details);
        root.addView(header);
        ScrollView scroll=new ScrollView(this);scroll.setFillViewport(true);LinearLayout body=column();body.setPadding(dp(12),dp(8),dp(12),dp(16));
        scroll.addView(body);root.addView(scroll,new LinearLayout.LayoutParams(-1,0,1));
        heading(body,"Viewport");
        preview=new PreviewView(this);
        margin(body,preview,previewHeight(),0);
        qualityChoice=new Spinner(this);qualityChoice.setAdapter(adapter(new String[]{"Draft · 320 × 240","Balanced · 640 × 480","High · 960 × 720","Ultra · 800 × 600 / SSAA"}));qualityChoice.setSelection(quality);
        qualityChoice.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener(){
            @Override public void onNothingSelected(AdapterView<?> p){}
            @Override public void onItemSelected(AdapterView<?> p,View v,int pos,long id){
                if(!rebuilding&&!busy&&pos!=quality){quality=pos;request(h->{});}
            }
        });
        controls.add(qualityChoice);margin(body,qualityChoice,-2,2);
        body.addView(label("Tap to select · drag to orbit · pinch to zoom",12,MUTED));
        status=label("Opening native editor…",13,TEXT);status.setPadding(0,dp(8),0,dp(8));
        margin(body,status,-2,0);
        heading(body,"Scene");
        hierarchy=new Spinner(this);hierarchy.setAdapter(adapter(new String[]{"Loading…"}));controls.add(hierarchy);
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
        toolbar(body,button("+ Cube",()->request(h->NativeSession.create(h,0))),
                button("+ Sphere",()->request(h->NativeSession.create(h,1))),
                button("+ Plane",()->request(h->NativeSession.create(h,2))),
                button("+ Light",()->request(h->NativeSession.create(h,3))),
                button("+ Empty",()->request(h->NativeSession.create(h,4))));
        toolbar(body,button("Duplicate",()->request(h->NativeSession.duplicate(h))),
                button("Delete",()->confirm("Delete selected subtree?","You can undo this edit.",()->request(h->NativeSession.remove(h)))),
                button("Undo",()->request(h->NativeSession.undo(h))),
                button("Redo",()->request(h->NativeSession.redo(h))));
        heading(body,"Inspector");
        name=field("Entity name");
        LinearLayout nameRow=row();nameRow.addView(name,new LinearLayout.LayoutParams(0,-2,1));
        nameRow.addView(button("Rename",()->{String n=name.getText().toString();request(h->NativeSession.rename(h,utf8(n)));}));
        body.addView(nameRow);
        for(int group=0;group<3;++group){
            final String[] titles={"Position (m)","Rotation (°)","Scale"};body.addView(label(titles[group],13,MUTED));
            LinearLayout axisRow=row();String[] axis={"X","Y","Z"};
            for(int i=0;i<3;i++){
                EditText e=field(axis[i]);e.setInputType(InputType.TYPE_CLASS_NUMBER|InputType.TYPE_NUMBER_FLAG_SIGNED|InputType.TYPE_NUMBER_FLAG_DECIMAL);
                channels[group*3+i]=e;axisRow.addView(e,new LinearLayout.LayoutParams(0,-2,1));
            }
            body.addView(axisRow);
        }
        toolbar(body,button("Apply transform",()->{
            double[] data=new double[9];
            try{for(int i=0;i<9;++i){data[i]=Double.parseDouble(channels[i].getText().toString().trim());if(!Double.isFinite(data[i]))throw new NumberFormatException();}}
            catch(NumberFormatException e){status.setText("Enter nine finite numbers.");return;}
            request(h->NativeSession.applyTransform(h,data));
        }));
        heading(body,"Project");
        body.addView(label("Changes are saved to the app's private working scene after each edit. Export copies before switching projects.",12,MUTED));
        toolbar(body,button("Save",()->request(h->NativeSession.save(h))),
                button("Open file",()->confirm("Replace working scene?","Export the current project first if you need to keep it.",this::chooseImport)),
                button("Export",this::chooseExport));
        toolbar(body,button("Neon studio",()->confirm("New Neon Studio?","This replaces the current working scene. Export it first to keep it.",()->request(h->NativeSession.preset(h,0)))),
                button("Material studio",()->confirm("New Material Studio?","This replaces the current working scene. Export it first to keep it.",()->request(h->NativeSession.preset(h,1)))));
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
        new AlertDialog.Builder(this).setTitle(title).setMessage(message).setNegativeButton("Cancel",null)
                .setPositiveButton("Continue",(d,w)->action.run()).show();
    }
    private void setBusy(boolean yes){
        busy=yes;
        for(View control:controls)control.setEnabled(!yes);
        if(preview!=null)preview.setEnabled(!yes);
        if(!yes){boolean chosen=visibleSelection!=0;name.setEnabled(chosen);for(EditText field:channels)field.setEnabled(chosen);}
    }
    private void request(Action action){if(!busy&&!destroyed)start(action,null);}
    private void start(Action action,byte[] initPath){
        setBusy(true);status.setText("Working…");
        final int q=quality;
        worker.execute(()->{
            Update result=null;String error=null;
            try{
                if(initPath!=null)handle=NativeSession.open(initPath);
                if(handle==0)throw new IllegalStateException("Native editor unavailable");
                action.perform(handle);
                result=capture(q);
            }catch(Exception|LinkageError e){error=e.getMessage()==null?"Editor operation failed":e.getMessage();}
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
        if(names.length!=u.ids.length)throw new IllegalStateException("Invalid entity snapshot");
        u.names=new String[names.length+1];u.names[0]="(No selection)";
        for(int i=0;i<names.length;++i)u.names[i+1]=text(names[i]);
        u.selected=NativeSession.selection(handle);u.transform=NativeSession.transform(handle);
        u.status=text(NativeSession.status(handle));return u;
    }
    private void showUpdate(Update u){
        rebuilding=true;
        try{
            displayedIds=u.ids;visibleSelection=u.selected;hierarchy.setAdapter(adapter(u.names));
            int selection=0;for(int i=0;i<u.ids.length;i++)if(u.ids[i]==u.selected){selection=i+1;break;}
            hierarchy.setSelection(selection);qualityChoice.setSelection(quality);
            name.setText(selection==0?"":u.names[selection].trim());
            for(int i=0;i<channels.length;++i)channels[i].setText(u.transform==null?"":Double.toString(u.transform[i]));
            status.setText(u.status);preview.setFrame(u.frame,u.revision);
            details.setText(String.format(Locale.ROOT,"Exp_studio · %d entities · CPU %.1f ms%s",u.ids.length,u.elapsed,u.scale>1?" · "+u.scale+"× SSAA":""));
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
                if(in==null)throw new IllegalStateException("Cannot open selected file");
                ByteArrayOutputStream out=new ByteArrayOutputStream();byte[] buffer=new byte[8192];int n;
                while((n=in.read(buffer))!=-1){if(out.size()+n>MAX_FILE)throw new IllegalStateException("Project exceeds 4 MiB limit");out.write(buffer,0,n);}
                NativeSession.importProject(h,out.toByteArray());
            }
        });
        if(code==EXPORT)request(h->{
            byte[] dataBytes=NativeSession.exportProject(h);if(dataBytes==null)throw new IllegalStateException("Cannot serialize project");
            try(OutputStream out=getContentResolver().openOutputStream(uri,"wt")){
                if(out==null)throw new IllegalStateException("Cannot write selected file");out.write(dataBytes);
            }
            runOnUiThread(()->{if(!destroyed)android.widget.Toast.makeText(this,"Project exported",android.widget.Toast.LENGTH_SHORT).show();});
        });
    }
    @Override protected void onDestroy(){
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
            super(context);setBackgroundColor(0xff080a0b);setFocusable(true);setContentDescription("TriForge rendered scene");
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
            if(frame==null){paint.setColor(MUTED);paint.setTextSize(dp(14));canvas.drawText("No rendered frame",dp(12),dp(24),paint);return;}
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
