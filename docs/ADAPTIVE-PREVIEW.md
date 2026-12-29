# Auto preview quality

Nexo's runtime extension `../extensions/adaptive-quality` introduces
a dependency-free adaptive-quality policy. If the sibling extension is present
at configure time, the native editor exposes **Auto** alongside Draft, Balanced,
High. If building a subset without the extension, manual quality remains
available; no fake Auto option. Set TRIFORGE_ADAPTIVE_QUALITY_DIR if needed.

Auto starts Balanced and targets a 33.3ms frame-loop budget. It uses actual
fresh native rendering-and-present wall duration (not GPU timer values; driver
may be software OpenGL). It does not sample cache hits, idle frames, failed
renders or custom plugin renderers. Resets upon entering Auto or switching
CPU/direct backend. Fast downgrade on sustained overload, slow upgrade on
sustained headroom, cooldown, and a smoothed average with hysteresis.

At a 960×720 editor reference resolution:

| Effective tier | Resolution | Shadows | Optional effects |
| --- | --- | --- | --- |
| Economy | 320×240 | Off | Off |
| Low | 480×360 | 256 | No bloom/FXAA |
| Balanced | 640×480 | 512 | FXAA, no bloom |
| High | 800×600 | 1024 | User-selected |
| Ultra | 960×720 | 1024 | User-selected |

All Auto tiers keep PBR. Transient preview effect reductions do not alter
authored materials, saved scenes or user-selected post settings; returning to
higher quality restores them. Manual Balanced remains default to preserve
current editor assumptions. Not a guarantee of 30fps and not automatic
hardware capability detection; native GPU timing and platform tuning are future
steps. Auto is a reusable policy intended for runtime quality presets too.

Measured direct compiler tests on v0.9 Neon Studio: 640×480 Balanced plan
86.92ms vs 480×360 Low plan 42.04ms in this CPU environment (different
resolution/shadow/effect settings). Headless deterministic stress samples
verify downgrade/upgrade thresholds; actual measured frame and cache
acceptance, actual live rendering and PBR/effect mapping verified. Real
ImGui Auto/Balanced dropdown clicks passed, no project mutations.
Eight editor/runtime C++ executables plus deterministic runtime controller
and localization tests pass; native TU builds with/without optional extension.
Actual native frame timing/Windows/Android remain unverified.
