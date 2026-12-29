# Persistent physics authoring — agreed runtime contract v2

The inspector now supports permanent Physics body components on root scene
entities: static/dynamic body, mass, restitution, friction, gravity scale,
use gravity, box/sphere/capsule world-unit dimensions, offset, and trigger.
Enabling physics on a plane initializes a thin static box, while a sphere
initializes a sphere collider. Other fields use v2 contract defaults. These
are editable draft values; Apply changes commits one validated undo step.
Collider dimensions are independent of entity scale/rotation. Child entities
cannot carry physics; create/reparent/edit/load/export all enforce this.

## Data compatibility

- Old TFSCENE v1/v2 editor files continue to load. If no physics is present,
  saves retain their previous TFSCENE 2 encoding and runtime exports use v1.
- Projects with physics (and no non-neutral emissive material) save TFSCENE 3 with a new component mask bit and
  checked fields; earlier editor versions reject v3 rather than dropping data.
  Loading is transactional; malformed/invalid physics leaves the source
  document intact. Undo/redo, duplicates, save/load and runtime JSON v2
  preserve all component values. Remove physics to return to v1 export unless using other v2 fields. HDR Studio adds TFSCENE 4 only for authored emission; see HDR-STUDIO.md.
- Runtime v2 export is exactly Muse's agreed snake_case contract at
  f67d9007f4d99da5053f43fb13954fc57f061d7a, including explicit collider data.
  Requires TriForge runtime that supports the v2 physics loader (v0.8+).
- Play uses the **actual v2 runtime scene loader** and its physics bodies
  when any authored physics exists; no implicit bodies in that mode.
  Old scenes without physics retain the clearly labeled primitive fallback.
  Only root dynamic bodies move; static colliders/trigger metadata are kept.
  Stop discards temporary transforms, preserving the original file.
  External glTF preview remains blocked until rooted asset policy.

## Verified

Built actual released v0.8 runtime sources including loader from f67d9007.
Editor-authored `samples/v2-physics-authored.tfscene.json` loads with 3 bodies
(static ground, dynamic cube from 3m, static capsule trigger). Verified all
mapped fields, exact native project roundtrip, root rule and invalid mass
rejection, undo restore, old scene v1 export loads. Play drove actual physics
solver to y=0.4995m, then Stop preserved authored document exactly.
Actual ImGui pointer toggle/apply/undo independently loads one v2 body with
Muse's loader. Fourteen C++ test executables passed, including existing
document, export, camera-independent viewport, picking, gizmos, localization,
quality, plugin, project and physics preview suites on v0.8.
Windows and Android remain unverified; native window was previously verified
by Muse for an earlier combined build, not this new component release.
