#include "engine/Audio.h"
#include "engine/Scene.h" // Scene, Registry, Transform (for mixScene)
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <utility>

#if defined(__linux__)
#include <dlfcn.h>
#endif

namespace engine {
namespace {

bool finite(float v) { return std::isfinite(v); }
float clampRange(float v, float lo, float hi) {
    if (!finite(v)) return lo;
    return v < lo ? lo : (v > hi ? hi : v);
}

// ---- little-endian readers (bounds checked by callers) ----------------------
std::uint16_t readU16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}
std::uint32_t readU32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}
bool tagEquals(const std::uint8_t* p, const char* tag) {
    return std::memcmp(p, tag, 4) == 0;
}
void appendU16(std::vector<std::uint8_t>& out, std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
}
void appendU32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
}
void appendTag(std::vector<std::uint8_t>& out, const char* tag) {
    out.insert(out.end(), tag, tag + 4);
}
std::int16_t floatToS16(float v) {
    float c = clampRange(v, -1.0f, 1.0f);
    // Scale by 32768 (matching the loader's /32768) so roundtrips stay
    // within half an LSB; +1.0 clamps to 32767 below.
    long s = std::lround(c * 32768.0f);
    if (s < -32768) s = -32768;
    if (s > 32767) s = 32767;
    return static_cast<std::int16_t>(s);
}

constexpr std::uint16_t kFormatPcm = 1;
constexpr std::uint16_t kFormatFloat = 3;
constexpr std::uint16_t kFormatExtensible = 0xFFFE;
// Tail of KSDATAFORMAT_SUBTYPE_PCM / _IEEE_FLOAT GUIDs after the format tag:
// {xxxxxxxx-0000-0010-8000-00AA00389B71} stored little-endian in the file.
constexpr std::uint8_t kSubformatGuidTail[12] = {
    0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};

double envelopeAt(std::size_t frame, std::size_t frames, double attackFrames,
                  double decayFrames) {
    if (frames == 0) return 0.0;
    double env = 1.0;
    if (attackFrames > 0.0)
        env = std::min(env, static_cast<double>(frame) / attackFrames);
    if (decayFrames > 0.0) {
        double remaining = static_cast<double>(frames - 1 - frame);
        env = std::min(env, remaining / decayFrames);
    }
    return env < 0.0 ? 0.0 : env;
}

double waveformSample(Waveform waveform, double phase) {
    double p = phase - std::floor(phase); // [0, 1)
    switch (waveform) {
        case Waveform::Sine:
            return std::sin(2.0 * 3.14159265358979323846 * p);
        case Waveform::Square:
            return p < 0.5 ? 1.0 : -1.0;
        case Waveform::Sawtooth:
            return 2.0 * p - 1.0;
        case Waveform::Triangle:
            if (p < 0.25) return 4.0 * p;
            if (p < 0.75) return 2.0 - 4.0 * p;
            return 4.0 * p - 4.0;
    }
    return 0.0;
}

std::size_t framesFor(double seconds, int sampleRate) {
    if (!(seconds > 0.0) || sampleRate <= 0 || !std::isfinite(seconds)) return 0;
    double frames = std::round(seconds * sampleRate);
    if (frames > static_cast<double>(std::numeric_limits<std::size_t>::max() / 4))
        return 0;
    return static_cast<std::size_t>(frames);
}

} // namespace

// ---- WAV loading --------------------------------------------------------------
bool loadWavBytes(const std::uint8_t* data, std::size_t size, AudioClip& clip,
                  std::string& error) {
    auto fail = [&error](const std::string& message) {
        error = message;
        return false;
    };
    if (data == nullptr || size < 12)
        return fail("WAV data too small for a RIFF header");
    if (!tagEquals(data, "RIFF")) {
        if (tagEquals(data, "RIFX"))
            return fail("RIFX (big-endian) WAV is not supported");
        if (tagEquals(data, "RF64"))
            return fail("RF64 WAV is not supported");
        return fail("not a RIFF file");
    }
    if (!tagEquals(data + 8, "WAVE")) return fail("RIFF file is not WAVE audio");

    // Walk subchunks. The RIFF size field is ignored (writers lie); every
    // chunk is bounds-checked against the actual buffer instead.
    const std::uint8_t* fmt = nullptr;
    std::size_t fmtSize = 0;
    const std::uint8_t* audioData = nullptr;
    std::size_t audioDataSize = 0;
    std::size_t offset = 12;
    while (offset + 8 <= size) {
        const std::uint8_t* header = data + offset;
        std::uint32_t chunkSize = readU32(header + 4);
        std::size_t chunkStart = offset + 8;
        if (chunkSize > size - chunkStart)
            return fail(std::string("WAV chunk '") +
                        std::string(reinterpret_cast<const char*>(header), 4) +
                        "' extends past end of file");
        if (tagEquals(header, "fmt ") && fmt == nullptr) {
            fmt = data + chunkStart;
            fmtSize = chunkSize;
        } else if (tagEquals(header, "data") && audioData == nullptr) {
            audioData = data + chunkStart;
            audioDataSize = chunkSize;
        }
        // Chunks are word-aligned: odd sizes carry one padding byte.
        offset = chunkStart + chunkSize + (chunkSize & 1u);
    }
    if (fmt == nullptr) return fail("WAV has no fmt chunk");
    if (audioData == nullptr) return fail("WAV has no data chunk");
    if (fmtSize < 16) return fail("WAV fmt chunk too small");

    std::uint16_t formatTag = readU16(fmt);
    std::uint16_t channels = readU16(fmt + 2);
    std::uint32_t sampleRate = readU32(fmt + 4);
    std::uint16_t bitsPerSample = readU16(fmt + 14);

    if (formatTag == kFormatExtensible) {
        if (fmtSize < 40)
            return fail("WAVE_FORMAT_EXTENSIBLE fmt chunk too small for subformat GUID");
        const std::uint8_t* guid = fmt + 24;
        std::uint32_t subTag = readU32(guid);
        if (std::memcmp(guid + 4, kSubformatGuidTail, sizeof(kSubformatGuidTail)) != 0 ||
            (subTag != kFormatPcm && subTag != kFormatFloat))
            return fail("unsupported WAVE_FORMAT_EXTENSIBLE subformat GUID");
        formatTag = static_cast<std::uint16_t>(subTag);
        // validBitsPerSample (fmt+18) may be < container bits (e.g. 24-in-32,
        // left-justified); decoding at container width handles that scaling.
    }
    if (formatTag != kFormatPcm && formatTag != kFormatFloat)
        return fail("unsupported WAV format tag " + std::to_string(formatTag) +
                    " (only PCM and IEEE float)");
    if (channels == 0) return fail("WAV has zero channels");
    if (channels > 2)
        return fail("WAV has " + std::to_string(channels) +
                    " channels; only mono/stereo are supported");
    if (sampleRate == 0 || sampleRate > 1000000)
        return fail("WAV sample rate out of range: " + std::to_string(sampleRate));

    std::size_t bytesPerSample = 0;
    if (formatTag == kFormatPcm) {
        if (bitsPerSample != 8 && bitsPerSample != 16 && bitsPerSample != 24 &&
            bitsPerSample != 32)
            return fail("unsupported PCM bit depth " + std::to_string(bitsPerSample));
        bytesPerSample = bitsPerSample / 8;
    } else {
        if (bitsPerSample != 32 && bitsPerSample != 64)
            return fail("unsupported float bit depth " + std::to_string(bitsPerSample));
        bytesPerSample = bitsPerSample / 8;
    }
    std::size_t frameBytes = bytesPerSample * channels;
    if (audioDataSize % frameBytes != 0)
        return fail("WAV data chunk size is not a whole number of frames");
    std::size_t frames = audioDataSize / frameBytes;
    if (frames == 0) return fail("WAV data chunk is empty");

    AudioClip result;
    result.sampleRate = static_cast<int>(sampleRate);
    result.channels = channels;
    result.samples.resize(frames * channels);
    for (std::size_t i = 0; i < frames * channels; ++i) {
        const std::uint8_t* p = audioData + i * bytesPerSample;
        float value = 0.0f;
        if (formatTag == kFormatFloat) {
            if (bitsPerSample == 32) {
                std::uint32_t bits = readU32(p);
                std::memcpy(&value, &bits, sizeof(value));
            } else {
                std::uint64_t bits = static_cast<std::uint64_t>(readU32(p)) |
                                     (static_cast<std::uint64_t>(readU32(p + 4)) << 32);
                double d = 0.0;
                std::memcpy(&d, &bits, sizeof(d));
                value = static_cast<float>(d);
            }
            if (!finite(value)) value = 0.0f; // sanitize NaN/Inf
        } else if (bitsPerSample == 8) {
            value = (static_cast<int>(p[0]) - 128) / 128.0f;
        } else if (bitsPerSample == 16) {
            auto v = static_cast<std::int16_t>(readU16(p));
            value = v / 32768.0f;
        } else if (bitsPerSample == 24) {
            std::int32_t v = static_cast<std::int32_t>(
                static_cast<std::uint32_t>(p[0]) |
                (static_cast<std::uint32_t>(p[1]) << 8) |
                (static_cast<std::uint32_t>(p[2]) << 16));
            if (v & 0x800000) v -= 0x1000000; // sign-extend
            value = static_cast<float>(v / 8388608.0);
        } else { // 32-bit PCM
            auto v = static_cast<std::int32_t>(readU32(p));
            value = static_cast<float>(v / 2147483648.0);
        }
        result.samples[i] = value;
    }
    clip = std::move(result);
    error.clear();
    return true;
}

bool loadWavBytes(const std::vector<std::uint8_t>& bytes, AudioClip& clip,
                  std::string& error) {
    return loadWavBytes(bytes.data(), bytes.size(), clip, error);
}

bool loadWavFile(const std::string& path, AudioClip& clip, std::string& error) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        error = "cannot open WAV file: " + path;
        return false;
    }
    std::streamoff length = in.tellg();
    constexpr std::streamoff kMaxWavBytes = 512LL * 1024 * 1024;
    if (length < 0 || length > kMaxWavBytes) {
        error = "WAV file size out of supported range: " + path;
        return false;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    in.seekg(0, std::ios::beg);
    if (length > 0 &&
        !in.read(reinterpret_cast<char*>(bytes.data()), length)) {
        error = "failed reading WAV file: " + path;
        return false;
    }
    if (!loadWavBytes(bytes, clip, error)) {
        error += " (in " + path + ")";
        return false;
    }
    std::size_t slash = path.find_last_of("/\\");
    clip.name = slash == std::string::npos ? path : path.substr(slash + 1);
    return true;
}

// ---- WAV writing --------------------------------------------------------------
bool encodeWavBytes(const AudioClip& clip, std::vector<std::uint8_t>& out,
                    std::string& error) {
    out.clear();
    if (!clip.valid()) {
        error = "cannot encode invalid audio clip as WAV";
        return false;
    }
    std::uint64_t dataBytes = static_cast<std::uint64_t>(clip.samples.size()) * 2;
    if (dataBytes + 36 > std::numeric_limits<std::uint32_t>::max()) {
        error = "clip too large for RIFF WAV";
        return false;
    }
    out.reserve(44 + static_cast<std::size_t>(dataBytes));
    appendTag(out, "RIFF");
    appendU32(out, static_cast<std::uint32_t>(36 + dataBytes));
    appendTag(out, "WAVE");
    appendTag(out, "fmt ");
    appendU32(out, 16);
    appendU16(out, kFormatPcm);
    appendU16(out, static_cast<std::uint16_t>(clip.channels));
    appendU32(out, static_cast<std::uint32_t>(clip.sampleRate));
    appendU32(out, static_cast<std::uint32_t>(clip.sampleRate * clip.channels * 2));
    appendU16(out, static_cast<std::uint16_t>(clip.channels * 2)); // block align
    appendU16(out, 16);                                             // bits
    appendTag(out, "data");
    appendU32(out, static_cast<std::uint32_t>(dataBytes));
    for (float s : clip.samples)
        appendU16(out, static_cast<std::uint16_t>(floatToS16(s)));
    error.clear();
    return true;
}

std::vector<std::uint8_t> encodeWavBytes(const AudioClip& clip) {
    std::vector<std::uint8_t> out;
    std::string error;
    encodeWavBytes(clip, out, error);
    return out;
}

bool saveWavFile(const std::string& path, const AudioClip& clip, std::string& error) {
    std::vector<std::uint8_t> bytes;
    if (!encodeWavBytes(clip, bytes, error)) return false;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        error = "cannot open WAV file for writing: " + path;
        return false;
    }
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    if (!out) {
        error = "failed writing WAV file: " + path;
        return false;
    }
    error.clear();
    return true;
}

bool saveWavFile(const std::string& path, const AudioClip& clip) {
    std::string error;
    return saveWavFile(path, clip, error);
}

// ---- Synthesis ------------------------------------------------------------------
AudioClip makeTone(double frequencyHz, double seconds, int sampleRate,
                   Waveform waveform, float amplitude, double attackSeconds,
                   double decaySeconds) {
    AudioClip clip;
    clip.sampleRate = sampleRate > 0 ? sampleRate : 44100;
    clip.channels = 1;
    std::size_t frames = framesFor(seconds, sampleRate);
    if (!(frequencyHz > 0.0) || !std::isfinite(frequencyHz) || frames == 0)
        return clip; // empty => invalid
    float amp = clampRange(amplitude, 0.0f, 1.0f);
    double attackFrames = std::max(0.0, attackSeconds) * sampleRate;
    double decayFrames = std::max(0.0, decaySeconds) * sampleRate;
    clip.samples.resize(frames);
    double phaseStep = frequencyHz / sampleRate;
    for (std::size_t i = 0; i < frames; ++i) {
        double env = envelopeAt(i, frames, attackFrames, decayFrames);
        clip.samples[i] = static_cast<float>(
            amp * env * waveformSample(waveform, phaseStep * static_cast<double>(i)));
    }
    clip.name = "tone-" + std::to_string(static_cast<long long>(std::round(frequencyHz))) + "Hz";
    return clip;
}

AudioClip makeNoise(double seconds, int sampleRate, std::uint64_t seed,
                    float amplitude, float lowpassCoefficient) {
    AudioClip clip;
    clip.sampleRate = sampleRate > 0 ? sampleRate : 44100;
    clip.channels = 1;
    std::size_t frames = framesFor(seconds, sampleRate);
    if (frames == 0) return clip;
    float amp = clampRange(amplitude, 0.0f, 1.0f);
    double coeff = clampRange(lowpassCoefficient, 0.001f, 1.0f);
    // One-pole low-pass shrinks RMS by sqrt(coeff / (2 - coeff)); compensate
    // so darker noise is not also much quieter. Peaks clamp to amplitude.
    double gain = std::sqrt((2.0 - coeff) / coeff);
    std::uint64_t state = seed != 0 ? seed : 0x9E3779B97F4A7C15ull;
    auto nextWhite = [&state]() {
        // xorshift64*
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        std::uint64_t bits = state * 0x2545F4914F6CDD1Dull;
        // Top 53 bits -> [0, 1) -> [-1, 1)
        double unit = static_cast<double>(bits >> 11) / 9007199254740992.0;
        return unit * 2.0 - 1.0;
    };
    double fadeFrames = std::min(0.002 * sampleRate, frames * 0.1);
    clip.samples.resize(frames);
    double filtered = 0.0;
    for (std::size_t i = 0; i < frames; ++i) {
        filtered += coeff * (nextWhite() - filtered);
        double env = envelopeAt(i, frames, fadeFrames, fadeFrames);
        double v = amp * env * gain * filtered;
        clip.samples[i] = static_cast<float>(clampRange(
            static_cast<float>(v), -amp, amp));
    }
    clip.name = "noise";
    return clip;
}

AudioClip makeChord(const std::vector<double>& frequenciesHz, double seconds,
                    int sampleRate, Waveform waveform, float amplitude) {
    AudioClip clip;
    clip.sampleRate = sampleRate > 0 ? sampleRate : 44100;
    clip.channels = 1;
    std::size_t frames = framesFor(seconds, sampleRate);
    std::vector<double> freqs;
    for (double f : frequenciesHz)
        if (f > 0.0 && std::isfinite(f)) freqs.push_back(f);
    if (frames == 0 || freqs.empty()) return clip;
    float amp = clampRange(amplitude, 0.0f, 1.0f);
    clip.samples.assign(frames, 0.0f);
    for (double f : freqs) {
        AudioClip tone = makeTone(f, seconds, sampleRate, waveform, 1.0f);
        for (std::size_t i = 0; i < frames && i < tone.samples.size(); ++i)
            clip.samples[i] += tone.samples[i];
    }
    float scale = amp / static_cast<float>(freqs.size());
    for (float& s : clip.samples) s *= scale;
    clip.name = "chord";
    return clip;
}

// ---- Mixer ------------------------------------------------------------------------
AudioEngine::AudioEngine(int sampleRate)
    : sampleRate_(sampleRate > 0 ? sampleRate : 44100) {}

int AudioEngine::addClip(AudioClip clip) {
    if (!clip.valid()) return -1;
    clips_.push_back(std::move(clip));
    return static_cast<int>(clips_.size()) - 1;
}

const AudioClip* AudioEngine::clip(int clipId) const {
    if (clipId < 0 || static_cast<std::size_t>(clipId) >= clips_.size())
        return nullptr;
    return &clips_[static_cast<std::size_t>(clipId)];
}

void AudioEngine::setListenerForward(Vec3 forward) {
    listenerForward_ = forward.length() > 1e-6f ? forward.normalized()
                                                 : Vec3{0, 0, -1};
}
void AudioEngine::setListenerUp(Vec3 up) {
    listenerUp_ = up.length() > 1e-6f ? up.normalized() : Vec3{0, 1, 0};
}
void AudioEngine::setListenerOrientation(Vec3 forward, Vec3 up) {
    setListenerForward(forward);
    setListenerUp(up);
}
void AudioEngine::setMasterVolume(float volume) {
    masterVolume_ = clampRange(volume, 0.0f, 8.0f);
}

int AudioEngine::play(int clipId, const AudioPlayParams& params) {
    const AudioClip* c = clip(clipId);
    if (c == nullptr) return -1;
    if (!(params.pitch > 0.0f) || !finite(params.pitch)) return -1;
    Voice voice;
    voice.id = nextVoiceId_++;
    voice.clipId = clipId;
    voice.params = params;
    voice.params.volume = clampRange(params.volume, 0.0f, 8.0f);
    voice.params.pan = clampRange(params.pan, -1.0f, 1.0f);
    voice.positionFrames =
        std::max(0.0, params.startSeconds) * c->sampleRate;
    if (params.loop && c->frameCount() > 0)
        voice.positionFrames =
            std::fmod(voice.positionFrames, static_cast<double>(c->frameCount()));
    voices_.push_back(voice);
    return voice.id;
}

bool AudioEngine::stop(int voiceId) {
    auto it = std::find_if(voices_.begin(), voices_.end(),
                           [voiceId](const Voice& v) { return v.id == voiceId; });
    if (it == voices_.end()) return false;
    voices_.erase(it);
    return true;
}

void AudioEngine::stopAll() { voices_.clear(); }

bool AudioEngine::isPlaying(int voiceId) const {
    return std::any_of(voices_.begin(), voices_.end(),
                       [voiceId](const Voice& v) { return v.id == voiceId; });
}

void AudioEngine::renderVoice(Voice& voice, float* out, std::size_t frames) const {
    const AudioClip* c = clip(voice.clipId);
    if (c == nullptr || frames == 0) {
        voice.finished = true;
        return;
    }
    const std::size_t clipFrames = c->frameCount();
    const int channels = c->channels;
    if (!(voice.params.pitch > 0.0f) || !finite(voice.params.pitch)) {
        voice.finished = true;
        return;
    }

    // Gain staging for this render call: master * volume * positional.
    float gain = masterVolume_ * clampRange(voice.params.volume, 0.0f, 8.0f);
    float pan = clampRange(voice.params.pan, -1.0f, 1.0f);
    if (voice.params.positional) {
        Vec3 toSource = voice.params.position - listenerPosition_;
        float distance = toSource.length();
        float minD = std::max(0.001f, voice.params.minDistance);
        float maxD = std::max(minD + 0.001f, voice.params.maxDistance);
        float attenuation;
        if (distance <= minD) {
            attenuation = 1.0f;
        } else if (distance >= maxD) {
            attenuation = 0.0f;
        } else {
            attenuation = (minD / distance) * ((maxD - distance) / (maxD - minD));
        }
        gain *= attenuation;
        if (distance > 1e-6f) {
            Vec3 right = listenerForward_.cross(listenerUp_);
            if (right.length() <= 1e-6f) right = Vec3{1, 0, 0};
            right = right.normalized();
            float positionalPan = (toSource / distance).dot(right);
            pan = clampRange(pan + positionalPan, -1.0f, 1.0f);
        }
    }
    // Equal-power pan law.
    double angle = (static_cast<double>(pan) + 1.0) * 3.14159265358979323846 / 4.0;
    float leftGain = gain * static_cast<float>(std::cos(angle));
    float rightGain = gain * static_cast<float>(std::sin(angle));

    double step = static_cast<double>(voice.params.pitch) *
                  static_cast<double>(c->sampleRate) / sampleRate_;
    for (std::size_t i = 0; i < frames; ++i) {
        if (!voice.params.loop &&
            voice.positionFrames >= static_cast<double>(clipFrames)) {
            voice.finished = true;
            break;
        }
        double pos = voice.positionFrames;
        if (voice.params.loop) {
            pos = std::fmod(pos, static_cast<double>(clipFrames));
            if (pos < 0.0) pos += static_cast<double>(clipFrames);
            voice.positionFrames = pos;
        }
        std::size_t index = static_cast<std::size_t>(pos);
        if (index >= clipFrames) index = clipFrames - 1;
        double frac = pos - static_cast<double>(index);
        std::size_t next = index + 1;
        float sampleL = 0.0f, sampleR = 0.0f;
        for (int ch = 0; ch < channels; ++ch) {
            float s0 = c->samples[index * channels + ch];
            float s1;
            if (next < clipFrames) {
                s1 = c->samples[next * channels + ch];
            } else if (voice.params.loop) {
                s1 = c->samples[ch]; // wrap to first frame
            } else {
                s1 = 0.0f; // fade into the silence after the clip
            }
            float s = static_cast<float>(s0 + (s1 - s0) * frac);
            if (channels == 1) {
                sampleL = s;
                sampleR = s;
            } else if (ch == 0) {
                sampleL = s;
            } else {
                sampleR = s;
            }
        }
        out[i * 2] += sampleL * leftGain;
        out[i * 2 + 1] += sampleR * rightGain;
        voice.positionFrames += step;
        if (voice.params.loop &&
            voice.positionFrames >= static_cast<double>(clipFrames))
            voice.positionFrames =
                std::fmod(voice.positionFrames, static_cast<double>(clipFrames));
    }
    if (!voice.params.loop &&
        voice.positionFrames >= static_cast<double>(clipFrames))
        voice.finished = true;
}

std::vector<float> AudioEngine::render(std::size_t frames) {
    std::vector<float> out(frames * 2, 0.0f);
    if (frames == 0) return out;
    for (Voice& voice : voices_) renderVoice(voice, out.data(), frames);
    voices_.erase(std::remove_if(voices_.begin(), voices_.end(),
                                 [](const Voice& v) { return v.finished; }),
                  voices_.end());
    return out;
}

std::vector<float> AudioEngine::renderSeconds(double seconds) {
    return render(framesFor(seconds, sampleRate_));
}

std::vector<float> AudioEngine::mixScene(Scene& scene, double seconds) {
    std::size_t frames = framesFor(seconds, sampleRate_);
    std::vector<float> out(frames * 2, 0.0f);
    if (frames == 0) return out;

    Registry& registry = scene.registry();
    // Ascending Entity order keeps mixing (and float summation) deterministic
    // regardless of ECS hash-map iteration order.
    std::vector<Entity> entities = registry.entities();
    std::sort(entities.begin(), entities.end());

    for (Entity e : entities) {
        const AudioListener* listener = registry.get<AudioListener>(e);
        if (listener == nullptr) continue;
        Mat4 world = scene.worldMatrix(e);
        listenerPosition_ = world.transformPoint(Vec3{});
        setListenerOrientation(world.transformDirection(Vec3{0, 0, -1}),
                               world.transformDirection(Vec3{0, 1, 0}));
        setMasterVolume(listener->masterVolume);
        break; // first listener wins
    }

    struct PendingSource {
        Entity entity;
        Voice voice;
    };
    std::vector<PendingSource> pending;
    for (Entity e : entities) {
        AudioSource* source = registry.get<AudioSource>(e);
        if (source == nullptr || !source->playing) continue;
        const AudioClip* c = clip(source->clipId);
        if (c == nullptr) continue;
        if (!(source->pitch > 0.0f) || !finite(source->pitch)) continue;
        Voice voice;
        voice.clipId = source->clipId;
        voice.params.volume = source->volume;
        voice.params.pan = source->pan;
        voice.params.pitch = source->pitch;
        voice.params.loop = source->loop;
        voice.params.positional = source->positional;
        voice.params.minDistance = source->minDistance;
        voice.params.maxDistance = source->maxDistance;
        voice.params.position = scene.worldMatrix(e).transformPoint(Vec3{});
        voice.positionFrames =
            std::max(0.0, source->positionSeconds) * c->sampleRate;
        if (source->loop)
            voice.positionFrames = std::fmod(
                voice.positionFrames, static_cast<double>(c->frameCount()));
        pending.push_back(PendingSource{e, voice});
    }

    for (PendingSource& p : pending) renderVoice(p.voice, out.data(), frames);

    for (PendingSource& p : pending) {
        AudioSource* source = registry.get<AudioSource>(p.entity);
        const AudioClip* c = clip(p.voice.clipId);
        if (source == nullptr || c == nullptr) continue;
        if (p.voice.finished && !source->loop) {
            source->playing = false;
            source->positionSeconds = c->durationSeconds();
        } else {
            source->positionSeconds =
                p.voice.positionFrames / c->sampleRate;
        }
    }
    return out;
}

// ---- Measurement ------------------------------------------------------------------
AudioStats measureAudio(const std::vector<float>& samples, int channels) {
    AudioStats stats;
    stats.channels = channels > 0 ? channels : 1;
    stats.sampleCount = samples.size();
    stats.frames = samples.size() / static_cast<std::size_t>(stats.channels);
    double sumSquares = 0.0;
    std::size_t counted = 0;
    for (float s : samples) {
        if (!finite(s)) continue;
        double a = std::fabs(static_cast<double>(s));
        if (a > stats.peak) stats.peak = a;
        sumSquares += static_cast<double>(s) * s;
        ++counted;
    }
    stats.rms = counted > 0 ? std::sqrt(sumSquares / counted) : 0.0;
    return stats;
}

AudioStats measureAudio(const AudioClip& clip) {
    return measureAudio(clip.samples, clip.channels);
}

// ---- ALSA output --------------------------------------------------------------------
#if defined(__linux__)
namespace {

// ALSA ABI, resolved at runtime from libasound.so.2 so the engine has no
// link-time ALSA dependency. Enum values from alsa/pcm.h:
//   SND_PCM_STREAM_PLAYBACK = 0, SND_PCM_ACCESS_RW_INTERLEAVED = 3,
//   SND_PCM_FORMAT_S16_LE = 2. snd_pcm_t is opaque; frame counts are
//   long / unsigned long (snd_pcm_sframes_t / snd_pcm_uframes_t).
constexpr int kAlsaStreamPlayback = 0;
constexpr int kAlsaAccessRwInterleaved = 3;
constexpr int kAlsaFormatS16Le = 2;

using SndPcmOpenFn = int (*)(void** pcm, const char* name, int stream, int mode);
using SndPcmCloseFn = int (*)(void* pcm);
using SndPcmSetParamsFn = int (*)(void* pcm, int format, int access,
                                  unsigned int channels, unsigned int rate,
                                  int softResample, unsigned int latencyUs);
using SndPcmWriteiFn = long (*)(void* pcm, const void* buffer,
                                unsigned long frames);
using SndPcmDrainFn = int (*)(void* pcm);
using SndPcmRecoverFn = int (*)(void* pcm, int error, int silent);
using SndStrerrorFn = const char* (*)(int error);
using SndErrorHandler = void (*)(const char* file, int line,
                                 const char* function, int error,
                                 const char* format, ...);
using SndLibErrorSetHandlerFn = int (*)(SndErrorHandler handler);

void silentAlsaErrorHandler(const char*, int, const char*, int, const char*, ...) {}

struct AlsaLibrary {
    void* handle = nullptr;
    SndPcmOpenFn pcmOpen = nullptr;
    SndPcmCloseFn pcmClose = nullptr;
    SndPcmSetParamsFn pcmSetParams = nullptr;
    SndPcmWriteiFn pcmWritei = nullptr;
    SndPcmDrainFn pcmDrain = nullptr;
    SndPcmRecoverFn pcmRecover = nullptr;
    SndStrerrorFn strerrorFn = nullptr;
    SndLibErrorSetHandlerFn setErrorHandler = nullptr;

    ~AlsaLibrary() {
        if (handle != nullptr) dlclose(handle);
    }
    AlsaLibrary() = default;
    AlsaLibrary(const AlsaLibrary&) = delete;
    AlsaLibrary& operator=(const AlsaLibrary&) = delete;

    std::string errorString(int code) const {
        if (strerrorFn != nullptr) {
            const char* text = strerrorFn(code);
            if (text != nullptr) return text;
        }
        return "ALSA error " + std::to_string(code);
    }
};

template <typename Fn>
bool resolveSymbol(void* handle, const char* name, Fn& fn) {
    void* symbol = dlsym(handle, name);
    if (symbol == nullptr) return false;
    // memcpy instead of a cast: ISO C++ forbids object<->function pointer casts.
    std::memcpy(&fn, &symbol, sizeof(fn));
    return true;
}

// Returns false with `error` set when the library or a required symbol is
// missing. snd_pcm_drain/recover and the error-handler setter are optional.
bool loadAlsa(AlsaLibrary& lib, std::string& error) {
    dlerror(); // clear stale error
    lib.handle = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
    if (lib.handle == nullptr) {
        const char* dlError = dlerror();
        error = std::string("libasound.so.2 could not be loaded") +
                (dlError != nullptr ? std::string(": ") + dlError : "");
        return false;
    }
    struct Required {
        const char* name;
        bool ok;
    };
    Required required[] = {
        {"snd_pcm_open", resolveSymbol(lib.handle, "snd_pcm_open", lib.pcmOpen)},
        {"snd_pcm_close", resolveSymbol(lib.handle, "snd_pcm_close", lib.pcmClose)},
        {"snd_pcm_set_params",
         resolveSymbol(lib.handle, "snd_pcm_set_params", lib.pcmSetParams)},
        {"snd_pcm_writei", resolveSymbol(lib.handle, "snd_pcm_writei", lib.pcmWritei)},
        {"snd_strerror", resolveSymbol(lib.handle, "snd_strerror", lib.strerrorFn)},
    };
    for (const Required& r : required) {
        if (!r.ok) {
            error = std::string("libasound.so.2 is missing required symbol ") + r.name;
            return false;
        }
    }
    resolveSymbol(lib.handle, "snd_pcm_drain", lib.pcmDrain);
    resolveSymbol(lib.handle, "snd_pcm_recover", lib.pcmRecover);
    resolveSymbol(lib.handle, "snd_lib_error_set_handler", lib.setErrorHandler);
    return true;
}

// RAII: silence ALSA's stderr diagnostics for the scope, restore the default
// handler afterwards. (A pre-existing custom handler is not preserved.)
struct AlsaErrorSilencer {
    SndLibErrorSetHandlerFn setter = nullptr;
    explicit AlsaErrorSilencer(const AlsaLibrary& lib) : setter(lib.setErrorHandler) {
        if (setter != nullptr) setter(&silentAlsaErrorHandler);
    }
    ~AlsaErrorSilencer() {
        if (setter != nullptr) setter(nullptr);
    }
};

} // namespace

AudioOutputStatus probeAudioOutput() {
    AudioOutputStatus status;
    AlsaLibrary lib;
    std::string error;
    if (!loadAlsa(lib, error)) {
        status.alsaLibraryPresent = lib.handle != nullptr;
        status.deviceAvailable = false;
        status.status = error;
        return status;
    }
    status.alsaLibraryPresent = true;
    void* pcm = nullptr;
    int rc;
    {
        AlsaErrorSilencer silencer(lib);
        rc = lib.pcmOpen(&pcm, "default", kAlsaStreamPlayback, 0);
    }
    if (rc < 0 || pcm == nullptr) {
        status.deviceAvailable = false;
        status.status = "ALSA library present, but opening 'default' playback "
                        "device failed: " +
                        lib.errorString(rc) + " (rc=" + std::to_string(rc) + ")";
        return status;
    }
    lib.pcmClose(pcm);
    status.deviceAvailable = true;
    status.status = "ALSA 'default' playback device opened successfully";
    return status;
}

bool playAudioAlsa(const AudioClip& clip, std::string& error) {
    if (!clip.valid()) {
        error = "cannot play invalid audio clip via ALSA";
        return false;
    }
    AlsaLibrary lib;
    if (!loadAlsa(lib, error)) return false;
    AlsaErrorSilencer silencer(lib);

    void* pcm = nullptr;
    int rc = lib.pcmOpen(&pcm, "default", kAlsaStreamPlayback, 0);
    if (rc < 0 || pcm == nullptr) {
        error = "opening ALSA 'default' playback device failed: " +
                lib.errorString(rc) + " (rc=" + std::to_string(rc) + ")";
        return false;
    }
    auto closePcm = [&lib, &pcm]() {
        if (pcm != nullptr) lib.pcmClose(pcm);
        pcm = nullptr;
    };

    rc = lib.pcmSetParams(pcm, kAlsaFormatS16Le, kAlsaAccessRwInterleaved,
                          static_cast<unsigned int>(clip.channels),
                          static_cast<unsigned int>(clip.sampleRate),
                          /*softResample=*/1, /*latencyUs=*/500000);
    if (rc < 0) {
        error = "configuring ALSA device (S16_LE, " +
                std::to_string(clip.channels) + "ch, " +
                std::to_string(clip.sampleRate) + "Hz) failed: " +
                lib.errorString(rc) + " (rc=" + std::to_string(rc) + ")";
        closePcm();
        return false;
    }

    std::vector<std::int16_t> pcm16(clip.samples.size());
    for (std::size_t i = 0; i < clip.samples.size(); ++i)
        pcm16[i] = floatToS16(clip.samples[i]);

    const std::size_t totalFrames = clip.frameCount();
    const std::size_t channels = static_cast<std::size_t>(clip.channels);
    std::size_t written = 0;
    bool recoveredOnce = false;
    while (written < totalFrames) {
        std::size_t chunk = std::min<std::size_t>(4096, totalFrames - written);
        long result = lib.pcmWritei(pcm, pcm16.data() + written * channels,
                                    static_cast<unsigned long>(chunk));
        if (result < 0) {
            int writeError = static_cast<int>(result);
            if (!recoveredOnce && lib.pcmRecover != nullptr &&
                lib.pcmRecover(pcm, writeError, 1) >= 0) {
                recoveredOnce = true;
                continue; // retry the same chunk once after recovery
            }
            error = "ALSA write failed after " + std::to_string(written) + "/" +
                    std::to_string(totalFrames) + " frames: " +
                    lib.errorString(writeError) +
                    " (rc=" + std::to_string(writeError) + ")";
            closePcm();
            return false;
        }
        if (result == 0) {
            error = "ALSA write made no progress after " +
                    std::to_string(written) + " frames";
            closePcm();
            return false;
        }
        written += static_cast<std::size_t>(result);
        recoveredOnce = false;
    }
    if (lib.pcmDrain != nullptr) lib.pcmDrain(pcm);
    closePcm();
    error.clear();
    return true;
}

#else // !__linux__

AudioOutputStatus probeAudioOutput() {
    AudioOutputStatus status;
    status.alsaLibraryPresent = false;
    status.deviceAvailable = false;
    status.status = "ALSA output is only implemented on Linux";
    return status;
}

bool playAudioAlsa(const AudioClip&, std::string& error) {
    error = "ALSA output is only implemented on Linux";
    return false;
}

#endif

} // namespace engine
