#include "emulator_session.h"

#include "apu2a03.h"
#include "board_profile.h"
#include "nes_ppu.h"
#include "savestate.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <sstream>
#include <vector>

namespace matnes {
double picturesPerSecond(const TimingProfile &timing) {
    const double master = static_cast<double>(timing.masterHzNumerator) / static_cast<double>(timing.masterHzDenominator);
    double dots = 341.0 * timing.scanlines;
    if (timing.oddFrameSkip) dots -= 0.5; // Every other picture is one dot short with rendering on.
    return master / timing.ppuDivider / dots;
}

int FramePacer::picturesFor(double now) {
    if (!_last) {
        _last = now;
        _debt = 0;
        _callbacks = 1;
        return 1;
    }
    double elapsed = std::max(0.0, now - *_last);
    _last = now;
    // The cap comes from the rate measured so far, so one late refresh at
    // 60 Hz never counts as a slow display.
    const int cap = displayHz() < slowDisplayHz ? maxPerCallback : maxPerNormalRefresh;
    if (elapsed > 0.002 && elapsed < 0.2) { // Ignore pauses and hidden tabs.
        _interval = _measured++ == 0 ? elapsed : _interval + 0.1 * (elapsed - _interval);
    }
    if (elapsed >= 0.2) elapsed = _interval; // A pause or hidden tab counts as one refresh: no catch-up.
    if (_locked) {
        if (divider() > 1) return (_callbacks++ % divider()) == 0 ? 1 : 0;
        return static_cast<int>(multiple()); // 1, or 2-3 on a slow display (full speed).
    }
    _debt += elapsed * _rate;
    const auto pictures = static_cast<int>(std::clamp(std::lround(_debt), 0L, static_cast<long>(cap)));
    // Keep only a small remainder: drift is absorbed (display lock) and a
    // long pause or hidden tab never turns into a burst of pictures.
    _debt = std::clamp(_debt - pictures, -0.45, 0.45);
    return pictures;
}

void PresentationLog::present(uint64_t pictureNumber) {
    ++_stats.presentations;
    if (_last && *_last == pictureNumber) {
        ++_stats.repeats;
    } else {
        ++_stats.newPictures;
        if (_last && pictureNumber > *_last + 1) _stats.skipped += pictureNumber - *_last - 1;
    }
    _last = pictureNumber;
}

void StageTiming::add(double milliseconds) {
    ++_count;
    _sum += milliseconds;
    _max = std::max(_max, milliseconds);
    const auto bucket = static_cast<std::size_t>(std::clamp(milliseconds * 10.0, 0.0, 1000.0));
    ++_buckets[bucket];
}

double StageTiming::percentile(double fraction) const {
    if (_count == 0) return 0.0;
    const auto wanted = static_cast<uint64_t>(std::ceil(fraction * static_cast<double>(_count)));
    uint64_t seen = 0;
    for (std::size_t i = 0; i < _buckets.size(); ++i) {
        seen += _buckets[i];
        if (seen >= wanted) return static_cast<double>(i + 1) / 10.0;
    }
    return 100.0;
}

RegionMode resolveMode(RegionMode mode, const BoardProfile *profile) {
    if (mode != RegionMode::Auto) return mode;
    if (!profile) return RegionMode::Hz60;
    switch (profile->presentation) {
    case PresentationHint::NtscMachine: return RegionMode::Hz60;
    case PresentationHint::PalLocked: return RegionMode::PalLocked;
    default: return profile->region == Region::Pal ? RegionMode::PalLocked : RegionMode::Hz60;
    }
}

const char *regionModeName(RegionMode mode) {
    switch (mode) {
    case RegionMode::Auto: return "auto";
    case RegionMode::Hz60: return "60hz";
    case RegionMode::Pal50: return "pal";
    case RegionMode::Profile: return "profile";
    case RegionMode::PalLocked: return "pal-locked";
    }
    return "?";
}

bool EmulatorSession::load(std::span<const uint8_t> nesFile, RegionMode mode) {
    unload();
    try {
        std::istringstream input(std::string(reinterpret_cast<const char *>(nesFile.data()), nesFile.size()),
                                 std::ios::binary);
        auto rom = cartrige::loadRom(input);
        rom.nameRegion = _nameRegion;
        return load(std::move(rom), mode);
    } catch (const std::exception &e) {
        _error = e.what();
        return false;
    }
}

bool EmulatorSession::load(cartrige::RomData rom, const ExplicitProfile &profile) {
    unload();
    try {
        return start(std::make_unique<Cartridge>(std::move(rom), profile), RegionMode::Profile);
    } catch (const std::exception &e) {
        _error = e.what();
        return false;
    }
}

bool EmulatorSession::load(cartrige::RomData rom, RegionMode mode) {
    unload();
    try {
        return start(std::make_unique<Cartridge>(std::move(rom)), mode);
    } catch (const std::exception &e) {
        _audio.reset();
        _machine.reset();
        _error = e.what();
        return false;
    }
}

bool EmulatorSession::start(std::unique_ptr<Cartridge> cartridge, RegionMode mode) {
    try {
        const Region profileRegion = cartridge->profile() ? cartridge->profile()->region : Region::Ntsc;
        mode = resolveMode(mode, cartridge->profile() ? &*cartridge->profile() : nullptr);
        Region region = profileRegion;
        if (mode == RegionMode::Hz60) region = Region::Ntsc;
        if (mode == RegionMode::Pal50 || mode == RegionMode::PalLocked) region = Region::Pal;
        _description = cartridge->profile() ? describeBoard(*cartridge->profile(), cartridge->rom()) : std::string{};
        if (region != profileRegion) _description += std::string(" machine=") + regionName(region);
        _description += std::string(" mode=") + regionModeName(mode);
        _mode = mode;
        _machine = std::make_unique<Machine>(std::move(cartridge), std::make_unique<NesPpu>(),
                                             std::make_unique<Apu2A03>(region), nullptr, region);
        _pacer = FramePacer(matnes::picturesPerSecond(_machine->timing()));
        _pacer.setLocked(mode == RegionMode::PalLocked);
        setSpriteLimit(_spriteLimit);
        setPpuObserver(_ppuObserver);
        _ramSearch = {};
        startAudio();
        _debugPort = DebugPort{};
        setDebugging(_debugging);
        _paused = false;
        return true;
    } catch (const std::exception &e) {
        _audio.reset();
        _machine.reset();
        _error = e.what();
        return false;
    }
}

void EmulatorSession::unload() {
    _slots = {};
    _rewind.clear();
    _picturesSinceLoad = 0;
    _pads = {};
    _recorder.reset();
    _playback.reset();
    _audio.reset();
    _machine.reset();
    _pacer.reset();
    _audioDisplayHz = 0.0;
    _error.clear();
    _description.clear();
    _paused = false;
}

bool EmulatorSession::stepPicture() {
    if (!_machine) return false;
    try {
        // Two pictures of the slowest region as a hard budget per picture.
        beforePicture();
        if (_machine->runUntilFrame(2 * 33248)) {
            _ramSearch.apply(*_machine); // Value locks hold between pictures.
            afterPicture();
            if (_betweenPictures) _betweenPictures(*this);
            if (_runAhead == 0) {
                present();
                return true;
            }
            // Run-ahead: look N pictures into the future with the same input,
            // show that picture, then go back. Nothing of it is kept.
            const std::string state = saveMachineState(*_machine);
            _machine->setCycleListener(nullptr); // No audio from the future.
            _machine->observeBus(nullptr);       // No debug port output twice.
            if (auto *ppu = _ppuObserver ? nesPpu() : nullptr) ppu->setObserver(nullptr);
            for (int i = 0; i < _runAhead; ++i) {
                if (!_machine->runUntilFrame(2 * 33248)) throw std::runtime_error("run-ahead: no picture");
            }
            present();
            loadMachineState(*_machine, state);
            if (_audio) _machine->setCycleListener(&_audioTap);
            if (_debugging) _machine->observeBus(&_debugPort);
            if (auto *ppu = _ppuObserver ? nesPpu() : nullptr) ppu->setObserver(_ppuObserver);
            return true;
        }
        _error = "no picture within the cycle budget";
    } catch (const std::exception &e) {
        _error = e.what();
    }
    _audio.reset();
    _machine.reset(); // Never leave a loop running against a broken machine.
    return false;
}

void EmulatorSession::startAudio() {
    _audio.reset();
    if (_machine) _machine->setCycleListener(nullptr);
    if (!_machine || _sampleRate == 0) return;
    const auto *apu = dynamic_cast<const Apu2A03 *>(&_machine->apuClock());
    if (!apu) return;
    const TimingProfile &t = _machine->timing();
    const double cpuHz = static_cast<double>(t.masterHzNumerator) /
                         (static_cast<double>(t.masterHzDenominator) * t.cpuDivider);
    _audio = std::make_unique<audio::PcmGenerator>(cpuHz, _sampleRate);
    _audioTap.apu = apu;
    _audioTap.mixer = {};
    _audioTap.expansion = _machine->cartridge().hasExpansionAudio() ? &_machine->cartridge() : nullptr;
    _audioTap.pcm = _audio.get();
    _machine->setCycleListener(&_audioTap);
}

void EmulatorSession::setExpansionLevel(float level) {
    _audioTap.expansionLevel = std::clamp(level, 0.0f, audio::maxExpansionLevel);
}

void EmulatorSession::setAudioRate(unsigned sampleRate) {
    _sampleRate = sampleRate;
    startAudio();
}

std::size_t EmulatorSession::readAudio(std::span<float> out) {
    if (!_audio) {
        std::fill(out.begin(), out.end(), 0.0f);
        return 0;
    }
    return _audio->ring().pop(out);
}

void EmulatorSession::setAudioBacklog(std::size_t queued, std::size_t target) {
    if (_audio) _audio->setBacklog(queued, target);
}

void EmulatorSession::beforePicture() {
    if (_debugging) _previousRam = debugview::readRam(*_machine);
    if (_playback) {
        if (_playbackFrame >= _playback->frames) {
            _playback.reset(); // Finished: live input again.
            releaseButtons();
        } else {
            const auto pads = _playback->padsAt(_playbackFrame++);
            _machine->setButtons(0, pads[0]);
            _machine->setButtons(1, pads[1]);
            _pads = pads;
        }
    }
    if (_recorder) _recorder->recorder.frame(_recorder->frames++, _pads);
}

void EmulatorSession::afterPicture() {
    ++_picturesSinceLoad;
    if (_picturesSinceLoad % rewindInterval == 0) {
        _rewind.push_back(saveMachineState(*_machine));
        if (_rewind.size() > rewindCapacity) _rewind.pop_front();
    }
}

bool EmulatorSession::saveSlot(int slot) {
    if (!_machine || slot < 0 || slot >= slotCount) return false;
    try {
        _slots[static_cast<std::size_t>(slot)] = saveMachineState(*_machine);
        return true;
    } catch (const std::exception &e) {
        _error = e.what();
        return false;
    }
}

bool EmulatorSession::loadSlot(int slot) {
    if (!_machine || slot < 0 || slot >= slotCount || !_slots[static_cast<std::size_t>(slot)]) return false;
    try {
        loadMachineState(*_machine, *_slots[static_cast<std::size_t>(slot)]); // Unchanged on failure.
    } catch (const std::exception &e) {
        _error = e.what();
        return false;
    }
    releaseButtons();
    _pacer.reset();
    _audioDisplayHz = 0.0;
    if (_audio) _audio->reset();
    return true;
}

bool EmulatorSession::hasSlot(int slot) const {
    return slot >= 0 && slot < slotCount && _slots[static_cast<std::size_t>(slot)].has_value();
}

const std::string *EmulatorSession::slotState(int slot) const {
    return hasSlot(slot) ? &*_slots[static_cast<std::size_t>(slot)] : nullptr;
}

bool EmulatorSession::importSlot(int slot, std::string state) {
    if (slot < 0 || slot >= slotCount) return false;
    auto previous = std::move(_slots[static_cast<std::size_t>(slot)]);
    _slots[static_cast<std::size_t>(slot)] = std::move(state);
    if (loadSlot(slot)) return true;
    _slots[static_cast<std::size_t>(slot)] = std::move(previous);
    return false;
}

bool EmulatorSession::rewindStep() {
    if (!_machine || _rewind.empty()) return false;
    try {
        loadMachineState(*_machine, _rewind.back());
    } catch (const std::exception &e) {
        _error = e.what();
        return false;
    }
    if (_rewind.size() > 1) _rewind.pop_back(); // Keep the oldest point to land on.
    _picturesSinceLoad = 0;
    _pacer.reset();
    _audioDisplayHz = 0.0;
    if (_audio) _audio->reset();
    return true;
}

bool EmulatorSession::startRecording() {
    if (!_machine || _playback) return false;
    try {
        Rec rec;
        rec.header.romCrc = prgChrCrc32(_machine->cartridge().rom());
        rec.header.region = _machine->timing().region;
        rec.header.startState = saveMachineState(*_machine);
        _recorder = std::move(rec);
        return true;
    } catch (const std::exception &e) {
        _error = e.what();
        return false;
    }
}

std::optional<std::string> EmulatorSession::stopRecording() {
    if (!_recorder) return std::nullopt;
    Recording recording = std::move(_recorder->header);
    recording.frames = _recorder->frames;
    recording.changes = _recorder->recorder.changes();
    _recorder.reset();
    return formatRecording(recording);
}

bool EmulatorSession::play(const Recording &recording) {
    if (!_machine) return false;
    try {
        prepareMachineForRecording(*_machine, recording);
    } catch (const std::exception &e) {
        _error = e.what();
        return false;
    }
    _recorder.reset();
    _playback = recording;
    _playbackFrame = 0;
    _pacer.reset();
    _audioDisplayHz = 0.0;
    if (_audio) _audio->reset();
    return true;
}

bool EmulatorSession::stepInstruction() {
    if (!_machine) return false;
    try {
        if (_debugging) _previousRam = debugview::readRam(*_machine);
        for (unsigned cycle = 0; cycle < 100000; ++cycle) { // Covers OAM DMA and long stalls.
            _machine->tickCpuCycle();
            if (_machine->instructionTrace()) return true;
        }
        _error = "no instruction boundary within 100000 cycles";
    } catch (const std::exception &e) {
        _error = e.what();
    }
    _audio.reset();
    _machine.reset();
    return false;
}

void EmulatorSession::setDebugging(bool enabled) {
    _debugging = enabled;
    if (_machine) {
        _machine->observeBus(enabled ? &_debugPort : nullptr);
        if (enabled) _previousRam = debugview::readRam(*_machine);
    }
}

namespace {
// The nearest standard refresh rate within `tolerance`, or 0.
double standardRefreshRate(double hz, double tolerance) {
    static constexpr double standard[] = {24.0, 25.0, 29.97, 30.0, 50.0, 59.94, 60.0, 70.0, 72.0, 75.0, 85.0, 90.0, 100.0, 119.88, 120.0, 144.0, 165.0, 240.0};
    double best = 0.0;
    for (const double rate : standard) {
        if (std::abs(hz / rate - 1.0) < tolerance && (best == 0.0 || std::abs(hz - rate) < std::abs(hz - best))) best = rate;
    }
    return best;
}
} // namespace

// The pacer's display-rate estimate follows frame-time jitter (it must, to
// pace pictures); used directly as the audio speed it wobbled the pitch by up
// to a whole tone. Audio takes a slow average instead, snapped to a standard
// refresh rate when within 1 %; the +-0.5 % backlog follower absorbs the rest.
//
// The average is taken over the median of the last raw refresh intervals,
// not the pacer's estimate: that one carries the start-up hitches (window,
// mode set, first pictures) for a second, and averaging it made the music
// start low and slide up like a record getting up to speed.
double EmulatorSession::lockedAudioSpeed() {
    // The median of the last refresh intervals: hitches do not move it.
    double hz = 60.0; // Until a few refreshes are known.
    if (_recentIntervals.size() >= 5) {
        std::vector<double> sorted(_recentIntervals.begin(), _recentIntervals.end());
        const auto middle = sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2);
        std::nth_element(sorted.begin(), middle, sorted.end());
        const double measured = 1.0 / *middle;
        // Running mean for the first 500 pictures, then a slow average.
        // Restart it when the median moves away for real: the first medians
        // can still be start-up hitches, or the display mode changed.
        if (_audioDisplayHz == 0.0 || std::abs(measured / _audioDisplayHz - 1.0) > 0.12) _audioSamples = 0;
        _audioSamples = std::min<uint32_t>(_audioSamples + 1, 500);
        _audioDisplayHz += (measured - _audioDisplayHz) / _audioSamples;
        hz = _audioDisplayHz;
        if (const double best = standardRefreshRate(hz, 0.01); best != 0.0) hz = best;
    }
    return hz * FramePacer::lockedPicturesPerRefresh(hz) / matnes::picturesPerSecond(_machine->timing());
}

int EmulatorSession::advance(double nowSeconds, int limit) {
    if (!_machine || _paused) return 0;
    if (_lastAdvance) {
        const double elapsed = nowSeconds - *_lastAdvance;
        if (elapsed > 0.002 && elapsed < 0.2) {
            _recentIntervals.push_back(elapsed);
            if (_recentIntervals.size() > 15) _recentIntervals.pop_front();
        }
    }
    _lastAdvance = nowSeconds;
    const int due = _pacer.picturesFor(nowSeconds);
    // Locked mode runs emulated time at the display's pace: resample audio
    // to that speed so it neither starves nor piles up.
    if (_audio) _audio->setSpeed(_pacer.locked() ? lockedAudioSpeed() : 1.0);
    int done = 0;
    while (done < due && done < limit && stepPicture()) ++done;
    return done;
}

NesPpu *EmulatorSession::nesPpu() {
    return _machine ? dynamic_cast<NesPpu *>(const_cast<IPpu *>(&_machine->ppuClock())) : nullptr;
}

void EmulatorSession::setSpriteLimit(bool hardware) {
    _spriteLimit = hardware;
    if (auto *ppu = nesPpu()) ppu->setSpriteLimit(hardware);
}

void EmulatorSession::setPpuObserver(PpuObserver *observer) {
    _ppuObserver = observer;
    if (auto *ppu = nesPpu()) ppu->setObserver(observer);
}

void EmulatorSession::setPaused(bool paused) {
    _paused = paused;
    releaseButtons();
    if (_audio) _audio->reset(); // No stale sound after a pause.
    _pacer.reset(); // Resume starts fresh: no catch-up for the paused time.
}

void EmulatorSession::setButtons(unsigned port, uint8_t mask) {
    if (_playback) return; // The recording owns the pads.
    _pads[port & 1u] = mask;
    if (_machine) _machine->setButtons(port, mask);
}

void EmulatorSession::releaseButtons() {
    setButtons(0, 0);
    setButtons(1, 0);
}

void EmulatorSession::reset() {
    if (!_machine) return;
    releaseButtons();
    _machine->requestReset();
}

const ScreenFrames *EmulatorSession::frames() const { return _machine ? &_presented : nullptr; }

void EmulatorSession::setRunAhead(int pictures) { _runAhead = std::clamp(pictures, 0, 2); }

// Copies the PPU's newest picture into the presented frames (one publish).
void EmulatorSession::present() {
    const auto *ppu = dynamic_cast<const NesPpu *>(&_machine->ppuClock());
    if (!ppu) return;
    const auto &picture = ppu->frames().completed();
    for (std::size_t y = 0; y < ScreenFrames::height; ++y) {
        auto line = _presented.scanline(y);
        std::copy_n(picture.begin() + static_cast<std::ptrdiff_t>(y * ScreenFrames::width), ScreenFrames::width,
                    line.begin());
    }
    _presented.publish();
}

uint64_t EmulatorSession::pictureNumber() const { return _machine ? _machine->ppuClock().frameNumber() : 0; }
Region EmulatorSession::region() const { return _machine ? _machine->timing().region : Region::Ntsc; }
double EmulatorSession::picturesPerSecond() const { return _pacer.rate(); }
} // namespace matnes
