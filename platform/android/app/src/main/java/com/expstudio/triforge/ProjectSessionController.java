package com.expstudio.triforge;

import java.io.IOException;
import java.nio.file.Path;

/** Native-session ownership adapter for the existing serialized editor worker. */
public final class ProjectSessionController {
    public interface NativeAdapter {
        long open(Path scene);
        boolean canAutosave(long handle);
        boolean save(long handle);
        void close(long handle);
    }
    private final ProjectManager store;
    private final NativeAdapter nativeAdapter;
    private final Thread owner;
    private long handle;
    private String currentId;
    public ProjectSessionController(ProjectManager manager,NativeAdapter adapter){
        if(manager==null||adapter==null)throw new IllegalArgumentException("Project session requires storage and native adapter");
        store=manager;nativeAdapter=adapter;owner=Thread.currentThread();
    }
    private void owner(){if(Thread.currentThread()!=owner)throw new IllegalStateException("Project operations require the editor owner worker");}
    public long handle(){owner();return handle;}
    public String currentId(){owner();return currentId;}
    public ProjectManager.Scan scan() throws IOException{owner();return store.scan();}
    private void requireSave() throws IOException {
        if(handle!=0&&(!nativeAdapter.canAutosave(handle)||!nativeAdapter.save(handle)))
            throw new IOException("Current project cannot be saved. It remains open and no project was switched.");
    }
    /** Save old project, open and verify new, persist selection, then close old.
        A failed candidate never becomes the active session or overwrites old data. */
    public ProjectManager.Project open(String id) throws IOException{
        owner();ProjectManager.Project candidate=store.open(id);
        if(id.equals(currentId)&&handle!=0)return candidate;
        requireSave();
        long next=0;
        try{
            next=nativeAdapter.open(candidate.scenePath);
            if(next==0||!nativeAdapter.canAutosave(next))throw new IOException("Project could not be loaded. Original file preserved.");
            store.rememberOpened(id);
        }catch(IOException|RuntimeException|LinkageError failure){
            if(next!=0)nativeAdapter.close(next);
            throw failure;
        }
        long previous=handle;
        handle=next;currentId=id;
        if(previous!=0)nativeAdapter.close(previous);
        return candidate;
    }
    public ProjectManager.Project create(String name) throws IOException{
        owner();return store.create(name);
    }
    public ProjectManager.Project duplicate(String id,String name) throws IOException{
        owner();if(id.equals(currentId))requireSave();
        return store.duplicate(id,name);
    }
    public ProjectManager.Project rename(String id,String name) throws IOException{
        owner();return store.rename(id,name);
    }
    /** Archives the active project only after its current native document is saved.
        It closes that handle and leaves the UI on Home. Restoration never opens it implicitly. */
    public ProjectManager.Project archive(String id) throws IOException{
        owner();boolean active=id.equals(currentId)&&handle!=0;
        if(active)requireSave();
        ProjectManager.Project p=store.archive(id);
        if(active){long previous=handle;handle=0;currentId=null;nativeAdapter.close(previous);}
        return p;
    }
    public ProjectManager.Project restore(String id) throws IOException{
        owner();return store.restore(id);
    }
    /** User-visible return to Home can close and persist the current document.
        A save failure leaves the native handle intact and reports an error. */
    public void closeSaved() throws IOException {
        owner();requireSave();closeAtShutdown();
    }
    /** Called only when the Activity/worker is being destroyed. Edits autosave in native.
        Host must use closeSaved on explicit user-driven switches; a process shutdown cannot stay open. */
    public void closeAtShutdown(){
        owner();if(handle!=0){long previous=handle;handle=0;currentId=null;nativeAdapter.close(previous);}
    }
}

