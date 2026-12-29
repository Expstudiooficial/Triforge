# MainActivity integration

The integrated MainActivity owns the Home/editor navigation. The ProjectPanel routes actual actions into one serialized owner worker. The following describes the host contract for maintainers.

Add worker-owned fields:

    private ProjectManager projectManager;
    private ProjectSessionController projectController;

Replace startup's old `NativeSession.open(getFilesDir()/working.tfproj)` with a task on the **existing** worker. Initialize `projectManager = new ProjectManager(getFilesDir().toPath())`; `projectController = new ProjectSessionController(projectManager, new NativeProjectAdapter())`. Attempt `projectManager.migrateLegacy()`; show a preservation warning if it fails, do not delete the original. Attempt `lastOpened()`, otherwise use the migrated project (unless archived), or an existing unarchived project from scan. If there is no project on a fresh install, stay on Home; don't create or open a fake project. Use `projectController.open(id)` for the optional restored project and mirror `handle = projectController.handle()` on the worker. If candidate invalid, preserve it and show Home with the available project picker. Update the UI using selected project id/name, never a path.

Bind the Home project action to a worker scan; post the returned `ProjectManager.Scan` to UI then call:

    ProjectPanel.show(this, scan, currentProjectId(), actions);

Implement the ProjectPanel.Actions callbacks as owner-worker jobs. All state changes, agent actions, renderer captures and project operations must share the same existing serial worker, checking `busy` before enqueue. Disable project switches while remote tool operations are active; cancel/end the agent before replacing its handle. Each job should post a success/error update back to the UI (never open editor after a failed switch).

    create(name): project = controller.create(name); project = controller.open(project.id);
    open(id):     project = controller.open(id);
    rename(id,name): project = controller.rename(id,name);
    duplicate(id,name): project = controller.duplicate(id,name);
    archive(id): project = controller.archive(id);
    restore(id): project = controller.restore(id);

After every job, mirror `handle = projectController.handle()` (including on failure), fetch the active project's actual name if `currentId() != null`, and refresh the worker scan for Home. Clear stale inspector selection/frame when the handle is zero. Only start `capture(quality)` if handle != 0. Open the editor page on successful create/open; rename/duplicate/archive/restore stay on Home/project picker. On archive of active project, the controller owns the closing operation; do not close again or call NativeSession on the now-invalid handle. Duplicate and archive use actual save gates; messages must not imply a failed operation was successful.

The editor's current Save/Open-file/Export/preset actions continue operating on selected `handle`. To create from a template, create/open a fresh named project then apply the native preset; confirm before replacing an existing scene. For SAF import into a new project, create/open a new project then call NativeSession.importProject, report false as a rejected import. Never change the path to outside the app folder; native import still accepts bounded external bytes from SAF, not a local filesystem path.

In onDestroy's worker task, call `projectController.closeAtShutdown()` once if initialized, then set `handle=0`; remove the direct NativeSession.close path that would double-close. Keep the existing worker lifecycle and agent-panel shutdown. A failed native save while explicitly switching must leave the previous project active; do not fake a replacement or fall back to working.tfproj.

