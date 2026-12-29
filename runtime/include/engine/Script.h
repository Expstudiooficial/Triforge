#pragma once
#include "engine/ECS.h" // Entity, kInvalidEntity
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace engine {

class Scene;          // include "engine/Scene.h" to call ScriptSystem methods
class InputSystem;    // engine/Input.h
class ParticleSystem; // engine/Particles.h
class AudioEngine;    // engine/Audio.h

// ---- Gameplay scripting ----------------------------------------------------
//
// A tiny tree-walking interpreter for a C-like scripting language, attached
// to entities as a ScriptComponent and driven once per frame by
// ScriptSystem::update(). It is a gameplay-logic layer, not a general
// purpose language: no arrays, objects, classes, closures, file/network/OS
// access, or host pointers are exposed to scripts. The only way a script can
// affect the world is through the host bindings listed below.
//
// Language summary:
//   Values: number (double), string, bool (true/false), nil, and function
//     values (a declared fn name can be stored in a variable and called).
//   Variables: `let x = expr;` / `var x = expr;` (identical), `let x;`
//     declares nil. Block scoping with shadowing; redeclaring in the same
//     scope is an error. Assignment `x = expr;` requires a prior declaration
//     (no implicit globals). Compound `+= -= *= /=` and `++`/`--`
//     (prefix/postfix, numbers only) are supported.
//   Operators, tightest last: calls, unary `- !`, `* / %`, `+ -`,
//     `< <= > >=`, `== !=`, `&&`, `||`, assignment. `+` concatenates when
//     either side is a string (the other side is stringified). Other
//     arithmetic requires numbers. `/0` and `%0` are runtime errors, not
//     inf/NaN. Comparisons require two numbers or two strings. Equality
//     never coerces across types (1 == true is false, nil == nil is true).
//     `&&`/`||` short-circuit and yield bool. Truthiness: nil and false are
//     false, numbers are true iff != 0, strings iff non-empty.
//   Control flow: `if (c) { } else if (c) { } else { }`, `while (c) { }`,
//     `for (init; cond; step) { }` (any part may be empty; init may be a
//     let/var declaration scoped to the loop), `break;`, `continue;`.
//     Bodies may be a block or a single statement. Semicolons terminate
//     statements. Comments: `// line` and `/* block */`.
//   Functions: `fn name(a, b) { ... return expr; }`, `return;` returns nil,
//     falling off the end returns nil. Recursion is allowed (call depth is
//     capped, see Limits). Top-level fn declarations are hoisted, so they
//     may be called before their textual position and may be mutually
//     recursive; a later top-level declaration of the same name replaces an
//     earlier one. A fn declared inside a block/function registers globally
//     when that declaration executes and cannot capture enclosing locals
//     (no closures); it sees globals plus its own params/locals.
//   Strings: double-quoted, escapes \n \t \r \\ \" \0. Numbers: decimal
//     with optional fraction/exponent (1, 1.5, .5, 1e3).
//   Predefined globals: PI, TAU (numbers; scripts may shadow them locally).
//
// Lifecycle (per entity, driven by ScriptSystem::update):
//   1. First update compiles the source lazily. A parse error sets
//      failed=true and lastError="... line N: ..." and the script never
//      runs; other scripts are unaffected.
//   2. Top-level statements run once, then onStart() once if defined
//      (started=true after both succeed), then onUpdate(dt) on every
//      update, including the first, if defined. Globals persist across
//      frames. Signatures are exact: onStart(), onUpdate(dt),
//      onCollision(otherEntityId); a wrong parameter count is a runtime
//      error when the callback is invoked.
//   3. ScriptSystem::callCollision(scene, self, other, host) ensures the
//      script is compiled/started (steps 1-2) and then invokes
//      onCollision(other) if defined. It returns true iff the callback was
//      defined and completed without error.
//   4. Any runtime error (undefined variable/function, wrong argument
//      count, type error, division by zero, budget exceeded, ...) sets
//      failed=true and lastError with the source line, and latches: the
//      script is skipped on later updates. To retry after fixing the cause
//      a host may clear failed (resumes with existing globals; a failed
//      top-level/onStart is retried, a completed one is not re-run), or
//      reset state=nullptr + started=false + failed=false for a clean
//      recompile. Changing `source` also recompiles from scratch on the
//      next update/callCollision (globals and started are reset).
//   Entities are processed in ascending Entity order. A script may destroy
//   itself or other scripted entities mid-callback: the current callback
//   runs to completion, destroyed scripts do not run again, and transform/
//   impulse bindings on a dead entity become no-ops (getters return 0).
//   Entities spawned by scripts have a Transform but no script/mesh/physics.
//
// Host bindings (global functions; a user fn or variable of the same name
// shadows the binding):
//   print(x, ...) / log(x, ...)  stringify args, join with spaces, append
//                                one line to host log (no-op if log is null)
//   time()  dt()                 host clock values (seconds)
//   self()                       own entity id (number)
//   getX() getY() getZ()         own Transform position (0 if none/dead)
//   setPos(x,y,z) move(dx,dy,dz) set/add own position; creates a Transform
//                                if absent (no-op if self was destroyed)
//   rotateY(degrees)             yaw own Transform about world +Y
//   getRotY()                    approximate yaw in degrees, (-180, 180],
//                                derived from the rotated -Z forward axis
//   input("forward"|"back"|"left"|"right"|"up"|"down"|"sprint"|"jump"|
//         "fire"|"orbit")        1 while the action is held, else 0
//                                (0 when host input is null; an unknown
//                                action name is a runtime error)
//   axisX()                      right - left, in [-1, 1]
//   axisY()                      up - down, in [-1, 1]
//   axisZ()                      back - forward, in [-1, 1], so forward
//                                input gives -1 (matching -Z forward):
//                                move(axisX()*s*dt, 0, axisZ()*s*dt)
//   spawn(x,y,z)                 create entity with Transform, return id
//   destroy(id)                  1 if an alive entity was destroyed, else 0
//   exists(id)                   1 if the entity is alive, else 0
//   getEntityX/Y/Z(id)           other entity position (0 if none/dead)
//   setEntityPos(id,x,y,z)       set other entity position (creates its
//                                Transform; no-op if dead)
//   impulse(x,y,z)               applyImpulse on own RigidBody, creating a
//                                default RigidBody component if absent;
//                                1 if applied, 0 if self is dead
//   impulseEntity(id,x,y,z)      same for another entity (creates its
//                                RigidBody if absent); 1 applied, 0 if dead
//   burst(count)                 spark particles at own position via host
//                                ParticleSystem; returns count spawned
//                                (clamped to [0, 100000]), 0 if no host
//                                particle system is set
//   playSound(freqHz, seconds)   synth tone via host AudioEngine (clips are
//                                cached per script by rounded freq/length);
//                                returns 1 if a voice started, 0 if no
//                                host audio is set. stats.soundsPlayed
//                                counts every accepted request either way.
//                                freq must be > 0 (clamped to 20000),
//                                seconds must be > 0 (clamped to 10)
//   sin cos tan sqrt abs floor ceil (1 arg; sqrt of a negative is an error)
//   min(a,b) max(a,b) pow(a,b) atan2(y,x) clamp(x,lo,hi) lerp(a,b,t)
//   str(x)                       stringify any value (integral numbers
//                                print without a decimal point)
//   len(s)                       string length in bytes
//   type(x)                      "number"|"string"|"bool"|"nil"|"function"
//   rand()                       deterministic uniform [0, 1); seeded fixed
//                                per entity id, so the same script on the
//                                same entity id replays the same sequence
//   randRange(a,b)               a + rand() * (b - a)
//
// Sandbox / limits (honest bounds, all reported as line-numbered errors
// that fail only the offending script):
//   - Instruction budget: each top-level run and each callback invocation
//     may execute at most instructionBudget AST nodes (statements +
//     expressions); exceeding it is a runtime error. instructionBudget
//     <= 0 selects the default of 100000. This bounds loops, including
//     `while (true) {}`, but a host that sets a huge budget opts into long
//     frames: the interpreter is not preemptible mid-callback.
//   - Call depth <= 256, parser nesting depth <= 256, source <= 1 MiB,
//     any single string <= 1 MiB (concatenation beyond that errors).
//   - Per invocation: at most 4096 spawn() calls and 256 playSound()
//     calls; exceeding either is a runtime error.
//   - No file, network, environment, reflection, or arbitrary-component
//     access. Scripts cannot read other scripts' variables. print() can
//     append up to roughly instructionBudget lines to the host log in one
//     callback; hosts that care should drain/cap the log themselves.
//   - Determinism: same source + same entity id + same host inputs (dt,
//     time, input state) => same results, including rand(). Host systems
//     (particles/audio) keep their own determinism properties; playSound
//     clip caching means repeated identical tones reuse one clip id.

struct ScriptComponent {
    std::string source;
    std::string name; // optional label, prefixed to lastError when set
    bool started = false;
    bool failed = false;
    std::string lastError;
    int instructionBudget = 100000;
    std::shared_ptr<void> state; // opaque compiled program + globals (owned
                                 // by ScriptSystem; reset to force recompile)
};

// Per-frame host services handed to scripts. Every pointer may be null:
// bindings that need a missing service degrade as documented above.
struct ScriptHost {
    InputSystem* input = nullptr;
    ParticleSystem* particles = nullptr;
    AudioEngine* audio = nullptr;
    float dt = 0;
    float time = 0;
    std::vector<std::string>* log = nullptr;
};

struct ScriptStats {
    std::size_t scriptsRun = 0;       // script entities processed this call
    std::size_t callbacksRun = 0;     // onStart/onUpdate/onCollision calls
    std::size_t errors = 0;           // parse + runtime errors this call
    std::size_t instructionsUsed = 0; // AST nodes executed, incl. top-level
    std::size_t soundsPlayed = 0;     // accepted playSound requests
    std::size_t entitiesSpawned = 0;  // successful spawn() calls
};

class ScriptSystem {
public:
    // Run every entity's script once (ascending Entity order), as described
    // above. Returns stats for this call; also stored for lastStats().
    ScriptStats update(Scene& scene, const ScriptHost& host);

    // Invoke onCollision(other) on self's script (compiling/starting it
    // first if needed). Returns true iff the callback existed and ran
    // without error. Stats for this call replace lastStats().
    bool callCollision(Scene& scene, Entity self, Entity other,
                       const ScriptHost& host);

    const ScriptStats& lastStats() const { return lastStats_; }

private:
    ScriptStats lastStats_{};
};

} // namespace engine
