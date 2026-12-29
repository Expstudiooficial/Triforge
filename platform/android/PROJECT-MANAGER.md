# TriForge Android named projects

The native Home / Projects workspace includes a durable project library, Java filesystem store, worker-side native session controller, native JNI adapter and localized ProjectPanel. See [host integration](PROJECT-HOST-INTEGRATION.md).

## Storage

Each project is a UUID directory inside the existing app-private files directory:

    projects-v1/<uuid>/project.meta
    projects-v1/<uuid>/scene.tfproj
    projects-v1/last-opened.id

Creation writes a valid empty TFSCENE v2 document. Open loads that file through the real native editor Session; duplicated scenes copy bytes from the saved source into a new directory, so edits are independent. Renaming changes only metadata. Archive/restore changes only metadata and is reversible: no recursive deletion, no user file removal. The editor's regular native autosave writes scene.tfproj; the same import/export commands still operate on the selected session. The source loader remains authoritative for scene validity. The 4 MiB project / 1,024 entities native mobile limits still apply.

Metadata and last-opened records are created and replaced through fresh files flushed before atomic rename. New/migrated/duplicated directories are completely staged before an atomic directory rename; interrupted staging files/directories preserve data and are not listed. Directory fsync is attempted but not guaranteed on every Android filesystem. No fallback to a non-atomic write. All IDs have canonical UUID spelling and all paths resolve under app-private files. Symlinks and unsafe files are rejected; names are independent of paths. Reads are bounded. Invalid metadata/scene paths are surfaced as preserved warnings, not deleted. Archive operations retain all original scenes and recovery files.

The previous app's `working.tfproj` is never deleted, moved, modified, or silently overwritten. First migration copies its bytes into a deterministic project ID. Later calls never overwrite an imported project; even its archived state is respected. This also preserves corrupt-but-bounded bytes for recovery. Oversized or unsafe legacy files remain untouched and migration reports an error. Do not initialize a new native Session on the old working.tfproj after introducing the manager.

## Safe switching

The worker-owned controller saves the old native session before opening another, verifies the candidate with the existing C++ Session::canAutosave() (new JNI getter only), then persists selection and closes the old handle. Failed saves or invalid candidates leave the original active. Active duplicates require a successful save. Archiving an active project saves first and closes the handle only after archive metadata is published. Explicit Close saves; Activity shutdown closes the handle, relying on the native per-edit autosave. Reopen checks the actual private file path rather than silently falling back to an old default. Existing app ID, signing/update strategy, project bytes and import/export are unchanged.

All file/session operations run on the app's single owner worker, not UI thread. The UI panel consumes a worker-built snapshot and routes actions back to the host. Project names and other disk content are data and are not passed to any AI service.

## Tests

Desktop JVM uses the real filesystem and a mock native-handle adapter; no Android runtime or API requests required.

    javac -d /tmp/tf-project-test \
      app/src/main/java/com/expstudio/triforge/ProjectManager.java \
      app/src/main/java/com/expstudio/triforge/ProjectSessionController.java \
      tests/ProjectManagerTests.java
    java -cp /tmp/tf-project-test com.expstudio.triforge.ProjectManagerTests

68 checks passed on OpenJDK 21 with Java 17 source and bytecode targets. They cover migration bytes, restart, duplicate independence, held scene content, rename, archive/restore, malformed names/IDs, symlinks, invalid metadata, preserved partial stages, candidate failure, save failure, save/open/close order and wrong-thread handle access. Android UI/NDK build and physical-device tests remain necessary. The project picker is integrated into the native app; device validation remains necessary.

