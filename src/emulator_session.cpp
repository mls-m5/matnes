#include "emulator_session.h"

#include "apu2a03.h"
#include "board_profile.h"
#include "nes_ppu.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <sstream>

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
        return 1;
    }
    const double elapsed = std::max(0.0, now - *_last);
    _last = now;
    _debt += elapsed * _rate;
    const auto pictures = static_cast<int>(std::clamp(std::lround(_debt), 0L, static_cast<long>(maxPerCallback)));
    // Keep only a small remainder: drift is absorbed (display lock) and a
    // long pause or hidden tab never turns into a burst of pictures.
    _debt = std::clamp(_debt - pictures, -0.45, 0.45);
    return pictures;
}

bool EmulatorSession::load(std::span<const uint8_t> nesFile, RegionMode mode) {
    unload();
    try {
        std::istringstream input(std::string(reinterpret_cast<const char *>(nesFile.data()), nesFile.size()),
                                 std::ios::binary);
        return load(cartrige::loadRom(input), mode);
    } catch (const std::exception &e) {
        _error = e.what();
        return false;
    }
}

bool EmulatorSession::load(cartrige::RomData rom, RegionMode mode) {
    unload();
    try {
        auto cartridge = std::make_unique<Cartridge>(std::move(rom));
        const Region profileRegion = cartridge->profile() ? cartridge->profile()->region : Region::Ntsc;
        Region region = profileRegion;
        if (mode == RegionMode::Hz60) region = Region::Ntsc;
        if (mode == RegionMode::Pal50) region = Region::Pal;
        _description = cartridge->profile() ? describeBoard(*cartridge->profile(), cartridge->rom()) : std::string{};
        if (region != profileRegion) _description += std::string(" machine=") + regionName(region);
        _machine = std::make_unique<Machine>(std::move(cartridge), std::make_unique<NesPpu>(),
                                             std::make_unique<Apu2A03>(region), nullptr, region);
        _pacer = FramePacer(matnes::picturesPerSecond(_machine->timing()));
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
    _audio.reset();
    _machine.reset();
    _pacer.reset();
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
            if (_betweenPictures) _betweenPictures(*this);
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
    _audioTap.pcm = _audio.get();
    _machine->setCycleListener(&_audioTap);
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

int EmulatorSession::advance(double nowSeconds) {
    if (!_machine || _paused) return 0;
    const int due = _pacer.picturesFor(nowSeconds);
    int done = 0;
    while (done < due && stepPicture()) ++done;
    return done;
}

void EmulatorSession::setPaused(bool paused) {
    _paused = paused;
    releaseButtons();
    if (_audio) _audio->reset(); // No stale sound after a pause.
    _pacer.reset(); // Resume starts fresh: no catch-up for the paused time.
}

void EmulatorSession::setButtons(unsigned port, uint8_t mask) {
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

const ScreenFrames *EmulatorSession::frames() const {
    if (!_machine) return nullptr;
    const auto *ppu = dynamic_cast<const NesPpu *>(&_machine->ppuClock());
    return ppu ? &ppu->frames() : nullptr;
}

uint64_t EmulatorSession::pictureNumber() const { return _machine ? _machine->ppuClock().frameNumber() : 0; }
Region EmulatorSession::region() const { return _machine ? _machine->timing().region : Region::Ntsc; }
double EmulatorSession::picturesPerSecond() const { return _pacer.rate(); }
} // namespace matnes
