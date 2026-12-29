# HDR emissive materials and Neon Studio (M1)

Integrated released Muse v0.9 runtime post-processing and emissive materials
as part of engine development. This uses the actual runtime renderer; not a new
procedural mockup or an image generator.

- Inspector material has linear HDR emissive RGB and intensity, applied as
  normal undoable draft edits. Non-neutral emissive materials save editor
  TFSCENE 4 and export runtime v2 emissive/emissive_intensity. Old v1-v3
  editor files load; physics-only TFSCENE 3 remains unchanged, and neutral
  scenes retain v1 runtime export. Reject negative, nonfinite or overflowing
  emission values.
- Preview Post effects menu: Bloom, threshold/intensity, FXAA, vignette,
  saturation and contrast. Effects are transient preview settings, not
  serialized game-quality settings. Draft remains neutral for speed.
  Settings participate in the frame-cache key; diagnostics truthfully show
  when actual HDR/post processing ran. Existing preview renderer plugin ABI
  remains unchanged; optional post settings apply to built-in renderer.
- Neon Studio original editable preset: dark stage, three HDR emissive spheres,
  strips, separate colored point lights, and backdrop. Load requires explicit
  confirmation; Cancel retains current scene. Enables actual bloom/FXAA and
  vignette for the preview. The colored floor illumination comes from
  authored point lights, not reflective GI or ray tracing.
- Actual authored scene `samples/neon-studio.tfscene.json` loads through
  v0.9 contract with 16 entities and zero warnings.

## Measured

Actual released runtime v0.9 rebuilt from source on Linux. At 640×480,
switching bloom on changed **53,916 pixels**; 38,907 brightened by the test's
threshold. HDR flag and post flag true, FXAA/vignette changes verified;
turning off post restores exact direct-render bytes. Emissive edit and undo
restore exact rendered bytes; TFSCENE 4 save/reload and v2 runtime load match.
Actual ImGui pointer tests: Neon Studio Cancel/Load, Bloom and FXAA controls.
Eleven C++ test executables pass against v0.9, plus 208-key localization test;
native host TU compiles with exact v0.9 headers. Direct compiler tests only
on Nexo machine: CMake and actual X11 unavailable, so combined CTest
working-directory fix and refreshed native smoke are not independently
verified here. CPU screenshot is actual renderer output. Hardware GPU,
Windows/Android and Unreal-level fidelity are not claimed.
