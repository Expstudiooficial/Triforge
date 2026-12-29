#pragma once
#include "engine/Audio.h"     // AudioEngine
#include "engine/ECS.h"       // Entity, Vec3 via Math
#include "engine/Particles.h" // ParticleSystem
#include "engine/Physics.h"   // PhysicsWorld
#include "engine/Renderer.h"  // Image, RenderStats, SoftwareRenderer
#include "engine/Scene.h"     // Scene
#include "engine/Terrain.h"   // Heightmap
#include <cstddef>
#include <cstdint>
#include <vector>

namespace engine {

// ---- Orb Collector: TriForge sample game ------------------------------------
// A complete, playable mini-game built only from engine systems: procedural
// terrain arena, ECS scene (sun + per-orb point lights, trees/rocks/boundary
// posts), a capsule player stepped through PhysicsWorld with terrain
// collision, bobbing/spinning collectible orbs, particle bursts and
// synthesized pickup sounds on collect, a countdown timer, and a HUD
// (see Hud.h) composited over the software-rendered frame.
//
// Controls / coordinate convention (fixed camera yaw, by design):
//   The follow camera always sits south of the player (+Z) and above,
//   looking north (-Z) at the player, so screen-right is world +X and
//   screen-forward (away from the viewer) is world -Z. Therefore:
//     GameInput::moveX > 0  -> move right        (world +X)
//     GameInput::moveZ > 0  -> move forward      (world -Z)
//   i.e. world velocity = (moveX, 0, -moveZ) * speed, normalized when the
//   input magnitude exceeds 1. Map WASD as moveX = axis(D, A),
//   moveZ = axis(W, S). Steering code that wants to head for a world-space
//   direction (dx, dz) should feed moveX = dx, moveZ = -dz.
//
// State machine: Start --(start input)--> Playing --(all orbs)--> Won
//                                        Playing --(timer 0)--> Lost
//   In Won/Lost, a start input resets and immediately starts a new run.
//   reset() always returns to Start with score 0 and a fresh arena.
//   In Start the camera slowly orbits the arena; orbs/particles animate in
//   every state, but the player only moves and the timer only counts down
//   in Playing.
//
// Determinism: arena layout (terrain, orb/prop placement) is seeded by the
// constructor seed, particles are seeded, and there is no wall-clock or
// rand() anywhere: same seed + same update(dt, input) sequence => identical
// score, positions, and particle/sound counts on the same build. update()
// substeps dt into <= 1/60 s chunks (dt is clamped to [0, 1] s; non-positive
// or non-finite dt is a no-op) so large frame times stay stable.
//
// Audio is offline: pickup/win/lose/jump/start sounds are synthesized tones
// played into the AudioEngine mixer and rendered into a throwaway buffer
// each update (no audio device is opened). soundsPlayed() counts them; a
// host that wants real output can pull game.audio() itself.

enum class GameState { Start, Playing, Won, Lost };

struct GameInput {
    float moveX = 0.0f; // right positive, nominally [-1, 1]
    float moveZ = 0.0f; // forward positive (toward world -Z), [-1, 1]
    bool jump = false;  // jump when grounded (edge or held both work)
    bool start = false; // begin from Start; restart from Won/Lost
};

class OrbCollectorGame {
public:
    // Builds the arena immediately (state == Start). Same seed => same arena.
    explicit OrbCollectorGame(std::uint64_t seed = 1);

    // Fresh arena, score 0, timer refilled, back to Start. Keeps the seed
    // and the configured time limit.
    void reset();

    // Advance the game. See the determinism/substep notes above.
    void update(float dt, const GameInput& input);

    // Software-render the scene from the game camera (particles included),
    // then composite the HUD (score, timer, state prompts) on top.
    // Width/height are clamped to at least 1. Not const: it records
    // lastRenderStats(). Rendering does not advance the simulation.
    Image render(int width, int height);

    // Composite just the HUD onto an already-rendered frame of any size.
    // Lets a GPU host render scene() itself (e.g. GlRenderer + readback, or
    // a HUD-only transparent overlay image) and still reuse the exact HUD.
    void drawHudOverlay(Image& image) const;

    GameState state() const { return state_; }
    int score() const { return score_; }
    int totalOrbs() const { return static_cast<int>(orbs_.size()); }
    float timeLeft() const { return timeLeft_; }   // seconds, >= 0
    float elapsed() const { return elapsed_; }      // Playing seconds this run
    float timeLimit() const { return timeLimit_; }
    // Set the countdown length (clamped to >= 0.1 s). In Start this also
    // refills timeLeft(); mid-run it only affects the next reset/restart,
    // except that timeLeft() is clamped to the new limit.
    void setTimeLimit(float seconds);

    Scene& scene() { return scene_; }
    const Scene& scene() const { return scene_; }
    Entity player() const { return player_; }
    Entity camera() const { return camera_; }
    const std::vector<Entity>& orbs() const { return orbs_; }
    bool orbCollected(std::size_t index) const;
    Vec3 orbPosition(std::size_t index) const; // world pos; {} if out of range
    Vec3 playerPosition() const;
    const Heightmap& terrain() const { return terrain_; }
    ParticleSystem& particles() { return particles_; }
    AudioEngine& audio() { return audio_; }
    std::size_t soundsPlayed() const { return soundsPlayed_; }
    RenderStats lastRenderStats() const { return lastStats_; }

private:
    void buildArena();
    void stepOnce(float dt, const GameInput& input);
    void beginRun();
    void collectOrb(std::size_t index);
    void playSound(int clipId, float volume = 1.0f);
    void updateCamera(float dt);

    std::uint64_t seed_;
    Scene scene_;
    Heightmap terrain_;
    PhysicsWorld physics_;
    ParticleSystem particles_;
    AudioEngine audio_;
    SoftwareRenderer renderer_;

    Entity player_ = kInvalidEntity;
    Entity camera_ = kInvalidEntity;
    std::vector<Entity> orbs_;
    std::vector<Entity> orbSatellites_; // spinning child cube per orb
    std::vector<Vec3> orbBasePositions_;
    std::vector<Vec3> orbColors_;
    std::vector<bool> orbCollected_;

    GameState state_ = GameState::Start;
    int score_ = 0;
    float timeLimit_ = 90.0f;
    float timeLeft_ = 90.0f;
    float elapsed_ = 0.0f;
    float animTime_ = 0.0f;       // orb bob/spin + start-screen orbit clock
    float verticalVelocity_ = 0.0f;
    bool grounded_ = false;
    float playerYaw_ = 0.0f;      // facing, radians around +Y (0 = +Z)
    std::size_t soundsPlayed_ = 0;
    RenderStats lastStats_{};

    int pickupClip_ = -1;
    int jumpClip_ = -1;
    int startClip_ = -1;
    int winClip_ = -1;
    int loseClip_ = -1;
};

} // namespace engine
