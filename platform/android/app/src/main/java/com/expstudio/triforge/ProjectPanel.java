package com.expstudio.triforge;

import android.app.Activity;
import android.app.AlertDialog;
import android.text.InputType;
import android.widget.EditText;
import android.widget.Toast;
import java.text.DateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;

/** Home project picker. It never opens native handles or touches disk on the UI thread.
    The host supplies a worker-produced scan and serializes each selected action. */
public final class ProjectPanel {
    private ProjectPanel(){}
    public interface Actions {
        void create(String name);
        void open(String id);
        void rename(String id,String name);
        void duplicate(String id,String name);
        void archive(String id);
        void restore(String id);
    }
    private interface Named {void invoke(String name);}
    public static void show(Activity activity,ProjectManager.Scan scan,String currentId,Actions actions){
        if(activity.isFinishing()||activity.isDestroyed())return;
        List<ProjectManager.Project> projects=scan.projects;
        List<String> rows=new ArrayList<>(projects.size());
        DateFormat date=DateFormat.getDateTimeInstance(DateFormat.MEDIUM,DateFormat.SHORT);
        for(ProjectManager.Project p:projects){
            String suffix=p.archived?activity.getString(R.string.pm_archived):
                p.id.equals(currentId)?activity.getString(R.string.pm_current):"";
            rows.add(p.name+(suffix.isEmpty()?"":" · "+suffix)+"\n"+date.format(new Date(p.updatedAt)));
        }
        AlertDialog.Builder picker=new AlertDialog.Builder(activity).setTitle(R.string.pm_title)
            .setPositiveButton(R.string.pm_close,null)
            .setNeutralButton(R.string.pm_create,(d,w)->name(activity,R.string.pm_create,"",actions::create));
        if(rows.isEmpty())picker.setMessage(R.string.pm_empty);
        else picker.setItems(rows.toArray(new String[0]),(d,index)->choose(activity,projects.get(index),actions));
        picker.show();
        if(!scan.warnings.isEmpty()){
            // Preserve all unreadable project folders; no automatic removal.
            Toast.makeText(activity,activity.getString(R.string.pm_warning,scan.warnings.size()),Toast.LENGTH_LONG).show();
        }
    }
    private static void choose(Activity a,ProjectManager.Project p,Actions actions){
        if(p.archived){
            new AlertDialog.Builder(a).setTitle(p.name).setItems(new String[]{a.getString(R.string.pm_restore)},(d,i)->actions.restore(p.id))
                .setNegativeButton(R.string.pm_cancel,null).show();return;
        }
        String[] commands={a.getString(R.string.pm_open),a.getString(R.string.pm_rename),
            a.getString(R.string.pm_duplicate),a.getString(R.string.pm_archive)};
        new AlertDialog.Builder(a).setTitle(p.name).setItems(commands,(d,index)->{
            switch(index){
                case 0:actions.open(p.id);break;
                case 1:name(a,R.string.pm_rename,p.name,n->actions.rename(p.id,n));break;
                case 2:name(a,R.string.pm_duplicate,a.getString(R.string.pm_copy_name,p.name),n->actions.duplicate(p.id,n));break;
                case 3:new AlertDialog.Builder(a).setTitle(R.string.pm_archive)
                    .setMessage(R.string.pm_archive_explanation).setNegativeButton(R.string.pm_cancel,null)
                    .setPositiveButton(R.string.pm_archive,(dialog,w)->actions.archive(p.id)).show();break;
            }
        }).setNegativeButton(R.string.pm_cancel,null).show();
    }
    private static void name(Activity a,int title,String initial,Named operation){
        EditText input=new EditText(a);input.setSingleLine(true);input.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_FLAG_CAP_SENTENCES);
        input.setHint(R.string.pm_name);input.setText(initial);input.selectAll();
        AlertDialog dialog=new AlertDialog.Builder(a).setTitle(title).setView(input)
            .setNegativeButton(R.string.pm_cancel,null).setPositiveButton(R.string.pm_continue,null).create();
        dialog.show();
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v->{
            try{
                String valid=ProjectManager.validateName(input.getText().toString());
                dialog.dismiss();operation.invoke(valid);
            }catch(IllegalArgumentException ex){input.setError(a.getString(R.string.pm_invalid_name));}
        });
    }
}

