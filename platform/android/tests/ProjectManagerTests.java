package com.expstudio.triforge;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.Map;
import java.util.List;

public final class ProjectManagerTests {
    private static int checks;
    private static void check(boolean value,String what){
        checks++;if(!value)throw new AssertionError(what+" (check "+checks+")");
    }
    private interface Checked{void run() throws Exception;}
    private static void rejected(Checked action,String what)throws Exception{
        boolean failed=false;try{action.run();}catch(IOException|IllegalArgumentException|IllegalStateException expected){failed=true;}
        check(failed,what);
    }
    private static byte[] project(String entity){
        return ("TFSCENE 2\nNEXT 2\nSELECTION 1\nENTITIES 1\nE 1 0 \""+entity+"\" 0 0 0 0 0 0 1 1 1 0\n").getBytes(StandardCharsets.UTF_8);
    }
    private static void bytes(Path path,byte[] wanted,String what)throws Exception{
        check(Arrays.equals(Files.readAllBytes(path),wanted),what);
    }
    private static Path temp()throws IOException{return Files.createTempDirectory("triforge-project-test-");}
    private static void persistence()throws Exception{
        Path base=temp();ProjectManager store=new ProjectManager(base);
        check(store.scan().projects.isEmpty()&&store.migrateLegacy()==null,"fresh store");
        ProjectManager.Project p=store.create("Prvý svet 🌍");
        check(p.name.equals("Prvý svet 🌍")&&!p.archived&&Files.isRegularFile(p.scenePath),"create valid scene");
        check(new String(Files.readAllBytes(p.scenePath),StandardCharsets.UTF_8).equals("TFSCENE 2\nNEXT 1\nSELECTION 0\nENTITIES 0\n"),"empty TFSCENE contract");
        byte[] content=project("Model");Files.write(p.scenePath,content);
        ProjectManager.Project copy=store.duplicate(p.id,"Kópia");
        check(!copy.id.equals(p.id)&&!copy.scenePath.equals(p.scenePath),"separate durable project");
        bytes(copy.scenePath,content,"duplicate exact bytes");
        bytes(p.scenePath,content,"duplicate does not change original");
        Files.write(copy.scenePath,project("Edited"));bytes(p.scenePath,content,"independent editing");
        ProjectManager.Project renamed=store.rename(p.id,"Renamed");
        check(renamed.id.equals(p.id)&&renamed.name.equals("Renamed")&&renamed.scenePath.equals(p.scenePath),"rename only metadata");
        bytes(p.scenePath,content,"rename preserves scene bytes");
        store.rememberOpened(p.id);
        ProjectManager restarted=new ProjectManager(base);
        check(restarted.lastOpened().id.equals(p.id)&&restarted.list().size()==2,"restart state persisted");
        ProjectManager.Project archived=store.archive(p.id);
        check(archived.archived&&Files.isRegularFile(archived.scenePath)&&store.lastOpened()==null,"reversible archive");
        rejected(()->store.open(p.id),"archived cannot open");
        rejected(()->store.duplicate(p.id,"Other"),"archived cannot duplicate directly");
        store.restore(p.id);check(!store.open(p.id).archived,"restore active");
        bytes(p.scenePath,content,"archive restore exact bytes");
        check(store.list().size()==2,"archive never deletes");
    }
    private static void migration()throws Exception{
        Path base=temp();Path legacy=base.resolve("working.tfproj");byte[] old=project("Legacy");
        Files.write(legacy,old);ProjectManager store=new ProjectManager(base);
        ProjectManager.Project p=store.migrateLegacy();
        check(p!=null&&p.legacy&&Files.isRegularFile(legacy),"legacy copied, not moved");
        bytes(p.scenePath,old,"migration exact source bytes");bytes(legacy,old,"source intact");
        byte[] updated=project("Updated");Files.write(p.scenePath,updated);
        ProjectManager restarted=new ProjectManager(base);
        check(restarted.migrateLegacy().id.equals(p.id)&&restarted.list().size()==1,"migration idempotent on restart");
        bytes(p.scenePath,updated,"migration never overwrites new edits");bytes(legacy,old,"original unchanged");
        restarted.archive(p.id);
        check(restarted.migrateLegacy().archived&&restarted.list().size()==1,"archive does not resurrect migration");
        Path corrupt=temp();Path bad=corrupt.resolve("working.tfproj");
        Files.write(bad,new byte[]{0,1,2});
        ProjectManager.Project preserved=new ProjectManager(corrupt).migrateLegacy();
        bytes(preserved.scenePath,new byte[]{0,1,2},"corrupt legacy copied without data loss");
        bytes(bad,new byte[]{0,1,2},"corrupt legacy retained");
        Path oversized=temp();Path big=oversized.resolve("working.tfproj");Files.write(big,new byte[ProjectManager.MAX_PROJECT_BYTES+1]);
        ProjectManager tooBig=new ProjectManager(oversized);
        rejected(tooBig::migrateLegacy,"oversized legacy refused safely");
        check(Files.size(big)==ProjectManager.MAX_PROJECT_BYTES+1&&tooBig.list().isEmpty(),"oversized original preserved");
    }
    private static void pathSecurity()throws Exception{
        ProjectManager store=new ProjectManager(temp());
        for(String bad:new String[]{"../outside","/tmp/x","..","x\\y","a\nb","", "a\u0000b"})
            rejected(()->store.create(bad),"invalid project name rejected");
        for(String bad:new String[]{"../working.tfproj","/tmp","..","not-an-id",""}){
            rejected(()->store.open(bad),"invalid id rejected");
            rejected(()->store.archive(bad),"invalid archive id rejected");
        }
        ProjectManager.Project p=store.create("Safe");
        Path outside=Files.createTempFile("triforge-outside-test-","tfproj");Files.writeString(outside,"unchanged");
        Files.delete(p.scenePath);Files.createSymbolicLink(p.scenePath,outside);
        rejected(()->store.open(p.id),"scene symlink rejected");
        rejected(()->store.duplicate(p.id,"Bad"),"scene symlink never copied");
        check(store.scan().projects.isEmpty()&&store.scan().warnings.size()==1,"unsafe project warned not deleted");
        check(Files.readString(outside).equals("unchanged")&&Files.isSymbolicLink(p.scenePath),"outside symlink destination untouched");
        Path base=temp();Path badRoot=base.resolve("projects-v1");Files.createSymbolicLink(badRoot,outside);
        rejected(()->new ProjectManager(base),"unsafe root rejected");
        Path b=temp();ProjectManager manager=new ProjectManager(b);
        Files.createSymbolicLink(b.resolve("working.tfproj"),outside);
        rejected(manager::migrateLegacy,"unsafe legacy symlink rejected");
        check(Files.isSymbolicLink(b.resolve("working.tfproj"))&&Files.readString(outside).equals("unchanged"),"legacy target untouched");
        ProjectManager.Project a=manager.create("Meta");
        Path meta=a.scenePath.resolveSibling("project.meta");
        Files.writeString(meta,"bad metadata");
        check(manager.scan().warnings.size()==1&&Files.exists(a.scenePath),"bad metadata preserved with warning");
        rejected(()->manager.rename(a.id,"New"),"refuse overwrite of corrupt metadata");
        // Crash staging directories do not appear in scans or get deleted.
        Path pending=b.resolve("projects-v1/.pending-example");Files.createDirectory(pending);Files.writeString(pending.resolve("scene.tfproj"),"partial");
        check(manager.list().isEmpty()&&Files.exists(pending.resolve("scene.tfproj")),"staging preserved and hidden");
    }
    private static final class FakeNative implements ProjectSessionController.NativeAdapter{
        long next=1;
        Map<Long,Path> handles=new HashMap<>();
        boolean failSave;
        List<String> events=new ArrayList<>();
        @Override public long open(Path scene){long h=next++;handles.put(h,scene);events.add("open:"+h);return h;}
        @Override public boolean canAutosave(long h){
            try{return Files.readString(handles.get(h)).startsWith("TFSCENE");}catch(Exception bad){return false;}
        }
        @Override public boolean save(long h){events.add("save:"+h);return !failSave&&handles.containsKey(h);}
        @Override public void close(long h){events.add("close:"+h);handles.remove(h);}
    }
    private static void sessions()throws Exception{
        ProjectManager store=new ProjectManager(temp());FakeNative n=new FakeNative();
        ProjectSessionController controller=new ProjectSessionController(store,n);
        ProjectManager.Project a=controller.create("A"),b=controller.create("B"),bad=controller.create("Bad");
        Files.writeString(bad.scenePath,"invalid");
        controller.open(a.id);long old=controller.handle();check(old!=0&&controller.currentId().equals(a.id),"first project active");
        n.failSave=true;rejected(()->controller.open(b.id),"failed old save prevents switch");
        check(controller.handle()==old&&n.handles.size()==1&&store.lastOpened().id.equals(a.id),"failed save keeps original open");
        rejected(()->controller.duplicate(a.id,"Unsaved duplicate"),"duplicate active requires saved bytes");
        rejected(()->controller.archive(a.id),"archive active requires saved bytes");
        check(!store.get(a.id).archived,"failed archive no metadata change");
        n.failSave=false;
        rejected(()->controller.open(bad.id),"invalid native candidate refused");
        check(controller.handle()==old&&n.handles.size()==1&&store.lastOpened().id.equals(a.id),"candidate failure keeps old handle");
        check(Files.readString(bad.scenePath).equals("invalid"),"invalid candidate preserved");
        controller.open(b.id);long now=controller.handle();
        check(now!=old&&n.handles.size()==1&&store.lastOpened().id.equals(b.id),"switch successful");
        check(n.events.indexOf("save:"+old)<n.events.indexOf("open:"+now)&&
            n.events.indexOf("open:"+now)<n.events.indexOf("close:"+old),"save/open/close order");
        controller.archive(b.id);check(controller.handle()==0&&controller.currentId()==null&&n.handles.isEmpty()&&store.get(b.id).archived,"archive closes active saved project");
        controller.restore(b.id);controller.open(b.id);
        final boolean[] wrong={false};
        Thread t=new Thread(()->{try{controller.handle();}catch(IllegalStateException e){wrong[0]=true;}});
        t.start();t.join();check(wrong[0],"session handle owner-thread only");
        controller.closeSaved();check(controller.handle()==0&&n.handles.isEmpty(),"explicit saved close");
    }
    public static void main(String[] args)throws Exception{
        persistence();migration();pathSecurity();sessions();
        System.out.println("Project manager: "+checks+" checks passed (desktop JVM, mock native handles, real filesystem)");
    }
}

