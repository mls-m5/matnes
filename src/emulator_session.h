#pragma once

#include "audio_output.h"
#include "debug_tools.h"
#include "debug_view.h"
#include "machine.h"
#include "nes_ppu.h"
#include "recording.h"
#include "screen_frames.h"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>

namespace matnes {
// Display-locked pacing (owner decision, roadmap F): one emulated picture per
// display refresh when the rates are close, never a catch-up storm.
// Each callback adds elapsed * picturesPerSecond to a debt and runs the
// rounded amount (0..maxPerCallback); the remainder is clamped to +-0.45, so a
// 60.10 Hz machine on a 60.00 Hz display runs exactly one picture per refresh
// (0.17 % slower) instead of doubling a picture every few seconds.
//
// Slow displays (below ~45 Hz: a 4K TV at 30 Hz, a 25 Hz mode, or a slow
// swap) get several pictures per refresh so the game keeps full speed: up to
// maxPerCallback in the normal modes, and in locked mode `multiple()` = 2 (3
// below 22 Hz) per refresh. Frontends may blend the last two pictures then
// (EmulatorSession::blendPictures), so 30 Hz flicker shows as transparency.
class FramePacer {
public:
    static constexpr int maxPerCallback = 4;     // Absolute cap per refresh.
    static constexpr int maxPerNormalRefresh = 2; // Cap while the display runs at 45 Hz or more.
    static constexpr double slowDisplayHz = 45.0;
    explicit FramePacer(double picturesPerSecond = 60.0) : _rate(picturesPerSecond) {}
    void setRate(double picturesPerSecond) { _rate = picturesPerSecond; }
    // Nominal rate, or in locked mode the measured display rate * pictures per refresh.
    double rate() const { return _locked ? displayHz() * lockedPicturesPerRefresh(displayHz()) : _rate; }
    // Locked: exactly one picture every `divider()` refreshes (1 up to ~75 Hz,
    // 2 above; `multiple()` per refresh below 45 Hz), whatever the machine's
    // own rate; emulated speed follows the display. Used for the PAL machine
    // locked to the display.
    void setLocked(bool locked) { _locked = locked; }
    bool locked() const { return _locked; }
    double displayHz() const { return 1.0 / _interval; }
    unsigned divider() const { return displayHz() > 75.0 ? 2u : 1u; }
    unsigned multiple() const { return lockedMultiple(displayHz()); }
    static unsigned lockedMultiple(double hz) { return hz < 22.0 ? 3u : hz < slowDisplayHz ? 2u : 1u; }
    // Locked pictures per refresh at a display rate: 1/2 above 75 Hz, 1, 2 or 3.
    static double lockedPicturesPerRefresh(double hz) {
        return hz > 75.0 ? 0.5 : static_cast<double>(lockedMultiple(hz));
    }
    // About how many new pictures each refresh carries (blending, diagnosis).
    double picturesPerRefresh() const { return _locked ? lockedPicturesPerRefresh(displayHz()) : _rate * _interval; }
    // Timestamps in seconds; the first call after reset() runs one picture.
    int picturesFor(double now);
    void reset() { _last.reset(); _debt = 0; }
private:
    double _rate;
    std::optional<double> _last;
    double _debt = 0;
    bool _locked = false;
    double _interval = 1.0 / 60.0; // Smoothed display refresh interval.
    uint64_t _callbacks = 0;
    uint64_t _measured = 0;
};

// Showing the last two emulated pictures mixed 50/50: Auto blends only when
// the display gets two or more new pictures per refresh (slow displays), so
// flicker and transparency tricks stay visible; never at 1 per refresh.
enum class BlendMode : uint8_t { Auto, Off, On };

// Roadmap F: what the display actually showed. present() is called once per
// display refresh with the picture number on screen; a new number is one
// texture upload, the same number again a repeated presentation, and a jump
// of more than one a skipped picture (never shown).
struct PresentationStats {
    uint64_t presentations = 0;
    uint64_t newPictures = 0; // = texture uploads.
    uint64_t repeats = 0;
    uint64_t skipped = 0;
};
class PresentationLog {
public:
    void present(uint64_t pictureNumber);
    const PresentationStats &stats() const { return _stats; }
    void reset() { *this = {}; }
private:
    PresentationStats _stats;
    std::optional<uint64_t> _last;
};

// Wall-clock cost of one stage per display refresh, in milliseconds, with a
// 0.1 ms histogram (up to 100 ms) for percentiles. Measured by the frontend.
class StageTiming {
public:
    void add(double milliseconds);
    uint64_t count() const { return _count; }
    double mean() const { return _count ? _sum / static_cast<double>(_count) : 0.0; }
    double max() const { return _max; }
    double percentile(double fraction) const;
private:
    std::array<uint32_t, 1001> _buckets{};
    uint64_t _count = 0;
    double _sum = 0;
    double _max = 0;
};

// How the machine clock is chosen when a ROM is loaded.
enum class RegionMode : uint8_t {
    Auto,      // Default: the board profile's presentation hint (see resolveMode).
    Hz60,      // NTSC machine, 60 Hz, for every ROM (European ones included).
    Pal50,     // PAL machine at its exact 50.007 Hz (original speed and pitch).
    Profile,   // The board profile's region at its own rate.
    PalLocked, // PAL machine, one picture per display refresh (no judder).
};
// Auto -> the known dump's hint; unknown PAL dumps -> PalLocked (always safe);
// NTSC -> Hz60. Other modes are returned unchanged.
RegionMode resolveMode(RegionMode mode, const BoardProfile *profile);
const char *regionModeName(RegionMode mode);

// One emulator for any frontend: native SDL and the web page share this.
// No GL, audio device, wall clock or file I/O; the frontend passes time in.
class EmulatorSession {
public:
    // Replaces any running machine. On failure nothing keeps running and
    // error() explains why. The ROM bytes are not kept beyond the machine.
    bool load(std::span<const uint8_t> nesFile, RegionMode mode = RegionMode::Auto);
    bool load(cartrige::RomData rom, RegionMode mode = RegionMode::Auto);
    // The file name's region (romfile::regionFromName) for the .nes bytes given
    // to load(span) from now on; used only when the header and the known-dump
    // table give none.
    void setNameRegion(cartrige::NameRegion region) { _nameRegion = region; }
    // Explicit board profile for dumps that cannot be identified (e.g. own
    // FME-7 programs); the machine runs the profile's region at its own rate.
    bool load(cartrige::RomData rom, const ExplicitProfile &profile);
    RegionMode mode() const { return _mode; } // Resolved, never Auto while loaded.
    void unload();
    bool loaded() const { return _machine != nullptr; }

    // Emulates the pictures due at `nowSeconds` (paced) and returns how many.
    // Paused or unloaded sessions emulate nothing; errors unload the machine.
    // `limit` caps the pictures of this call (e.g. a fixed --exit-after count).
    int advance(double nowSeconds, int limit = FramePacer::maxPerCallback);
    // Exactly one picture, ignoring time (tests, single stepping).
    bool stepPicture();
    // Debugger single step: run CPU cycles until the next instruction boundary.
    bool stepInstruction();

    // E4 audio: PCM at `sampleRate` from emulated time (0 disables). The
    // frontend drains it after advance() and reports its device queue so the
    // output rate follows the actual speed (+-0.5 %). Load, pause and unload
    // empty the queue.
    void setAudioRate(unsigned sampleRate);
    // Expansion audio gain (0..audio::maxExpansionLevel, clamped); a
    // presentation setting, not emulated state.
    void setExpansionLevel(float level);
    float expansionLevel() const { return _audioTap.expansionLevel; }
    std::size_t readAudio(std::span<float> out);      // Real samples copied.
    std::size_t audioAvailable() const { return _audio ? _audio->ring().size() : 0; }
    void setAudioBacklog(std::size_t queued, std::size_t target);
    const audio::PcmGenerator *audio() const { return _audio.get(); }

    // ST3 (frontend part): quick slots, rewind and input recording, all
    // between pictures through saveMachineState/loadMachineState.
    static constexpr int slotCount = 10;
    bool saveSlot(int slot);                       // false + error() on failure.
    bool loadSlot(int slot);
    bool hasSlot(int slot) const;
    const std::string *slotState(int slot) const;  // Raw savestate bytes or null.
    bool importSlot(int slot, std::string state);  // Loads it too (web upload).
    // Rewind: one state every `rewindInterval` pictures (2 s at 60 Hz) in a
    // ring of `rewindCapacity`; each rewindStep() goes back one state.
    static constexpr uint64_t rewindInterval = 120;
    static constexpr std::size_t rewindCapacity = 60;
    bool rewindStep();
    std::size_t rewindDepth() const { return _rewind.size(); }
    // Recording from the frontend's held buttons, starting from a savestate.
    bool startRecording();
    std::optional<std::string> stopRecording(); // .mnr text, or nothing if not recording.
    bool recording() const { return _recorder.has_value(); }
    // Playback replaces live input until the recording ends.
    bool play(const Recording &recording);
    bool playing() const { return _playback.has_value(); }
    uint64_t playbackFrame() const { return _playbackFrame; }

    // DBG2: debugging adds a RAM snapshot per picture (for "changed since the
    // last picture"), the debug port ($401B) text and RAM search locks.
    // Views only read; none of this changes emulated timing.
    void setDebugging(bool enabled);
    bool debugging() const { return _debugging; }
    const debugview::Ram &previousRam() const { return _previousRam; }
    debugview::RamSearch &ramSearch() { return _ramSearch; }
    const std::string &debugPortText() const { return _debugPort.text(); }
    Machine *mutableMachine() { return _machine.get(); }

    // The single place between pictures where frontends may save or load
    // state, record input or fill a rewind buffer (ST3). Called after every
    // completed picture, never in the middle of one.
    using PictureHook = std::function<void(EmulatorSession &)>;
    void setBetweenPictures(PictureHook hook) { _betweenPictures = std::move(hook); }

    // Drawing option for NesPpu (see NesPpu::setSpriteLimit); applied now and
    // to every later load. Default: hardware limit, as tests and replays need.
    void setSpriteLimit(bool hardware);
    bool spriteLimit() const { return _spriteLimit; }

    // Graphics analysis (sprite dump, level map): attached to the NES PPU now
    // and after every load; detached while run-ahead looks into the future,
    // so it only sees the pictures that really happen. nullptr detaches.
    void setPpuObserver(PpuObserver *observer);
    PpuObserver *ppuObserver() const { return _ppuObserver; }

    // Slow displays: mix the last two pictures (see BlendMode). The frontend
    // asks after advance() and draws ScreenFrames::previous() with completed().
    void setBlend(BlendMode mode) { _blend = mode; }
    BlendMode blend() const { return _blend; }
    bool blendPictures() const {
        return _blend == BlendMode::On || (_blend == BlendMode::Auto && _pacer.picturesPerRefresh() >= 1.5);
    }
    // Measured display rate and pictures per refresh (diagnosis, titles).
    const FramePacer &pacer() const { return _pacer; }

    // Battery saves (the frontend owns the files, see save_ram.h): after
    // load(), loadBatteryRam() with the .sav bytes; write batteryRam() when
    // batteryRamDirty() (on unload, quit and periodically), then
    // markBatteryRamSaved(). Savestates keep containing the RAM as before.
    bool hasBatteryRam() const { return _machine && _machine->cartridge().hasBatteryRam(); }
    std::span<const uint8_t> batteryRam() const {
        return _machine ? _machine->cartridge().batteryRam() : std::span<const uint8_t>{};
    }
    bool batteryRamDirty() const { return _machine && _machine->cartridge().batteryRamDirty(); }
    void markBatteryRamSaved() {
        if (_machine) _machine->mutableCartridge().markBatteryRamSaved();
    }
    bool loadBatteryRam(std::span<const uint8_t> bytes) {
        return _machine && _machine->mutableCartridge().loadBatteryRam(bytes);
    }

    void setPaused(bool paused);
    bool paused() const { return _paused; }
    // Held buttons (button::*) per pad; also cleared on load, pause and unload.
    void setButtons(unsigned port, uint8_t mask);
    void releaseButtons();
    void reset();

    // The picture to show (null without a machine). It is the session's own
    // copy of the newest PPU picture, or with run-ahead the picture N frames
    // ahead; one publish per emulated picture, stable across loads.
    const ScreenFrames *frames() const;

    // LAT: run-ahead 0..2. After each real picture the session saves the
    // state, emulates N more pictures with the same input (no audio, no debug
    // port, no hooks), shows the last of them and restores the state. The
    // real timeline, audio and replays are unchanged; a press shows N
    // pictures earlier. Costs N extra pictures plus a save and load each.
    void setRunAhead(int pictures);
    int runAhead() const { return _runAhead; }
    uint64_t pictureNumber() const;
    const Machine *machine() const { return _machine.get(); }
    Region region() const;
    double picturesPerSecond() const;
    const std::string &error() const { return _error; }
    const std::string &description() const { return _description; }

private:
    std::unique_ptr<Machine> _machine;
    FramePacer _pacer;
    BlendMode _blend = BlendMode::Auto;
    // Locked mode: display rate used for the audio speed. Smoothed far more
    // than the pacer's estimate and snapped to standard refresh rates, so
    // frame-time jitter never reaches the pitch (see lockedAudioSpeed()).
    double _audioDisplayHz = 0.0;
    std::deque<double> _recentIntervals; // Raw refresh intervals (audio warm-up).
    std::optional<double> _lastAdvance;
    uint32_t _audioSamples = 0;
    double lockedAudioSpeed();
    PictureHook _betweenPictures;
    RegionMode _mode = RegionMode::Hz60;
    cartrige::NameRegion _nameRegion = cartrige::NameRegion::Unknown;
    int _runAhead = 0;
    ScreenFrames _presented;
    void present();
    bool _spriteLimit = true;
    PpuObserver *_ppuObserver = nullptr;
    NesPpu *nesPpu();
    bool _debugging = false;
    debugview::Ram _previousRam{};
    debugview::RamSearch _ramSearch;
    DebugPort _debugPort;
    void beforePicture();
    bool start(std::unique_ptr<Cartridge> cartridge, RegionMode mode);
    void afterPicture();
    std::array<std::optional<std::string>, slotCount> _slots;
    std::deque<std::string> _rewind;
    uint64_t _picturesSinceLoad = 0;
    std::array<uint8_t, 2> _pads{};
    struct Rec {
        Recording header;
        InputRecorder recorder;
        uint64_t frames = 0;
    };
    std::optional<Rec> _recorder;
    std::optional<Recording> _playback;
    uint64_t _playbackFrame = 0;
    void startAudio();
    struct AudioTap final : ICycleListener {
        const Apu2A03 *apu = nullptr;
        audio::PcmGenerator *pcm = nullptr;
        const Cartridge *expansion = nullptr; // Set only for boards with expansion audio.
        float expansionLevel = audio::defaultExpansionLevel;
        audio::ApuMixer mixer;
        void onCpuCycle() override {
            pcm->onCpuCycle(mixer(*apu) + (expansion ? expansionLevel * expansion->expansionAudio() : 0.0f));
        }
    };
    unsigned _sampleRate = 0;
    std::unique_ptr<audio::PcmGenerator> _audio;
    AudioTap _audioTap;
    bool _paused = false;
    std::string _error;
    std::string _description;
};

// NES pictures per second for a region: master / (divider * dots per picture).
double picturesPerSecond(const TimingProfile &timing);
} // namespace matnes
