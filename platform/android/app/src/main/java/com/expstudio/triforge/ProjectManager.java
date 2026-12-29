package com.expstudio.triforge;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.channels.FileChannel;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.CodingErrorAction;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.ArrayList;
import java.util.Base64;
import java.util.Comparator;
import java.util.Collections;
import java.util.List;
import java.util.UUID;
import java.util.regex.Pattern;

/** App-private, worker-only named project store. No recursive deletion, network or external paths. */
public final class ProjectManager {
    public static final int MAX_PROJECT_BYTES=4*1024*1024;
    private static final int MAX_META_BYTES=1024,MAX_PROJECTS=2048;
    private static final Object LOCK=new Object(); // serialize app-process metadata transactions
    private static final Pattern ID=Pattern.compile("[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}");
    private static final String LEGACY_ID=UUID.nameUUIDFromBytes("TriForge:legacy-working.tfproj:v1".getBytes(StandardCharsets.UTF_8)).toString();
    private static final byte[] EMPTY="TFSCENE 2\nNEXT 1\nSELECTION 0\nENTITIES 0\n".getBytes(StandardCharsets.UTF_8);
    private final Path files,root;
    public static final class Project {
        public final String id,name;
        public final Path scenePath;
        public final boolean archived,legacy;
        public final long createdAt,updatedAt;
        private Project(String id,String name,Path scenePath,boolean archived,boolean legacy,long createdAt,long updatedAt){
            this.id=id;this.name=name;this.scenePath=scenePath;this.archived=archived;this.legacy=legacy;this.createdAt=createdAt;this.updatedAt=updatedAt;
        }
    }
    public static final class Scan {
        public final List<Project> projects;
        public final List<String> warnings;
        Scan(List<Project> p,List<String> warnings){this.projects=Collections.unmodifiableList(new ArrayList<>(p));this.warnings=Collections.unmodifiableList(new ArrayList<>(warnings));}
    }
    public ProjectManager(Path filesDir) throws IOException {
        synchronized(LOCK){
            files=filesDir.toRealPath();
            if(!Files.isDirectory(files,LinkOption.NOFOLLOW_LINKS))throw new IOException("App storage unavailable");
            root=files.resolve("projects-v1");
            if(!Files.exists(root,LinkOption.NOFOLLOW_LINKS))Files.createDirectory(root);
            requireDirectory(root);
        }
    }
    public static String validateName(String raw){
        if(raw==null)throw new IllegalArgumentException("Project name is required");
        String name=raw.trim();
        if(name.isEmpty()||name.codePointCount(0,name.length())>80||name.equals(".")||name.equals(".."))
            throw new IllegalArgumentException("Enter a project name of 1–80 characters");
        for(int i=0;i<name.length();){
            int cp=name.codePointAt(i);i+=Character.charCount(cp);
            if(Character.isISOControl(cp)||Character.getType(cp)==Character.FORMAT||
                    Character.getType(cp)==Character.SURROGATE||cp=='/'||cp=='\\')
                throw new IllegalArgumentException("Project name contains unsupported characters");
        }
        if(name.getBytes(StandardCharsets.UTF_8).length>320)throw new IllegalArgumentException("Project name is too long");
        return name;
    }
    private static void validateId(String id){
        if(id==null||!ID.matcher(id).matches())throw new IllegalArgumentException("Invalid project ID");
    }
    private static void requireDirectory(Path p) throws IOException{
        if(!Files.isDirectory(p,LinkOption.NOFOLLOW_LINKS)||Files.isSymbolicLink(p))
            throw new IOException("Project directory is unavailable or unsafe");
    }
    private Path dir(String id) throws IOException{
        validateId(id);requireDirectory(root);
        Path path=root.resolve(id);requireDirectory(path);return path;
    }
    private static void requireFile(Path path) throws IOException{
        if(!Files.isRegularFile(path,LinkOption.NOFOLLOW_LINKS)||Files.isSymbolicLink(path))
            throw new IOException("Project file is unavailable or unsafe");
    }
    private static byte[] readBounded(Path path,int cap,boolean allowEmpty) throws IOException{
        requireFile(path);
        try(FileChannel c=FileChannel.open(path,StandardOpenOption.READ,LinkOption.NOFOLLOW_LINKS)){
            if(c.size()>cap)throw new IOException("Project file exceeds size limit");
            ByteArrayOutputStream out=new ByteArrayOutputStream();
            ByteBuffer b=ByteBuffer.allocate(8192);
            int n;
            while((n=c.read(b))!=-1){
                if(n==0)continue;
                if(out.size()>cap-n)throw new IOException("Project file exceeds size limit");
                out.write(b.array(),0,n);b.clear();
            }
            if(!allowEmpty&&out.size()==0)throw new IOException("Project file is empty");
            return out.toByteArray();
        }
    }
    private static String text(byte[] bytes) throws IOException {
        try{return StandardCharsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT)
                .onUnmappableCharacter(CodingErrorAction.REPORT).decode(ByteBuffer.wrap(bytes)).toString();}
        catch(CharacterCodingException e){throw new IOException("Project metadata is not valid UTF-8");}
    }
    private static void forceDirectory(Path dir){
        // Atomic rename is required; directory fsync is best-effort across Android filesystems.
        try(FileChannel c=FileChannel.open(dir,StandardOpenOption.READ)){c.force(true);}
        catch(IOException|UnsupportedOperationException ignored){}
    }
    private static void writeNew(Path path,byte[] data) throws IOException{
        requireDirectory(path.getParent());
        try(FileChannel c=FileChannel.open(path,StandardOpenOption.CREATE_NEW,StandardOpenOption.WRITE,LinkOption.NOFOLLOW_LINKS)){
            ByteBuffer b=ByteBuffer.wrap(data);
            while(b.hasRemaining())c.write(b);
            c.force(true);
        }
    }
    private static void writeAtomic(Path target,byte[] bytes) throws IOException{
        Path parent=target.getParent();requireDirectory(parent);
        if(Files.exists(target,LinkOption.NOFOLLOW_LINKS))requireFile(target);
        Path stage=parent.resolve(".temp-"+UUID.randomUUID());
        writeNew(stage,bytes);
        Files.move(stage,target,StandardCopyOption.ATOMIC_MOVE,StandardCopyOption.REPLACE_EXISTING);
        forceDirectory(parent);
    }
    private static byte[] metadata(Project p){
        String n=Base64.getEncoder().encodeToString(p.name.getBytes(StandardCharsets.UTF_8));
        return ("TFPROJECT 1\n"+n+"\n"+p.createdAt+"\n"+p.updatedAt+"\n"+
                (p.archived?"1":"0")+"\n"+(p.legacy?"1":"0")+"\n").getBytes(StandardCharsets.UTF_8);
    }
    private Project read(String id) throws IOException{
        Path folder=dir(id);
        String[] parts=text(readBounded(folder.resolve("project.meta"),MAX_META_BYTES,false)).split("\n",-1);
        if(parts.length!=7||!parts[0].equals("TFPROJECT 1")||!parts[6].isEmpty())throw new IOException("Project metadata invalid");
        try{
            byte[] nameBytes=Base64.getDecoder().decode(parts[1]);
            String name=validateName(text(nameBytes));
            if(!name.equals(text(nameBytes)))throw new IllegalArgumentException();
            long created=Long.parseLong(parts[2]),updated=Long.parseLong(parts[3]);
            if(created<0||updated<created||!parts[4].matches("[01]")||!parts[5].matches("[01]"))
                throw new IllegalArgumentException();
            boolean archived=parts[4].equals("1"),legacy=parts[5].equals("1");
            if(legacy!=id.equals(LEGACY_ID))throw new IllegalArgumentException();
            Path scene=folder.resolve("scene.tfproj");requireFile(scene);
            if(Files.size(scene)>MAX_PROJECT_BYTES)throw new IOException("Project scene exceeds mobile storage limit");
            return new Project(id,name,scene,archived,legacy,created,Math.max(updated,Files.getLastModifiedTime(scene,LinkOption.NOFOLLOW_LINKS).toMillis()));
        }catch(IllegalArgumentException e){throw new IOException("Project metadata invalid");}
    }
    public Scan scan() throws IOException{
        synchronized(LOCK){
            requireDirectory(root);
            List<Project> result=new ArrayList<>();List<String> warnings=new ArrayList<>();
            int visited=0;
            try(DirectoryStream<Path> paths=Files.newDirectoryStream(root)){
                for(Path p:paths){
                    if(++visited>MAX_PROJECTS*2){warnings.add("Project scan limit reached; remaining entries preserved.");break;}
                    String id=p.getFileName().toString();
                    if(!ID.matcher(id).matches())continue; // staged/crash files or unknown content kept
                    try{result.add(read(id));}
                    catch(IOException|IllegalArgumentException e){warnings.add("Unreadable project preserved: "+id);}
                }
            }
            result.sort(Comparator.comparingLong((Project p)->p.updatedAt).reversed().thenComparing(p->p.id));
            return new Scan(result,warnings);
        }
    }
    /** Includes archived projects so they remain recoverable. */
    public List<Project> list() throws IOException{return scan().projects;}
    public Project open(String id) throws IOException{
        synchronized(LOCK){Project p=read(id);if(p.archived)throw new IOException("Restore the archived project before opening");return p;}
    }
    public Project get(String id) throws IOException {synchronized(LOCK){return read(id);}}
    private void checkCapacity() throws IOException{
        requireDirectory(root);int n=0;
        try(DirectoryStream<Path> paths=Files.newDirectoryStream(root)){
            for(Path p:paths){if(ID.matcher(p.getFileName().toString()).matches()&&++n>=MAX_PROJECTS)throw new IOException("Project storage limit reached");}
        }
    }
    private Project publish(String id,String name,byte[] scene,boolean legacy) throws IOException{
        validateId(id);name=validateName(name);
        if(scene==null||scene.length>MAX_PROJECT_BYTES||(!legacy&&scene.length==0))throw new IOException("Invalid project size");
        checkCapacity();
        Path destination=root.resolve(id);
        if(Files.exists(destination,LinkOption.NOFOLLOW_LINKS))throw new IOException("Project ID already exists");
        Path stage=root.resolve(".pending-"+UUID.randomUUID());Files.createDirectory(stage);
        long now=Math.max(0,System.currentTimeMillis());
        Project p=new Project(id,name,destination.resolve("scene.tfproj"),false,legacy,now,now);
        // Build complete directory before making it visible to the project picker.
        // Leave any partially created staging directory intact if interrupted.
        writeNew(stage.resolve("scene.tfproj"),scene);
        writeNew(stage.resolve("project.meta"),metadata(p));
        forceDirectory(stage);
        Files.move(stage,destination,StandardCopyOption.ATOMIC_MOVE);
        forceDirectory(root);
        return read(id);
    }
    public Project create(String name) throws IOException{
        synchronized(LOCK){return publish(UUID.randomUUID().toString(),name,EMPTY,false);}
    }
    public Project duplicate(String id,String name) throws IOException{
        synchronized(LOCK){
            Project source=read(id);
            if(source.archived)throw new IOException("Restore the archived project before duplication");
            return publish(UUID.randomUUID().toString(),name,readBounded(source.scenePath,MAX_PROJECT_BYTES,false),false);
        }
    }
    private Project update(String id,String name,Boolean archived) throws IOException{
        Project old=read(id);
        long now=Math.max(old.updatedAt,System.currentTimeMillis());
        Project next=new Project(id,name==null?old.name:validateName(name),old.scenePath,
                archived==null?old.archived:archived,old.legacy,old.createdAt,now);
        writeAtomic(dir(id).resolve("project.meta"),metadata(next));
        return read(id);
    }
    public Project rename(String id,String name) throws IOException{
        synchronized(LOCK){return update(id,validateName(name),null);}
    }
    /** Reversible archive: keeps every project byte, including recovery files. */
    public Project archive(String id) throws IOException{
        synchronized(LOCK){return update(id,null,true);}
    }
    public Project restore(String id) throws IOException{
        synchronized(LOCK){return update(id,null,false);}
    }
    /** Legacy source is never moved, deleted, truncated or overwritten. Migration is idempotent. */
    public Project migrateLegacy() throws IOException{
        synchronized(LOCK){
            requireDirectory(root);
            Path dest=root.resolve(LEGACY_ID);
            if(Files.exists(dest,LinkOption.NOFOLLOW_LINKS))return read(LEGACY_ID);
            Path old=files.resolve("working.tfproj");
            if(!Files.exists(old,LinkOption.NOFOLLOW_LINKS))return null;
            byte[] bytes=readBounded(old,MAX_PROJECT_BYTES,true);
            return publish(LEGACY_ID,"Recovered working project",bytes,true);
        }
    }
    public Project lastOpened() throws IOException{
        synchronized(LOCK){
            requireDirectory(root);Path marker=root.resolve("last-opened.id");
            if(!Files.exists(marker,LinkOption.NOFOLLOW_LINKS))return null;
            String id=text(readBounded(marker,64,false)).trim();
            validateId(id);
            Project p=read(id);
            return p.archived?null:p;
        }
    }
    public void rememberOpened(String id) throws IOException{
        synchronized(LOCK){open(id);writeAtomic(root.resolve("last-opened.id"),(id+"\n").getBytes(StandardCharsets.UTF_8));}
    }
}

