# TriForge Runtime Scene Interchange Contract v1

Runtime / editor interchange specification.
Status: v2 (2026-12-29) adds the optional `physics`, `particles`, `terrain`, `audio`, `animation` and `script` components plus material emissive fields; v1 files load unchanged. Changes require a version bump and release notes; never silently break v1 fields.

## Purpose

The editor and runtime exchange scenes through this contract only. The editor must not depend on runtime internals, and the runtime must not depend on editor document internals. If a field is not in this contract, the runtime may ignore it.

## Conventions

- Encoding: UTF-8 JSON, one scene per file, extension `.tfscene.json`.
- Coordinates: right-handed, Y up, units in meters. Camera looks along local -Z.
- Rotations: Euler angles in degrees, order XYZ, applied as R = Rx * Ry * Rz in column-vector convention. Runtime converts to quaternion/matrix internally.
- Colors: linear RGB floats in [0,1] unless noted. No sRGB values in scene files.
- IDs: stable unsigned 64-bit integers, unique per scene, never reused within a scene file. `0` means none/root parent.
- Determinism: entities sorted by `id` ascending on export. Floats written with enough precision to round-trip (at least 6 decimal digits).
- Unknown fields: ignored by runtime in v1. In v2, unknown fields inside v2 components (and inside `material`) are load errors, as are wrong types and out-of-range values — never silent clamps, so editor authoring mistakes surface at load time. Unknown component types: ignored with a warning, scene still loads (both versions). A v2 component in a version 1 file is a load error, and so is a duplicated v2 component on one entity.
- Relative asset paths (glTF, terrain heightmap, audio wav, script file) resolve against the scene file's directory; absolute paths are rejected.
- Missing optional fields: defaults below apply.

## Schema

```json
{
  "format": "triforge-scene",
  "version": 1,
  "name": "SampleScene",
  "entities": [
    {
      "id": 1,
      "parent": 0,
      "name": "MainCamera",
      "transform": {
        "position": [0.0, 1.6, 6.0],
        "rotation_euler_deg": [0.0, 0.0, 0.0],
        "scale": [1.0, 1.0, 1.0]
      },
      "components": {
        "camera": { "fov_y_deg": 60.0, "near": 0.1, "far": 1000.0 }
      }
    },
    {
      "id": 2,
      "parent": 0,
      "name": "Sun",
      "transform": {
        "position": [0.0, 10.0, 0.0],
        "rotation_euler_deg": [-50.0, -30.0, 0.0],
        "scale": [1.0, 1.0, 1.0]
      },
      "components": {
        "light": {
          "type": "directional",
          "color": [1.0, 0.95, 0.9],
          "intensity": 3.0
        }
      }
    },
    {
      "id": 3,
      "parent": 0,
      "name": "Cube",
      "transform": {
        "position": [0.0, 0.5, 0.0],
        "rotation_euler_deg": [0.0, 30.0, 0.0],
        "scale": [1.0, 1.0, 1.0]
      },
      "components": {
        "mesh": { "kind": "cube" },
        "material": {
          "albedo": [0.8, 0.2, 0.15],
          "roughness": 0.5,
          "metallic": 0.0
        }
      }
    }
  ]
}
```

## Components in v1

### transform (every entity, optional in file)
- `position`: [x,y,z], default [0,0,0]
- `rotation_euler_deg`: [x,y,z], default [0,0,0]
- `scale`: [x,y,z], default [1,1,1]. Zero scale is allowed; runtime must not crash.

### camera
- `fov_y_deg`: default 60, valid (1, 179)
- `near`: default 0.1, must be > 0
- `far`: default 1000, must be > near
- At most one active camera is used for rendering: the first camera entity by id, unless a future version adds an explicit active flag.

### light
- `type`: "directional" | "point"
- `color`: linear RGB, default [1,1,1]
- `intensity`: default 1.0, >= 0
- Directional light direction is the entity's local -Z after world transform.
- Point light uses entity world position. `range` optional, default 10.

### mesh
- `kind`: "cube" | "plane" | "sphere" | "gltf"
- For `gltf`: `path` is a project-relative asset path, e.g. "assets/models/hero.glb". Absolute paths are rejected.
- Plane is XZ ground plane, 1x1 meters before scale, normal +Y.
- Sphere radius 0.5 before scale.

### material
- `albedo`: linear RGB, default [0.8,0.8,0.8]
- `roughness`: [0,1], default 0.5
- `metallic`: [0,1], default 0.0
- Texture fields are reserved for v2; do not emit them in v1 exports.
- v2 only: `emissive`: linear RGB, each component >= 0, values > 1 allowed (HDR, for bloom), default [0,0,0]; `emissive_intensity`: >= 0, default 1.0. Renderers add `emissive * emissive_intensity` to the shaded color. Emissive fields in a version 1 file are a load error. In v2 the whole material is strict: unknown fields, wrong types, `albedo` outside [0,1], and `roughness`/`metallic` outside [0,1] are load errors (v1 keeps warn-and-clamp). A scene `material` on a glTF entity overrides the imported material, emissive included.

### physics (v2 only)
Root entities only: a `physics` component on an entity with a `parent` is a load error, and so is `physics` in a version 1 file. Collider dimensions are world units; entity scale/rotation are not composed into the collider (box = world AABB, capsule = vertical). Author ground as a thin static box; there is no native plane collider. Unknown fields, wrong types and out-of-range values are load errors, never silent clamps.

- `body`: "static" | "dynamic", default "dynamic". No kinematic until implemented.
- `mass`: default 1.0; must be > 0 for dynamic bodies.
- `restitution`: [0,1], default 0.2. `friction`: >= 0, default 0.5.
- `gravity_scale`: default 1.0. `use_gravity`: boolean, default true.
- `collider.kind`: "box" | "sphere" | "capsule", default "box".
- `collider.half_extents`: [x,y,z] each > 0, default [0.5,0.5,0.5] (box).
- `collider.radius`: > 0, default 0.5 (sphere/capsule).
- `collider.half_height`: >= 0, default 0.5 (capsule; segment -half_height..+half_height in Y, swept by radius).
- `collider.offset`: [x,y,z] world axes, default [0,0,0].
- `collider.is_trigger`: boolean, default false. Triggers report contacts, never resolve.

Sample: `samples/physics-v2.tfscene.json`. Load result reports `physicsBodyCount`.

### particles (v2 only)
CPU particle emitter at the entity's world position. All fields optional; defaults are the runtime emitter defaults. Colors are linear RGB, components >= 0, values > 1 allowed (HDR).

- `rate`: particles/second, >= 0, default 60. `lifetime`: seconds, > 0, default 1.2. `lifetime_jitter` / `speed_jitter`: [0,1], default 0.3.
- `speed`: initial speed, >= 0, default 3. `direction`: cone axis [x,y,z], non-zero, default [0,1,0]. `spread_deg`: cone half-angle [0,180], default 18.
- `gravity_factor`: finite (1 = full gravity, 0 = floaty, negative = rises), default 0.35. `drag`: >= 0, default 0.4.
- `color_start` / `color_end`: defaults [1,0.62,0.18] / [0.25,0.06,0.02]. `alpha_start` / `alpha_end`: [0,1], defaults 0.95 / 0.
- `size_start` / `size_end`: >= 0, defaults 0.09 / 0.02. `max_particles`: integer [1,1000000], default 2048. `emitting`: boolean, default true.

Load result reports `particleEmitterCount`.

### terrain (v2 only)
Heightfield patch centered on the entity origin in XZ, square `size` x `size` meters. Terrain provides the entity's mesh (with height/slope vertex colors), so `terrain` and `mesh` on the same entity conflict and are a load error. A `material` component applies regardless of component order in the file. The loaded heightmap is exposed to the host for ground-height queries.

Procedural form (seeded value-noise fBm, heights in [0, `height_scale`], settling to 0 at the rim):
- `seed`: integer [0,4294967295], default 1. `resolution`: grid samples per side, integer [2,513], default 97.
- `size`: > 0, default 40. `height_scale`: >= 0, default 4.

Heightmap-file form: `{"heightmap": "assets/height.ppm", "size": 40, "height_scale": 4}` — PPM/TGA image, luminance scaled by `height_scale`; path is scene-relative (absolute = load error, unreadable = load error). `seed`/`resolution` together with `heightmap` are a load error. The image must be at least 2x2.

Load result reports `terrainCount`.

### audio (v2 only)
One sound source; the clip is synthesized or loaded at scene load. Fields that do not apply to the chosen `kind` are load errors (e.g. `frequency` on a wav).

- `kind`: "tone" | "noise" | "wav", default "tone".
- tone: `frequency` > 0 Hz, default 440; `duration` (0,600] seconds, default 1; `waveform`: "sine" | "square" | "sawtooth" | "triangle", default "sine".
- noise: `duration` as above; `seed`: integer >= 0, default 1; `lowpass`: (0,1], 1 = white noise, default 1.
- wav: `path` required, scene-relative WAV file (absolute = load error, unreadable/invalid = load error); `duration` must not be set.
- Playback: `volume` [0,8], default 1; `pan` [-1,1], default 0; `pitch` > 0, default 1; `loop`: boolean, default false; `positional`: boolean, default false (attenuate/pan by world position); `min_distance` >= 0, default 1; `max_distance` > `min_distance`, default 50; `playing` / `autoplay`: boolean, default false — both may be set only if they agree.

Load result reports `audioSourceCount` and owns the clip library the sources reference.

### animation (v2 only)
Plays one of the runtime's built-in procedural clips on the entity's transform. Fields that do not apply to the chosen clip are load errors.

- `clip`: required, "bounce" | "spin" | "orbit".
- `duration`: > 0 seconds; defaults bounce 1, spin 2, orbit 4. `loop_mode`: "loop" | "once" | "ping_pong", default "loop". `speed`: finite non-zero (negative = reverse), default 1. `playing`: boolean, default true.
- bounce: `height` >= 0, default 1 (position y 0 -> height -> 0 with squash-and-stretch; authored as an offset from a parent if a base height is needed, since the clip drives local position absolutely).
- spin: `revolutions` non-zero (negative reverses), default 1; `axis`: non-zero [x,y,z], default [0,1,0].
- orbit: `radius` > 0, default 2; `height`: finite Y offset, default 0 (circle in XZ, driven absolutely like bounce).

Load result reports `animationCount` and owns the clip library the players reference.

### script (v2 only)
TriForge script (`.tfs` language) attached to the entity; exactly one of:
- `source`: inline script text, non-empty, or
- `path`: scene-relative script file (absolute = load error, unreadable/empty = load error).

Optional `name` (label used in error messages) and `instruction_budget`: integer [1,10000000], default 100000 (max AST nodes per top-level run / callback).

Load result reports `scriptCount`.

Full sample exercising every v2 component: `samples/full-v2.tfscene.json`.

## Validation the runtime performs

- Reject: wrong `format`, unsupported `version` (1 and 2 supported), duplicate ids, parent id that does not exist, parent cycles, non-finite numbers, absolute asset paths (glTF, terrain heightmap, audio wav, script), invalid/non-root/v1 `physics`, any v2 component (`physics`/`particles`/`terrain`/`audio`/`animation`/`script`) or material emissive field in a v1 file, duplicate v2 components, `mesh`+`terrain` on one entity, and any unknown field / wrong type / out-of-range value inside a v2 component or a v2 `material` (see above).
- Warn and continue: unknown top-level fields and unknown component types, missing name (runtime generates `Entity_<id>`), and in v1 only, clamped roughness/metallic.
- Load result must be observable: entity count, camera found or not, light count, warnings list, plus v2 counts (`physicsBodyCount`, `particleEmitterCount`, `terrainCount`, `audioSourceCount`, `animationCount`, `scriptCount`). M0 acceptance uses these numbers.

## Editor obligations

- Export sorted by id, stable ids across save/load, undo/redo must not renumber ids.
- Editor document may store extra authoring data outside this file; exported `.tfscene.json` contains only contract fields.
- When the editor adds a component the runtime does not know, it must notify the user it will be ignored at runtime, not silently drop it.

## M0 acceptance

1. Editor exports a scene with camera + directional light + cube + ground plane.
2. Runtime loads it, reports counts with zero errors, renders one frame (software rasterizer in M0), and reports render time and image size.
3. Changing cube position/rotation in the editor and re-exporting visibly changes the rendered frame.
