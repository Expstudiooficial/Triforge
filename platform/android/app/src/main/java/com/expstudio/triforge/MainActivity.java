package com.expstudio.triforge;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.Context;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.graphics.drawable.StateListDrawable;
import android.text.TextUtils;
import android.view.ViewGroup;
import android.view.inputmethod.InputMethodManager;
import android.widget.BaseAdapter;
import android.widget.FrameLayout;
import android.widget.ListView;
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
    private static final int BG=0xff0c0e11,PANEL=0xff15191e,FIELD=0xff101419,
        BORDER=0xff2b333c,TEXT=0xffeef3f6,MUTED=0xff9aa7b4,ACCENT=0xff66d5cb,
        ACTIVE=0xff21413e,RED=0xffe28a8e;
    private enum Page { HOME, EDITOR, PLUGINS, SETTINGS }
    private Page page=Page.HOME;
    private boolean sessionReady,needsFrame=true,showingInspector;
    private int editorFocus=0; // 0 split, 1 viewport, 2 panels
    private final GestureQueue gestures=new GestureQueue();
    private boolean gestureMode;
    private FrameLayout content;
    private LinearLayout editorSplit,viewportPane,toolsPane,scenePage,inspectorPage;
    private final View[] pages=new View[Page.values().length];
    private final Button[] navButtons=new Button[Page.values().length];
    private final ArrayList<View> selectionControls=new ArrayList<>();
    private Button sceneTab,inspectorTab,viewExpand,toolsExpand,projectButton,newProjectButton,pluginsButton,continueButton,aiButton;
    private LinearLayout homeProjects;
    private TextView headerSubtitle,homeStats,projectTitle,pluginState,projectState;
    private SceneAdapter sceneAdapter;
    private Runnable projectManagerAction,pluginManagerAction;
    private String projectId="",projectLabel;
    private ProjectManager projectManager; // worker-owned
    private ProjectSessionController projectController; // worker-owned
    private ProjectManager.Scan knownProjects; // immutable worker snapshot, UI-owned
    private boolean projectsReady;
    private MobilePluginPanel pluginPanel;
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
    private ListView hierarchy;
    private Spinner qualityChoice;
    private PreviewView preview;

    private interface Action { void perform(long h) throws Exception; }
    private static final class Update {
        long[] ids; String[] names; long selected, revision; double[] transform;
        Bitmap frame; boolean renderAttempted; double elapsed; int scale; String status,backend;
    }
    private int dp(float n){ return Math.round(n*getResources().getDisplayMetrics().density); }
    private static byte[] utf8(String s){ return s.getBytes(StandardCharsets.UTF_8); }
    private static String text(byte[] b){ return b==null?"":new String(b,StandardCharsets.UTF_8); }
    private TextView label(String value,int sp,int color){
        TextView t=new TextView(this);t.setText(value);t.setTextSize(sp);t.setTextColor(color);return t;
    }
    private LinearLayout column(){ LinearLayout l=new LinearLayout(this);l.setOrientation(LinearLayout.VERTICAL);return l; }
    private LinearLayout row(){ LinearLayout l=new LinearLayout(this);l.setOrientation(LinearLayout.HORIZONTAL);l.setGravity(Gravity.CENTER_VERTICAL);return l; }
    private GradientDrawable rounded(int fill,int outline,float radius){
        GradientDrawable d=new GradientDrawable();d.setColor(fill);d.setCornerRadius(dp(radius));if(outline!=0)d.setStroke(dp(1),outline);return d;
    }
    private void margin(LinearLayout l,View v,int height,int top){
        LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-1,height);lp.topMargin=dp(top);l.addView(v,lp);
    }
    private void paintButton(Button b,boolean selected,boolean primary,boolean danger){
        int fill=primary?ACCENT:selected?ACTIVE:FIELD;
        int line=primary?ACCENT:selected?ACCENT:BORDER;
        StateListDrawable shape=new StateListDrawable();
        shape.addState(new int[]{-android.R.attr.state_enabled},rounded(0xff171b20,BORDER,12));
        shape.addState(new int[]{},rounded(fill,line,12));
        b.setBackground(new RippleDrawable(ColorStateList.valueOf(0x3366d5cb),shape,null));
        int normal=primary?0xff092724:danger?RED:selected?ACCENT:TEXT;
        b.setTextColor(new ColorStateList(new int[][]{new int[]{-android.R.attr.state_enabled},new int[]{}},new int[]{0xff68737e,normal}));
    }
    private Button uiButton(String title,Runnable invoke,boolean tracked){
        Button b=new Button(this);b.setAllCaps(false);b.setText(title);b.setTextSize(13);b.setTypeface(Typeface.create("sans-serif-medium",Typeface.NORMAL));
        b.setMinHeight(dp(44));b.setMinimumHeight(dp(44));b.setMinWidth(0);b.setMinimumWidth(0);
        b.setPadding(dp(9),dp(8),dp(9),dp(8));b.setMaxLines(2);b.setGravity(Gravity.CENTER);
        b.setStateListAnimator(null);b.setElevation(0);b.setLetterSpacing(0);
        paintButton(b,false,false,false);b.setOnClickListener(v->invoke.run());if(tracked)controls.add(b);return b;
    }
    private Button button(String title,Runnable invoke){return uiButton(title,invoke,true);}
    private Button primary(String title,Runnable invoke){Button b=button(title,invoke);paintButton(b,false,true,false);return b;}
    private Button selectedAction(String title,Runnable invoke,boolean danger){
        Button b=button(title,invoke);selectionControls.add(b);paintButton(b,false,false,danger);return b;
    }
    private void buttons(LinearLayout parent, Button... items){
        LinearLayout r=row();
        for(int i=0;i<items.length;i++){
            LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(0,-2,1);if(i>0)lp.leftMargin=dp(8);r.addView(items[i],lp);
        }
        margin(parent,r,-2,8);
    }
    private void heading(LinearLayout l,String text){TextView t=label(text,16,TEXT);t.setTypeface(Typeface.DEFAULT,Typeface.BOLD);t.setPadding(0,dp(8),0,dp(5));l.addView(t);}
    private void smallHeading(LinearLayout l,String text){TextView t=label(text,12,MUTED);t.setTypeface(Typeface.DEFAULT,Typeface.BOLD);t.setPadding(0,dp(5),0,dp(4));l.addView(t);}
    private LinearLayout card(){
        LinearLayout card=column();card.setPadding(dp(14),dp(12),dp(14),dp(12));card.setBackground(rounded(PANEL,BORDER,16));return card;
    }
    private ScrollView scrollPage(LinearLayout body){
        ScrollView sc=new ScrollView(this);sc.setFillViewport(false);sc.setVerticalScrollBarEnabled(false);
        body.setPadding(dp(14),dp(10),dp(14),dp(14));sc.addView(body,new ScrollView.LayoutParams(-1,-2));return sc;
    }
    private EditText field(String hint){
        EditText e=new EditText(this);e.setSingleLine(true);e.setTextColor(TEXT);e.setTextSize(15);e.setHintTextColor(MUTED);
        e.setHint(hint);e.setSelectAllOnFocus(true);e.setPadding(dp(10),dp(7),dp(10),dp(7));
        e.setMinHeight(dp(44));e.setBackground(rounded(FIELD,BORDER,10));controls.add(e);selectionControls.add(e);return e;
    }
    private ArrayAdapter<String> adapter(String[] values){
        return new ArrayAdapter<String>(this,android.R.layout.simple_spinner_item,values){
            private TextView styled(String text,boolean drop){
                TextView v=label(text,13,TEXT);v.setGravity(Gravity.CENTER_VERTICAL);v.setMinHeight(dp(44));
                v.setPadding(dp(10),dp(6),dp(28),dp(6));v.setMaxLines(2);if(drop)v.setBackgroundColor(PANEL);return v;
            }
            @Override public View getView(int pos,View old,ViewGroup parent){return styled(getItem(pos),false);}
            @Override public View getDropDownView(int pos,View old,ViewGroup parent){return styled(getItem(pos),true);}
        };
    }
    private void styleSpinner(Spinner spinner){
        spinner.setBackground(rounded(FIELD,BORDER,10));spinner.setPopupBackgroundDrawable(rounded(PANEL,BORDER,12));spinner.setMinimumHeight(dp(44));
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
        super.onCreate(state);quality=Math.max(0,Math.min(3,getSharedPreferences("editor_settings",MODE_PRIVATE).getInt("quality",1)));
        projectLabel=getString(R.string.ui_no_project);buildUi();
        if(state!=null){int saved=state.getInt("tri_page",0);if(saved>=0&&saved<pages.length)selectPage(Page.values()[saved],false);}
        initializeProjects();
    }
    @Override protected void onSaveInstanceState(Bundle state){
        state.putInt("tri_page",page.ordinal());super.onSaveInstanceState(state);
    }
    private void buildUi(){
        LinearLayout root=column();root.setBackgroundColor(BG);
        root.setOnApplyWindowInsetsListener((view,insets)->{
            int left,top,right,bottom;
            if(Build.VERSION.SDK_INT>=30){
                android.graphics.Insets a=insets.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout());
                left=a.left;top=a.top;right=a.right;bottom=a.bottom;
            }else{
                left=insets.getSystemWindowInsetLeft();top=insets.getSystemWindowInsetTop();right=insets.getSystemWindowInsetRight();bottom=insets.getSystemWindowInsetBottom();
            }
            root.setPadding(left,top,right,bottom);return insets;
        });
        LinearLayout header=row();header.setPadding(dp(14),dp(8),dp(14),dp(8));header.setBackgroundColor(PANEL);
        android.widget.ImageView mark=new android.widget.ImageView(this);mark.setImageResource(R.drawable.triforge_icon_foreground);mark.setScaleType(android.widget.ImageView.ScaleType.FIT_CENTER);mark.setPadding(dp(3),dp(3),dp(3),dp(3));mark.setContentDescription("TriForge");mark.setBackground(rounded(ACTIVE,ACCENT,11));
        header.addView(mark,new LinearLayout.LayoutParams(dp(42),dp(42)));
        LinearLayout titleStack=column();titleStack.setPadding(dp(10),0,dp(6),0);
        TextView title=label("TriForge",21,TEXT);title.setTypeface(Typeface.DEFAULT,Typeface.BOLD);titleStack.addView(title);
        headerSubtitle=label(getString(R.string.ui_home),12,MUTED);headerSubtitle.setSingleLine(true);headerSubtitle.setEllipsize(TextUtils.TruncateAt.END);titleStack.addView(headerSubtitle);
        header.addView(titleStack,new LinearLayout.LayoutParams(0,-2,1));
        aiButton=button("AI",this::showAgent);aiButton.setContentDescription(getString(R.string.agent_open));paintButton(aiButton,true,false,false);header.addView(aiButton,new LinearLayout.LayoutParams(dp(60),dp(44)));
        root.addView(header);
        View rule=new View(this);rule.setBackgroundColor(BORDER);root.addView(rule,new LinearLayout.LayoutParams(-1,dp(1)));
        content=new FrameLayout(this);root.addView(content,new LinearLayout.LayoutParams(-1,0,1));
        pages[Page.HOME.ordinal()]=buildHome();
        pages[Page.EDITOR.ordinal()]=buildEditor();
        pages[Page.PLUGINS.ordinal()]=buildPlugins();
        pages[Page.SETTINGS.ordinal()]=buildSettings();
        for(View section:pages)content.addView(section,new FrameLayout.LayoutParams(-1,-1));
        status=label(getString(R.string.opening_editor),12,MUTED);status.setPadding(dp(14),dp(6),dp(14),dp(6));status.setMaxLines(2);status.setEllipsize(TextUtils.TruncateAt.END);
        status.setOnClickListener(v->{String message=status.getText().toString();if(!message.isEmpty())new AlertDialog.Builder(this).setMessage(message).setPositiveButton(android.R.string.ok,null).show();});
        status.setBackgroundColor(PANEL);root.addView(status,new LinearLayout.LayoutParams(-1,-2));
        LinearLayout navigation=row();navigation.setGravity(Gravity.CENTER);navigation.setPadding(dp(7),dp(6),dp(7),dp(8));navigation.setBackgroundColor(PANEL);
        int[] labels={R.string.ui_home,R.string.ui_editor,R.string.ui_plugins,R.string.ui_settings};
        for(Page target:Page.values()){
            Button tab=uiButton(getString(labels[target.ordinal()]),()->selectPage(target,true),false);
            tab.setTextSize(12);navButtons[target.ordinal()]=tab;
            LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(0,-2,1);if(target.ordinal()>0)lp.leftMargin=dp(5);navigation.addView(tab,lp);
        }
        root.addView(navigation);
        setContentView(root);root.requestApplyInsets();selectPage(Page.HOME,false);setBusy(true);
    }
    private View buildHome(){
        LinearLayout body=column();
        TextView top=label(getString(R.string.ui_workspace),26,TEXT);top.setTypeface(Typeface.DEFAULT,Typeface.BOLD);body.addView(top);
        body.addView(label(getString(R.string.mobile_workspace),13,MUTED));
        LinearLayout current=card();smallHeading(current,getString(R.string.ui_current_project));
        projectTitle=label(projectLabel,20,TEXT);projectTitle.setTypeface(Typeface.DEFAULT,Typeface.BOLD);current.addView(projectTitle);
        homeStats=label(getString(R.string.loading),13,MUTED);margin(current,homeStats,-2,4);
        continueButton=primary(getString(R.string.ui_continue),this::openEditorPage);margin(current,continueButton,-2,12);
        margin(body,current,-2,14);
        LinearLayout projects=card();heading(projects,getString(R.string.project));
        projectButton=button(getString(R.string.ui_projects),()->{if(projectManagerAction!=null)projectManagerAction.run();});
        newProjectButton=primary(getString(R.string.pm_create),this::newProjectDialog);buttons(projects,newProjectButton,projectButton);
        homeProjects=column();margin(projects,homeProjects,-2,8);
        projectState=label(getString(R.string.ui_projects_unavailable),12,MUTED);margin(projects,projectState,-2,4);
        buttons(projects,button(getString(R.string.open_file),()->confirm(getString(R.string.replace_question),getString(R.string.export_first),this::chooseImport)),button(getString(R.string.export),this::chooseExport));
        buttons(projects,button(getString(R.string.save),()->requestMetadata(h->NativeSession.save(h))),button(getString(R.string.ui_new_template),this::chooseTemplate));
        margin(body,projects,-2,12);
        LinearLayout assistant=card();heading(assistant,getString(R.string.agent_open));assistant.addView(label(getString(R.string.ui_ai_summary),13,MUTED));
        margin(assistant,button(getString(R.string.agent_open),this::showAgent),-2,10);margin(body,assistant,-2,12);
        return scrollPage(body);
    }
    private View buildEditor(){
        editorSplit=column();editorSplit.setPadding(dp(8),dp(8),dp(8),dp(8));
        viewportPane=card();viewportPane.setPadding(dp(8),dp(8),dp(8),dp(8));
        LinearLayout viewHeader=row();TextView viewTitle=label(getString(R.string.viewport),15,TEXT);viewTitle.setTypeface(Typeface.DEFAULT,Typeface.BOLD);
        viewHeader.addView(viewTitle,new LinearLayout.LayoutParams(0,-2,1));
        qualityChoice=new Spinner(this);styleSpinner(qualityChoice);qualityChoice.setAdapter(adapter(new String[]{getString(R.string.ui_draft),getString(R.string.ui_balanced),getString(R.string.ui_high),getString(R.string.ui_ultra)}));qualityChoice.setSelection(quality);
        qualityChoice.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener(){
            @Override public void onNothingSelected(AdapterView<?> p){}
            @Override public void onItemSelected(AdapterView<?> p,View v,int pos,long id){
                if(!rebuilding&&!busy&&pos>=0&&pos<=3&&pos!=quality){quality=pos;getSharedPreferences("editor_settings",MODE_PRIVATE).edit().putInt("quality",pos).apply();request(h->{});}
            }
        });
        controls.add(qualityChoice);viewHeader.addView(qualityChoice,new LinearLayout.LayoutParams(dp(114),dp(44)));
        viewExpand=uiButton(getString(R.string.ui_expand),()->{editorFocus=editorFocus==1?0:1;applyEditorFocus();},false);
        LinearLayout.LayoutParams ex=new LinearLayout.LayoutParams(dp(64),dp(44));ex.leftMargin=dp(6);viewHeader.addView(viewExpand,ex);viewportPane.addView(viewHeader);
        preview=new PreviewView(this);preview.setBackground(rounded(0xff080a0b,BORDER,12));preview.setClipToOutline(true);
        LinearLayout.LayoutParams image=new LinearLayout.LayoutParams(-1,0,1);image.topMargin=dp(6);viewportPane.addView(preview,image);
        details=label(getString(R.string.ui_render_pending),11,MUTED);details.setMaxLines(2);details.setEllipsize(TextUtils.TruncateAt.END);details.setOnClickListener(v->new AlertDialog.Builder(this).setMessage(details.getText()).setPositiveButton(android.R.string.ok,null).show());margin(viewportPane,details,-2,5);
        TextView tips=label(getString(R.string.touch_help),11,MUTED);tips.setMaxLines(2);margin(viewportPane,tips,-2,3);
        buttons(viewportPane,button(getString(R.string.undo),()->request(h->NativeSession.undo(h))),button(getString(R.string.redo),()->request(h->NativeSession.redo(h))));
        toolsPane=card();toolsPane.setPadding(dp(8),dp(8),dp(8),dp(8));
        LinearLayout tabs=row();
        sceneTab=uiButton(getString(R.string.scene),()->showInspector(false),false);
        inspectorTab=uiButton(getString(R.string.inspector),()->showInspector(true),false);
        LinearLayout.LayoutParams p1=new LinearLayout.LayoutParams(0,dp(44),1);tabs.addView(sceneTab,p1);
        LinearLayout.LayoutParams p2=new LinearLayout.LayoutParams(0,dp(44),1);p2.leftMargin=dp(8);tabs.addView(inspectorTab,p2);
        toolsExpand=uiButton(getString(R.string.ui_expand),()->{editorFocus=editorFocus==2?0:2;applyEditorFocus();},false);
        LinearLayout.LayoutParams expandParams=new LinearLayout.LayoutParams(dp(64),dp(44));expandParams.leftMargin=dp(6);tabs.addView(toolsExpand,expandParams);toolsPane.addView(tabs);
        FrameLayout panel=new FrameLayout(this);LinearLayout.LayoutParams panelLp=new LinearLayout.LayoutParams(-1,0,1);panelLp.topMargin=dp(5);toolsPane.addView(panel,panelLp);
        scenePage=column();
        hierarchy=new ListView(this);hierarchy.setDividerHeight(dp(3));hierarchy.setDivider(new android.graphics.drawable.ColorDrawable(Color.TRANSPARENT));hierarchy.setPadding(0,dp(4),0,dp(4));hierarchy.setClipToPadding(false);
        sceneAdapter=new SceneAdapter();hierarchy.setAdapter(sceneAdapter);controls.add(hierarchy);
        hierarchy.setOnItemClickListener((parent,view,pos,id)->{
            if(!busy&&!destroyed&&pos>=0&&pos<=displayedIds.length){long target=pos==0?0:displayedIds[pos-1];if(target!=visibleSelection)requestMetadata(h->NativeSession.select(h,target));}
        });
        scenePage.addView(hierarchy,new LinearLayout.LayoutParams(-1,0,1));
        Button add=primary(getString(R.string.ui_add_entity),this::choosePrimitive);
        buttons(scenePage,add,selectedAction(getString(R.string.duplicate),()->request(h->NativeSession.duplicate(h)),false),selectedAction(getString(R.string.delete),()->confirm(getString(R.string.delete_question),getString(R.string.undo_help),()->request(h->NativeSession.remove(h))),true));
        panel.addView(scenePage,new FrameLayout.LayoutParams(-1,-1));
        inspectorPage=column();
        ScrollView inspectScroll=new ScrollView(this);inspectScroll.setFillViewport(false);inspectScroll.setVerticalScrollBarEnabled(false);
        LinearLayout inspect=column();inspect.setPadding(dp(2),dp(4),dp(2),dp(8));inspectScroll.addView(inspect,new ScrollView.LayoutParams(-1,-2));inspectorPage.addView(inspectScroll,new LinearLayout.LayoutParams(-1,0,1));
        inspect.addView(label(getString(R.string.ui_inspector_help),12,MUTED));
        smallHeading(inspect,getString(R.string.entity_name));name=field(getString(R.string.entity_name));margin(inspect,name,-2,0);
        margin(inspect,selectedAction(getString(R.string.rename),()->{String n=name.getText().toString();requestMetadata(h->NativeSession.rename(h,utf8(n)));},false),-2,6);
        String[] titles={getString(R.string.position),getString(R.string.rotation),getString(R.string.scale)};
        for(int group=0;group<3;++group){
            smallHeading(inspect,titles[group]);LinearLayout axes=row();String[] axis={"X","Y","Z"};
            for(int i=0;i<3;i++){
                LinearLayout cell=column();cell.addView(label(axis[i],11,MUTED));
                EditText e=field(axis[i]);e.setInputType(InputType.TYPE_CLASS_NUMBER|InputType.TYPE_NUMBER_FLAG_SIGNED|InputType.TYPE_NUMBER_FLAG_DECIMAL);channels[group*3+i]=e;cell.addView(e,new LinearLayout.LayoutParams(-1,dp(44)));
                LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(0,-2,1);if(i>0)lp.leftMargin=dp(7);axes.addView(cell,lp);
            }
            inspect.addView(axes);
        }
        Button apply=selectedAction(getString(R.string.apply_transform),this::applyInspector,false);paintButton(apply,false,true,false);margin(inspectorPage,apply,-2,5);
        panel.addView(inspectorPage,new FrameLayout.LayoutParams(-1,-1));showInspector(false);
        editorSplit.addView(viewportPane);editorSplit.addView(toolsPane);layoutEditor();applyEditorFocus();return editorSplit;
    }
    private View buildPlugins(){
        LinearLayout body=column();TextView heading=label(getString(R.string.ui_plugins),26,TEXT);heading.setTypeface(Typeface.DEFAULT,Typeface.BOLD);body.addView(heading);
        LinearLayout c=card();heading(c,getString(R.string.ui_plugins));pluginState=label(getString(R.string.ui_plugins_unavailable),13,MUTED);c.addView(pluginState);
        pluginsButton=primary(getString(R.string.ui_manage_plugins),()->{if(pluginManagerAction!=null)pluginManagerAction.run();});margin(c,pluginsButton,-2,10);margin(body,c,-2,12);return scrollPage(body);
    }
    private View buildSettings(){
        LinearLayout body=column();TextView heading=label(getString(R.string.ui_settings),26,TEXT);heading.setTypeface(Typeface.DEFAULT,Typeface.BOLD);body.addView(heading);
        LinearLayout language=card();heading(language,getString(R.string.language));
        Spinner choice=new Spinner(this);styleSpinner(choice);choice.setAdapter(adapter(new String[]{"English","Slovenčina","Čeština"}));int index=currentLanguage.equals("sk")?1:currentLanguage.equals("cs")?2:0;choice.setSelection(index);controls.add(choice);
        choice.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener(){
            @Override public void onNothingSelected(AdapterView<?> p){}
            @Override public void onItemSelected(AdapterView<?> p,View v,int pos,long id){
                if(!busy&&!destroyed&&pos>=0&&pos<LANGUAGES.length&&!currentLanguage.equals(LANGUAGES[pos])){getSharedPreferences("editor_settings",MODE_PRIVATE).edit().putString("language",LANGUAGES[pos]).apply();recreate();}
            }
        });
        margin(language,choice,-2,4);margin(body,language,-2,12);
        LinearLayout render=card();heading(render,getString(R.string.ui_render_settings));render.addView(label(getString(R.string.ui_render_help),13,MUTED));margin(render,button(getString(R.string.ui_editor),this::openEditorPage),-2,10);margin(body,render,-2,12);
        return scrollPage(body);
    }
    private void showInspector(boolean yes){
        showingInspector=yes;scenePage.setVisibility(yes?View.GONE:View.VISIBLE);inspectorPage.setVisibility(yes?View.VISIBLE:View.GONE);
        paintButton(sceneTab,!yes,false,false);paintButton(inspectorTab,yes,false,false);
        sceneTab.setSelected(!yes);inspectorTab.setSelected(yes);
    }
    private void applyEditorFocus(){
        viewportPane.setVisibility(editorFocus==2?View.GONE:View.VISIBLE);toolsPane.setVisibility(editorFocus==1?View.GONE:View.VISIBLE);
        viewExpand.setText(getString(editorFocus==1?R.string.ui_restore_split:R.string.ui_expand));
        toolsExpand.setText(getString(editorFocus==2?R.string.ui_restore_split:R.string.ui_expand));
        viewExpand.setContentDescription(getString(editorFocus==1?R.string.ui_restore_split:R.string.ui_expand_viewport));
        toolsExpand.setContentDescription(getString(editorFocus==2?R.string.ui_restore_split:R.string.ui_expand_panels));
    }
    private void layoutEditor(){
        boolean wide=getResources().getConfiguration().orientation==Configuration.ORIENTATION_LANDSCAPE;
        editorSplit.setOrientation(wide?LinearLayout.HORIZONTAL:LinearLayout.VERTICAL);
        LinearLayout.LayoutParams viewParams=wide?new LinearLayout.LayoutParams(0,-1,1.35f):new LinearLayout.LayoutParams(-1,0,1.25f);
        LinearLayout.LayoutParams toolParams=wide?new LinearLayout.LayoutParams(0,-1,1f):new LinearLayout.LayoutParams(-1,0,1f);
        if(wide)toolParams.leftMargin=dp(8);else toolParams.topMargin=dp(8);
        viewportPane.setLayoutParams(viewParams);toolsPane.setLayoutParams(toolParams);
    }
    @Override public void onConfigurationChanged(Configuration c){super.onConfigurationChanged(c);layoutEditor();}
    @Override public void onBackPressed(){if(page!=Page.HOME){selectPage(Page.HOME,false);return;}super.onBackPressed();}
    void openEditorPage(){selectPage(Page.EDITOR,true);}
    String currentProjectId(){return projectId;}
    void setCurrentProjectInfo(String id,String displayName){
        projectId=id==null?"":id;projectLabel=displayName==null||displayName.isEmpty()?getString(R.string.ui_no_project):displayName;
        if(projectTitle!=null)projectTitle.setText(projectLabel);updateHeader();
    }
    void setProjectManagerAction(Runnable action){projectManagerAction=action;updateAvailability();}
    void setPluginManagerAction(Runnable action){pluginManagerAction=action;updateAvailability();}
    private void updateHeader(){
        if(headerSubtitle==null)return;
        int[] labels={R.string.ui_home,R.string.ui_editor,R.string.ui_plugins,R.string.ui_settings};
        headerSubtitle.setText(page==Page.EDITOR?projectLabel:getString(labels[page.ordinal()]));
    }
    private void selectPage(Page target,boolean refresh){
        if(target==Page.EDITOR&&!sessionReady&&!busy&&projectsReady){
            target=Page.HOME;if(refresh)showProjectPicker();
        }
        if(target!=Page.EDITOR&&gestureMode){gestures.abandon();needsFrame=true;}
        page=target;for(Page section:Page.values()){
            pages[section.ordinal()].setVisibility(section==target?View.VISIBLE:View.GONE);
            navButtons[section.ordinal()].setSelected(section==target);paintButton(navButtons[section.ordinal()],section==target,false,false);
        }
        View focus=getCurrentFocus();if(focus!=null){InputMethodManager keyboard=(InputMethodManager)getSystemService(INPUT_METHOD_SERVICE);if(keyboard!=null)keyboard.hideSoftInputFromWindow(focus.getWindowToken(),0);focus.clearFocus();}
        updateHeader();if(gestureMode&&target!=Page.EDITOR)pumpNavigation();if(refresh)maybeRenderPreview();
    }
    private void maybeRenderPreview(){if(page==Page.EDITOR&&sessionReady&&!busy&&needsFrame&&!destroyed)start(h->{},true);}
    private void showAgent(){if(busy||destroyed||!sessionReady)return;if(agentPanel!=null)agentPanel.close();agentPanel=new AgentPanel(this);agentPanel.show();}
    private void choosePrimitive(){
        if(busy||destroyed)return;
        String[] labels={getString(R.string.add_cube),getString(R.string.add_sphere),getString(R.string.add_plane),getString(R.string.add_light),getString(R.string.add_empty)};
        new AlertDialog.Builder(this).setTitle(R.string.ui_add_entity).setItems(labels,(d,which)->request(h->NativeSession.create(h,which))).setNegativeButton(android.R.string.cancel,null).show();
    }
    private void chooseTemplate(){
        if(busy||destroyed)return;
        new AlertDialog.Builder(this).setTitle(R.string.ui_new_template).setItems(new String[]{getString(R.string.neon_studio),getString(R.string.material_studio)},(d,which)->confirm(getString(which==0?R.string.neon_question:R.string.material_question),getString(R.string.replace_working),()->{selectPage(Page.EDITOR,false);request(h->NativeSession.preset(h,which));})).setNegativeButton(android.R.string.cancel,null).show();
    }
    private void applyInspector(){
        double[] data=new double[9];
        try{for(int i=0;i<9;++i){data[i]=Double.parseDouble(channels[i].getText().toString().trim().replace(',','.'));if(!Double.isFinite(data[i]))throw new NumberFormatException();}}
        catch(NumberFormatException e){status.setText(getString(R.string.numeric_error));return;}
        request(h->NativeSession.applyTransform(h,data));
    }
    private final class SceneAdapter extends BaseAdapter {
        private String[] names={getString(R.string.loading)};
        private int selected=0;
        void update(String[] values,int index){names=values;selected=index;notifyDataSetChanged();}
        @Override public int getCount(){return names.length;}
        @Override public Object getItem(int position){return names[position];}
        @Override public long getItemId(int position){return position;}
        @Override public View getView(int position,View old,ViewGroup parent){
            TextView t=old instanceof TextView?(TextView)old:label("",14,TEXT);
            boolean active=position==selected;t.setText(names[position]);t.setTextColor(active?ACCENT:TEXT);t.setTypeface(Typeface.DEFAULT,active?Typeface.BOLD:Typeface.NORMAL);
            t.setPadding(dp(10),dp(9),dp(8),dp(9));t.setMinHeight(dp(44));t.setMaxLines(2);t.setEllipsize(TextUtils.TruncateAt.END);
            t.setBackground(rounded(active?ACTIVE:FIELD,active?ACCENT:BORDER,10));return t;
        }
    }
    private void confirm(String title,String message,Runnable action){
        if(busy||destroyed)return;
        new AlertDialog.Builder(this).setTitle(title).setMessage(message).setNegativeButton(getString(R.string.cancel),null)
                .setPositiveButton(getString(R.string.continue_action),(d,w)->action.run()).show();
    }
    private void updateAvailability(){
        if(projectButton!=null){projectButton.setEnabled(!busy&&projectsReady&&projectManagerAction!=null);projectState.setVisibility(projectManagerAction==null?View.VISIBLE:View.GONE);}
        if(newProjectButton!=null)newProjectButton.setEnabled(!busy&&projectsReady);
        if(homeProjects!=null)for(int i=0;i<homeProjects.getChildCount();i++)homeProjects.getChildAt(i).setEnabled(!busy&&projectsReady);
        if(pluginsButton!=null){pluginsButton.setEnabled(!busy&&sessionReady&&pluginManagerAction!=null);pluginState.setText(getString(pluginManagerAction==null?R.string.ui_plugins_unavailable:R.string.ui_plugins_ready));}
        if(continueButton!=null)continueButton.setEnabled(!busy&&sessionReady);
        if(aiButton!=null)aiButton.setEnabled(!busy&&sessionReady);
    }
    private void setBusy(boolean yes){
        busy=yes;
        for(View control:controls)control.setEnabled(!yes&&sessionReady);
        for(View control:selectionControls)control.setEnabled(!yes&&sessionReady&&visibleSelection!=0);
        if(preview!=null)preview.setEnabled((!yes||gestureMode)&&sessionReady);
        updateAvailability();
    }
    private interface ProjectJob { void run() throws Exception; }
    private void closeProjectPanels(){
        if(agentPanel!=null){agentPanel.close();agentPanel=null;}
        if(pluginPanel!=null){pluginPanel.close();pluginPanel=null;}
    }
    private void initializeProjects(){
        setBusy(true);
        worker.execute(()->{
            String warning=null;ProjectManager.Project active=null;ProjectManager.Scan scan=null;Update update=null;
            try{
                projectManager=new ProjectManager(getFilesDir().toPath());
                projectController=new ProjectSessionController(projectManager,new NativeProjectAdapter());
                ProjectManager.Project migrated=null,preferred=null;
                try{migrated=projectManager.migrateLegacy();}catch(Exception failure){warning=getString(R.string.ui_project_recovery_warning);}
                try{preferred=projectManager.lastOpened();}catch(Exception failure){warning=getString(R.string.ui_project_recovery_warning);}
                scan=projectController.scan();
                if(preferred==null&&migrated!=null&&!migrated.archived)preferred=migrated;
                if(preferred==null)for(ProjectManager.Project candidate:scan.projects)if(!candidate.archived){preferred=candidate;break;}
                if(preferred!=null){try{active=projectController.open(preferred.id);}catch(Exception|LinkageError failure){warning=getString(R.string.ui_project_recovery_warning);}}
                handle=projectController.handle();if(handle!=0)update=capture(quality,false);
            }catch(Exception|LinkageError failure){warning=getString(R.string.ui_project_failed);}
            final ProjectManager.Project selected=active;final ProjectManager.Scan list=scan;final Update snapshot=update;
            final String resultWarning=warning;final boolean ready=projectController!=null;final boolean opened=handle!=0;
            runOnUiThread(()->{
                if(destroyed)return;projectsReady=ready;
                if(ready){setProjectManagerAction(this::showProjectPicker);setPluginManagerAction(()->{
                    if(!sessionReady||projectId.isEmpty()||busy)return;
                    if(pluginPanel!=null)pluginPanel.close();pluginPanel=MobilePluginPanel.show(this,currentProjectId());
                });}
                applyProjectSnapshot(selected,list,snapshot,opened);
                if(resultWarning!=null){status.setText(resultWarning);projectState.setVisibility(View.VISIBLE);projectState.setText(resultWarning);android.widget.Toast.makeText(this,resultWarning,android.widget.Toast.LENGTH_LONG).show();}
                setBusy(false);if(!sessionReady)selectPage(Page.HOME,false);else maybeRenderPreview();
            });
        });
    }
    private void applyProjectSnapshot(ProjectManager.Project selected,ProjectManager.Scan list,Update snapshot,boolean opened){
        String activeId=selected==null?"":selected.id;
        boolean changed=!projectId.equals(activeId);sessionReady=opened&&selected!=null;
        setCurrentProjectInfo(selected==null?null:selected.id,selected==null?null:selected.name);
        if(changed||!sessionReady){
            needsFrame=sessionReady;visibleSelection=0;preview.setFrame(null,0);displayedIds=new long[0];
            sceneAdapter.update(new String[]{getString(R.string.no_selection)},0);name.setText("");
            for(EditText f:channels)f.setText("");details.setText(getString(R.string.ui_render_pending));
        }
        if(snapshot!=null&&sessionReady)showUpdate(snapshot);
        else if(!sessionReady)homeStats.setText(getString(R.string.pm_empty));
        if(list!=null){knownProjects=list;renderHomeProjects();}
    }
    private void renderHomeProjects(){
        if(homeProjects==null||knownProjects==null)return;homeProjects.removeAllViews();
        int count=0;
        for(ProjectManager.Project project:knownProjects.projects){
            if(project.archived)continue;
            if(count++==6)break;
            String suffix=project.id.equals(projectId)?" · "+getString(R.string.pm_current):"";
            Button b=uiButton(project.name+suffix,()->runProjectJob(()->projectController.open(project.id),true,false),false);
            b.setGravity(Gravity.START|Gravity.CENTER_VERTICAL);b.setEnabled(!busy);margin(homeProjects,b,-2,4);
        }
        if(count==0){homeProjects.addView(label(getString(R.string.pm_empty),13,MUTED));}
    }
    private void newProjectDialog(){
        if(busy||destroyed||!projectsReady)return;
        EditText input=new EditText(this);input.setSingleLine(true);input.setHint(R.string.pm_name);
        AlertDialog dialog=new AlertDialog.Builder(this).setTitle(R.string.pm_create).setView(input)
            .setNegativeButton(R.string.pm_cancel,null).setPositiveButton(R.string.pm_continue,null).create();
        dialog.show();dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v->{
            try{String n=ProjectManager.validateName(input.getText().toString());dialog.dismiss();runProjectJob(()->{ProjectManager.Project p=projectController.create(n);projectController.open(p.id);},true,false);}
            catch(IllegalArgumentException ex){input.setError(getString(R.string.pm_invalid_name));}
        });
    }
    private void showProjectPicker(){
        if(!projectsReady||busy||destroyed)return;
        runProjectJob(()->{},false,true);
    }
    private ProjectPanel.Actions projectActions(){return new ProjectPanel.Actions(){
        @Override public void create(String n){runProjectJob(()->{ProjectManager.Project p=projectController.create(n);projectController.open(p.id);},true,false);}
        @Override public void open(String id){runProjectJob(()->projectController.open(id),true,false);}
        @Override public void rename(String id,String n){runProjectJob(()->projectController.rename(id,n),false,true);}
        @Override public void duplicate(String id,String n){runProjectJob(()->projectController.duplicate(id,n),false,true);}
        @Override public void archive(String id){runProjectJob(()->projectController.archive(id),false,true);}
        @Override public void restore(String id){runProjectJob(()->projectController.restore(id),false,true);}
    };}
    private void runProjectJob(ProjectJob task,boolean openEditor,boolean reopenPicker){
        if(!projectsReady||busy||destroyed)return;closeProjectPanels();setBusy(true);
        worker.execute(()->{
            String failure=null;ProjectManager.Project selected=null;ProjectManager.Scan list=null;Update update=null;
            try{task.run();}catch(Exception|LinkageError e){failure=getString(R.string.ui_project_failed);}
            // Mirror the controller handle even after failure. The controller owns close/switch.
            handle=projectController.handle();boolean opened=handle!=0;
            try{if(opened){selected=projectManager.get(projectController.currentId());update=capture(quality,false);}list=projectController.scan();}
            catch(Exception|LinkageError e){failure=getString(R.string.ui_project_recovery_warning);}
            final ProjectManager.Project active=selected;final ProjectManager.Scan scan=list;final Update snapshot=update;final String issue=failure;
            runOnUiThread(()->{
                if(destroyed)return;applyProjectSnapshot(active,scan,snapshot,opened);setBusy(false);
                if(issue!=null){status.setText(issue);android.widget.Toast.makeText(this,issue,android.widget.Toast.LENGTH_LONG).show();}
                if(issue==null&&openEditor&&sessionReady)openEditorPage();
                else if(!sessionReady)selectPage(Page.HOME,false);
                if(reopenPicker&&scan!=null)ProjectPanel.show(this,scan,projectId,projectActions());
            });
        });
    }
    interface MobileAgentTask { void run(long editorHandle) throws Exception; }
    boolean runMobileAgent(MobileAgentTask task,Runnable complete){
        if(busy||destroyed||!sessionReady)return false;
        needsFrame=true;setBusy(true);status.setText(getString(R.string.working));final int q=quality;final boolean render=page==Page.EDITOR;
        try{worker.execute(()->{
            Update result=null;String error=null;
            try{
                if(handle==0)throw new IllegalStateException();
                task.run(handle);result=capture(q,render);
            }catch(Exception|LinkageError failure){error=getString(R.string.remote_failed);}
            final Update update=result;final String failure=error;
            runOnUiThread(()->{
                if(destroyed){if(update!=null&&update.frame!=null)update.frame.recycle();return;}
                if(update!=null)showUpdate(update);else{status.setText(failure);if(render){needsFrame=false;preview.setFrame(null,0);}}
                setBusy(false);complete.run();maybeRenderPreview();
            });
        });return true;}catch(RuntimeException failure){setBusy(false);return false;}
    }
    private void request(Action action){if(!busy&&!destroyed&&sessionReady)start(action,true);}
    private void requestMetadata(Action action){if(!busy&&!destroyed&&sessionReady)start(action,false);}
    private void start(Action action,boolean affectsFrame){
        if(affectsFrame)needsFrame=true;
        final boolean render=affectsFrame&&page==Page.EDITOR;
        setBusy(true);status.setText(getString(R.string.working));final int q=quality;
        worker.execute(()->{
            Update result=null;String error=null;
            try{
                if(handle==0)throw new IllegalStateException(getString(R.string.native_unavailable));
                action.perform(handle);result=capture(q,render);
            }catch(Exception|LinkageError e){error=e.getMessage()==null?getString(R.string.operation_failed):e.getMessage();}
            final Update update=result;final String failure=error;
            runOnUiThread(()->{
                if(destroyed){if(update!=null&&update.frame!=null)update.frame.recycle();return;}
                if(update!=null){sessionReady=true;showUpdate(update);}else{status.setText(failure);if(render){needsFrame=false;preview.setFrame(null,0);}}
                setBusy(false);maybeRenderPreview();
            });
        });
    }
    private Update captureFrame(int quality){
        Update u=new Update();u.renderAttempted=true;
        int w=quality==0?320:quality==1?640:quality==2?960:800,h=w*3/4;
        int[] pixels=NativeSession.render(handle,w,h,quality);
        if(pixels!=null){
            int[] size=NativeSession.frameSize(handle);
            if(size!=null&&size.length==2&&size[0]>0&&size[1]>0&&pixels.length==size[0]*size[1]){
                u.frame=Bitmap.createBitmap(pixels,size[0],size[1],Bitmap.Config.ARGB_8888);
                u.revision=NativeSession.frameRevision(handle);u.elapsed=NativeSession.renderMilliseconds(handle);u.scale=NativeSession.renderScale(handle);u.backend=text(NativeSession.renderBackend(handle));
            }
        }
        u.status=text(NativeSession.status(handle));return u;
    }
    private Update capture(int quality,boolean render){
        Update u=render?captureFrame(quality):new Update();
        u.ids=NativeSession.ids(handle);byte[][] names=NativeSession.names(handle);
        if(names.length!=u.ids.length)throw new IllegalStateException(getString(R.string.invalid_snapshot));
        u.names=new String[names.length+1];u.names[0]=getString(R.string.no_selection);
        for(int i=0;i<names.length;++i)u.names[i+1]=text(names[i]);
        u.selected=NativeSession.selection(handle);u.transform=NativeSession.transform(handle);
        u.status=text(NativeSession.status(handle));return u;
    }
    private void navigate(double dx,double dy,double wheel,boolean finalFrame){
        if(destroyed||!sessionReady||page!=Page.EDITOR||(busy&&!gestureMode))return;
        if(!gestures.active())gestures.begin();
        gestures.update(dx,dy,wheel);if(finalFrame)gestures.end();
        needsFrame=true;if(!gestureMode){gestureMode=true;setBusy(true);}pumpNavigation();
    }
    private void pumpNavigation(){
        if(destroyed)return;
        if(page!=Page.EDITOR)gestures.abandon();
        GestureQueue.Job job=gestures.take();
        if(job==null){
            if(!gestures.interacting()&&gestureMode){gestureMode=false;setBusy(false);maybeRenderPreview();}
            return;
        }
        final int q=job.finalFrame?quality:Math.min(quality,1);
        worker.execute(()->{
            Update result=null;
            try{
                if(job.dx!=0||job.dy!=0)NativeSession.orbit(handle,job.dx,job.dy);
                if(job.wheel!=0)NativeSession.zoom(handle,job.wheel);
                result=captureFrame(q);
            }catch(Exception|LinkageError ignored){}
            final Update update=result;
            runOnUiThread(()->{
                gestures.complete();
                if(destroyed){if(update!=null&&update.frame!=null)update.frame.recycle();return;}
                if(update!=null&&update.frame!=null){
                    preview.setFrame(update.frame,update.revision);
                    String timing=renderLabel(update);
                    details.setText(job.finalFrame?timing:getString(R.string.ui_interactive_frame,timing));
                    status.setText(translateStatus(update.status));
                }else{status.setText(getString(R.string.preview_unavailable));}
                if(job.finalFrame&&page==Page.EDITOR)needsFrame=false;
                pumpNavigation();
            });
        });
    }
    private String renderLabel(Update u){
        String timing=getString(R.string.ui_frame_stats,displayedIds.length,u.elapsed,u.scale>1?" · "+u.scale+"× SSAA":"");
        return u.backend==null||u.backend.isEmpty()?timing:timing+" · "+u.backend.replace('\r',' ').replace('\n',' ');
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
            displayedIds=u.ids;long previous=visibleSelection;visibleSelection=u.selected;
            int selection=0;for(int i=0;i<u.ids.length;i++)if(u.ids[i]==u.selected){selection=i+1;break;}
            int scroll=hierarchy.getFirstVisiblePosition();sceneAdapter.update(u.names,selection);
            hierarchy.setSelection(previous==visibleSelection?scroll:Math.max(0,selection-2));
            qualityChoice.setSelection(quality);
            name.setText(selection==0?"":u.names[selection].trim());
            for(int i=0;i<channels.length;++i)channels[i].setText(u.transform==null?"":Double.toString(u.transform[i]));
            status.setText(translateStatus(u.status));homeStats.setText(getString(R.string.ui_entity_count,u.ids.length));
            if(u.renderAttempted){needsFrame=false;preview.setFrame(u.frame,u.revision);
                details.setText(u.frame==null?getString(R.string.no_frame):renderLabel(u));}
        }finally{rebuilding=false;}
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
        if(code==MobilePluginPanel.IMPORT_REQUEST){if(pluginPanel!=null)pluginPanel.onActivityResult(code,result,data);return;}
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
        if(code==EXPORT)requestMetadata(h->{
            byte[] dataBytes=NativeSession.exportProject(h);if(dataBytes==null)throw new IllegalStateException(getString(R.string.cannot_serialize));
            try(OutputStream out=getContentResolver().openOutputStream(uri,"wt")){
                if(out==null)throw new IllegalStateException(getString(R.string.cannot_write));out.write(dataBytes);
            }
            runOnUiThread(()->{if(!destroyed)android.widget.Toast.makeText(this,getString(R.string.project_exported),android.widget.Toast.LENGTH_SHORT).show();});
        });
    }
    @Override protected void onDestroy(){
        closeProjectPanels();
        destroyed=true;
        if(preview!=null)preview.setFrame(null,0);
        worker.execute(()->{if(projectController!=null)projectController.closeAtShutdown();handle=0;});
        worker.shutdown();super.onDestroy();
    }
    private final class PreviewView extends View {
        private Bitmap frame;
        private long revision;
        private final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG|Paint.FILTER_BITMAP_FLAG);
        private final RectF dest=new RectF();
        private final int slop;
        private final ScaleGestureDetector scale;
        private float startX,startY,lastX,lastY;
        private boolean pinched,moving;
        PreviewView(Context context){
            super(context);setFocusable(true);setContentDescription(getString(R.string.rendered_scene)+" · "+getString(R.string.touch_help));
            slop=ViewConfiguration.get(context).getScaledTouchSlop();
            scale=new ScaleGestureDetector(context,new ScaleGestureDetector.SimpleOnScaleGestureListener(){
                @Override public boolean onScale(ScaleGestureDetector d){
                    pinched=true;double factor=d.getScaleFactor();
                    if(factor>0&&Double.isFinite(factor))navigate(0,0,Math.log(factor)/.18,false);
                    return true;
                }
            });
        }
        void setFrame(Bitmap f,long rev){frame=f;revision=rev;invalidate();}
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
                getParent().requestDisallowInterceptTouchEvent(true);startX=lastX=e.getX();startY=lastY=e.getY();pinched=false;moving=false;
            }
            if(e.getPointerCount()>1)pinched=true;
            scale.onTouchEvent(e);
            if(action==MotionEvent.ACTION_MOVE&&!pinched&&e.getPointerCount()==1){
                float x=e.getX(),y=e.getY();
                if(!moving&&Math.hypot(x-startX,y-startY)>slop)moving=true;
                if(moving){double d=getResources().getDisplayMetrics().density;navigate((x-lastX)/d,(y-lastY)/d,0,false);lastX=x;lastY=y;}
            }
            if(action==MotionEvent.ACTION_CANCEL){getParent().requestDisallowInterceptTouchEvent(false);if(moving||pinched)navigate(0,0,0,true);return true;}
            if(action==MotionEvent.ACTION_UP){
                getParent().requestDisallowInterceptTouchEvent(false);
                if(pinched){navigate(0,0,0,true);}
                else if(moving||Math.hypot(e.getX()-startX,e.getY()-startY)>slop){
                    double d=getResources().getDisplayMetrics().density;navigate((e.getX()-lastX)/d,(e.getY()-lastY)/d,0,true);
                }else if(dest.contains(e.getX(),e.getY())){
                    final double u=(e.getX()-dest.left)/dest.width(),v=(e.getY()-dest.top)/dest.height();final long r=revision;
                    performClick();requestMetadata(h->NativeSession.pick(h,u,v,r));
                }
                return true;
            }
            return true;
        }
        @Override public boolean performClick(){super.performClick();return true;}
    }
}

