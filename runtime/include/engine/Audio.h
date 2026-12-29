#pragma once
#include "engine/Math.h" // Vec3
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace engine {

class Scene; // include "engine/Scene.h" to call AudioEngine::mixScene(Scene&, double)

// Audio: WAV I/O, synthesis, a deterministic stereo mixer with positional
// sources, ECS components, and a best-effort ALSA output path.
//
// Model / conventions:
//  - Samples are interleaved float, nominally in [-1, 1]. The mixer does NOT
//    clip or limit: render() output can exceed [-1, 1] when voices sum hot
//    (measureAudio() reports the true peak). WAV saving and ALSA playback
//    clamp to [-1, 1] at conversion time.
//  - Clips are mono or stereo only. Anything else is rejected honestly.
//  - render()/renderSeconds() always produce stereo interleaved floats at
//    the engine sample rate. Pitch and clip-rate conversion use linear
//    interpolation resampling (cheap, deterministic, some aliasing on large
//    pitch shifts -- there is no sinc resampler).
//  - Pan is equal-power: pan -1 = hard left, 0 = center (0.707 per side for
//    a mono source), +1 = hard right. A stereo clip gets the same two gains
//    as a balance control, so a centered stereo clip is also scaled by
//    0.707 per side.
//  - Positional voices: attenuation is 1 at/inside minDistance, 0 at/beyond
//    maxDistance, and (minDistance / distance) * linear-fade-to-maxDistance
//    in between (inverse-distance with a smooth tail, continuous at both
//    ends). Pan comes from the source direction dotted with the listener's
//    right vector, added to the manual pan and clamped to [-1, 1]. There is
//    no Doppler, occlusion, reverb, HRTF, or distance low-pass. Voice
//    position/listener are sampled once per render() call, not per frame.
//  - Deterministic: same clips + same play/render call sequence => identical
//    output samples on the same platform/build. mixScene() processes
//    entities in ascending Entity order.
//  - No device thread / streaming callback: rendering is pull-based into a
//    buffer the caller owns. playAudioAlsa() is a blocking whole-clip write.
//  - No compressed formats (no MP3/OGG/FLAC), no >2-channel WAV, no RF64 /
//    RIFX big-endian WAV. Float WAV samples that are NaN/Inf are sanitized
//    to 0 on load so they cannot poison the mixer.

// ---- Clip -----------------------------------------------------------------
struct AudioClip {
    int sampleRate = 44100;
    int channels = 1;                    // 1 = mono, 2 = stereo
    std::vector<float> samples;          // interleaved by channel
    std::string name;

    std::size_t frameCount() const {
        return channels > 0 ? samples.size() / static_cast<std::size_t>(channels) : 0;
    }
    double durationSeconds() const {
        return sampleRate > 0 ? static_cast<double>(frameCount()) / sampleRate : 0.0;
    }
    // Structurally usable: positive rate, mono/stereo, whole frames, non-empty.
    bool valid() const {
        return sampleRate > 0 && (channels == 1 || channels == 2) &&
               !samples.empty() &&
               samples.size() % static_cast<std::size_t>(channels) == 0;
    }
};

// ---- WAV I/O ----------------------------------------------------------------
// Loader: RIFF/WAVE, fmt + data chunks in any order, unknown chunks skipped
// (odd-size chunk padding honoured). PCM 8/16/24/32-bit integer and 32/64-bit
// float, mono/stereo, including WAVE_FORMAT_EXTENSIBLE with the standard PCM
// or IEEE-float subformat GUID. Bounds-checked; on failure returns false,
// sets `error` to a specific reason, and leaves `clip` unchanged. On success
// `error` is cleared. loadWavFile() names the clip after the file's basename.
bool loadWavBytes(const std::uint8_t* data, std::size_t size, AudioClip& clip,
                  std::string& error);
bool loadWavBytes(const std::vector<std::uint8_t>& bytes, AudioClip& clip,
                  std::string& error);
bool loadWavFile(const std::string& path, AudioClip& clip, std::string& error);

// Writer: canonical 44-byte-header 16-bit PCM WAV, samples clamped to [-1, 1]
// and rounded to nearest. encodeWavBytes() returns false (and clears `out`)
// for an invalid clip or a clip too large for RIFF's 32-bit sizes.
bool encodeWavBytes(const AudioClip& clip, std::vector<std::uint8_t>& out,
                    std::string& error);
std::vector<std::uint8_t> encodeWavBytes(const AudioClip& clip); // empty on failure
bool saveWavFile(const std::string& path, const AudioClip& clip, std::string& error);
bool saveWavFile(const std::string& path, const AudioClip& clip);

// ---- Synthesis --------------------------------------------------------------
enum class Waveform { Sine, Square, Sawtooth, Triangle };

// Mono tone with a linear attack ramp and a linear decay (fade-out) ramp at
// the end, so it starts/ends at zero instead of clicking. Amplitude is
// clamped to [0, 1]. Invalid arguments (freq/seconds/rate <= 0) yield an
// empty, invalid clip.
AudioClip makeTone(double frequencyHz, double seconds, int sampleRate = 44100,
                   Waveform waveform = Waveform::Sine, float amplitude = 0.5f,
                   double attackSeconds = 0.005, double decaySeconds = 0.01);

// Mono deterministic noise (xorshift64*; same seed => same samples, seed 0 is
// remapped to a fixed nonzero state). lowpassCoefficient is the one-pole
// smoothing factor in (0, 1]: 1 = white noise, smaller = darker/rumbly. RMS
// is compensated for the low-pass and the result clamped to +/-amplitude.
// A short fade in/out avoids clicks.
AudioClip makeNoise(double seconds, int sampleRate = 44100,
                    std::uint64_t seed = 1, float amplitude = 0.5f,
                    float lowpassCoefficient = 1.0f);

// Sum of tones at the given frequencies, normalized by the tone count so the
// peak stays within amplitude. Empty/invalid frequency list => invalid clip.
AudioClip makeChord(const std::vector<double>& frequenciesHz, double seconds,
                    int sampleRate = 44100, Waveform waveform = Waveform::Sine,
                    float amplitude = 0.5f);

// ---- ECS components -----------------------------------------------------------
// Usable directly as components:
//   scene.registry().add<AudioListener>(entity, AudioListener{0.8f});
//   scene.registry().add<AudioSource>(entity, source);
struct AudioListener {
    float masterVolume = 1.0f;
};

struct AudioSource {
    int clipId = -1;              // index into AudioEngine's clip library
    float volume = 1.0f;
    float pan = 0.0f;             // -1 left .. +1 right (added to positional pan)
    float pitch = 1.0f;           // playback rate multiplier, must be > 0
    bool loop = false;
    bool playing = false;
    bool positional = false;      // attenuate/pan by Transform world position
    float minDistance = 1.0f;     // full volume at/inside this distance
    float maxDistance = 50.0f;    // silent at/beyond this distance
    double positionSeconds = 0.0; // playhead; advanced by mixScene()
};

// ---- Mixer --------------------------------------------------------------------
struct AudioPlayParams {
    float volume = 1.0f;
    float pan = 0.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool positional = false;
    Vec3 position{};              // world position when positional
    float minDistance = 1.0f;
    float maxDistance = 50.0f;
    double startSeconds = 0.0;    // initial playhead offset into the clip
};
using PlayParams = AudioPlayParams;

class AudioEngine {
public:
    // Invalid sample rates fall back to 44100.
    explicit AudioEngine(int sampleRate = 44100);

    int sampleRate() const { return sampleRate_; }

    // Clip library. addClip returns the clip id (>= 0) or -1 for an invalid
    // clip. Ids are stable for the engine's lifetime (clips are never removed).
    int addClip(AudioClip clip);
    const AudioClip* clip(int clipId) const;
    std::size_t clipCount() const { return clips_.size(); }

    // Listener state used by positional voices in render() and as the
    // fallback in mixScene() when the scene has no AudioListener.
    // Forward/up are normalized; degenerate vectors fall back to -Z / +Y.
    // Master volume is clamped to [0, 8].
    void setListenerPosition(Vec3 position) { listenerPosition_ = position; }
    void setListenerForward(Vec3 forward);
    void setListenerUp(Vec3 up);
    void setListenerOrientation(Vec3 forward, Vec3 up);
    void setMasterVolume(float volume);
    Vec3 listenerPosition() const { return listenerPosition_; }
    Vec3 listenerForward() const { return listenerForward_; }
    Vec3 listenerUp() const { return listenerUp_; }
    float masterVolume() const { return masterVolume_; }

    // Start a voice. Returns a voice id (>= 0), or -1 if the clip id is bad
    // or pitch is not positive/finite. Volume is clamped to [0, 8], pan to
    // [-1, 1]. A non-looping voice whose startSeconds is past the clip end
    // finishes on the first render().
    int play(int clipId, const AudioPlayParams& params = {});
    bool stop(int voiceId);       // false if no such active voice
    void stopAll();
    std::size_t activeVoices() const { return voices_.size(); }
    bool isPlaying(int voiceId) const;

    // Render `frames` stereo frames, advancing and cleaning up finished
    // non-looping voices. Output is frames*2 interleaved floats.
    std::vector<float> render(std::size_t frames);
    std::vector<float> renderSeconds(double seconds);

    // Render the scene's playing AudioSources for `seconds` (stereo, engine
    // rate). The first AudioListener in ascending Entity order sets the
    // listener position/orientation (world -Z forward, +Y up) and master
    // volume on this engine; with no listener the current engine listener
    // state is kept. Source world positions come from Scene::worldMatrix
    // (origin when an entity has no Transform). Each source's
    // positionSeconds advances by what was actually played (wrapping for
    // loops); a non-looping source that reaches the clip end gets
    // playing=false and positionSeconds=clip duration. Persistent play()
    // voices are NOT mixed or advanced here -- this renders scene sources
    // only. Sources with a bad clipId or non-positive pitch are skipped
    // (left untouched).
    std::vector<float> mixScene(Scene& scene, double seconds);

private:
    struct Voice {
        int id = -1;
        int clipId = -1;
        AudioPlayParams params;
        double positionFrames = 0.0; // playhead in clip frames
        bool finished = false;
    };

    // Adds one voice's contribution into `out` (frames*2, pre-zeroed) and
    // advances its playhead. Shared by render() and mixScene().
    void renderVoice(Voice& voice, float* out, std::size_t frames) const;

    int sampleRate_;
    std::vector<AudioClip> clips_;
    std::vector<Voice> voices_;
    int nextVoiceId_ = 1;
    Vec3 listenerPosition_{};
    Vec3 listenerForward_{0, 0, -1};
    Vec3 listenerUp_{0, 1, 0};
    float masterVolume_ = 1.0f;
};
using AudioMixer = AudioEngine;

// ---- Measurement ----------------------------------------------------------------
struct AudioStats {
    double peak = 0.0;            // max |sample|
    double rms = 0.0;             // root-mean-square over all samples
    std::size_t frames = 0;       // sampleCount / channels
    std::size_t sampleCount = 0;
    int channels = 1;
};

// `channels` defaults to 2 because mixer output is stereo; pass 1 for a mono
// clip's samples. Non-finite samples are ignored for peak/RMS.
AudioStats measureAudio(const std::vector<float>& samples, int channels = 2);
AudioStats measureAudio(const AudioClip& clip);

// ---- ALSA output (Linux, dlopen'd; no link-time dependency) ---------------------
struct AudioOutputStatus {
    bool alsaLibraryPresent = false;
    bool deviceAvailable = false;
    std::string status; // human-readable, honest about what was actually tried
};

// dlopens libasound.so.2 and tries to open the ALSA "default" playback
// device, closing it immediately on success. On a machine with the library
// but no sound device this reports alsaLibraryPresent=true,
// deviceAvailable=false and the ALSA error string. ALSA's own stderr
// diagnostics are silenced during the probe (error handler restored after).
AudioOutputStatus probeAudioOutput();

// Blocking playback of a whole clip through ALSA "default" as S16_LE
// interleaved (soft resampling allowed). Returns false with a specific
// `error` when the library/device/params/write fail -- e.g. on a headless
// machine with no /dev/snd. Not a streaming API: no callback, no mixing of
// concurrent clips, the call blocks for roughly the clip's duration.
bool playAudioAlsa(const AudioClip& clip, std::string& error);

} // namespace engine
