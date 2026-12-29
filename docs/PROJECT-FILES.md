# Project files and unsaved edits (M1)

- A saved document baseline compares actual entities (including all transforms,
  components and hierarchy), not selection or undo stack. Undoing back to the
  saved scene clears the dirty marker. Initial sample starts with a baseline.
- Save and runtime export serialize into a unique sibling staging directory and
  replace the destination only after the stream closes successfully. No
  truncation of the old destination during serialization. Failed transactions
  clean up their stage; directories and symlink destinations are rejected.
  This is not a power-loss/fsync guarantee; Windows rename behavior remains
  unverified.
- Inspector drafts must be applied or reset before saving. Loading with unsaved
  edits or an unapplied draft requests confirmation; Cancel changes nothing;
  failed parsing preserves the original document. Successful loads reset draft,
  gizmo, undo history and baseline. Loading Material Studio remains explicit.
- Native window-close interception and draft persistence across selection
  changes are future work (do not assume that closing the app saves a project).

Measured Linux g++ C++20: project_files_tests and project_files_ui_smoke pass.
Actual UI pointer tests cover save, dirty marker, cancel/confirm discard and
unapplied draft protection. Existing workspace export, Material Studio,
viewport picking and gizmo UI click/drag regression tests pass. No Windows or
Android file-system test performed.
