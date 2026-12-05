#pragma once

#include <string>
#include <vector>

// Audio output choices for the pause menu (no SDL here: the frontend passes
// SDL's playback device names in). Frontend only.
namespace matnes::audiodev {

struct Choice {
    std::string label;   // Shown in the menu, upper case.
    std::string saved;   // Saved in display.txt; empty = system default.
    std::string sdlName; // Opened by name; empty = SDL's default device.
    std::string alsaName; // With sdlName empty: AUDIODEV for SDL's default (ALSA).
};

// The device a Raspberry Pi card stands for, by SDL's ALSA description:
// "vc4-hdmi-0, ..." -> "HDMI 0 (BY POWER)", "vc4-hdmi-1" -> "HDMI 1",
// "bcm2835 Headphones" -> "HEADPHONE JACK"; others: the text before the
// first comma, upper case, at most 24 characters.
std::string label(const std::string &sdlName);

// The ALSA device for a Pi HDMI port ("hdmi:CARD=vc4hdmi0,DEV=0": converts to
// the IEC958 samples the HDMI driver wants); empty for other names.
std::string piHdmiAlsaName(const std::string &sdlName);

// "System default" first, then one choice per device. `alsa`: SDL uses ALSA,
// so Pi HDMI ports are opened through AUDIODEV with their hdmi: device.
// `defaultAlsa`: AUDIODEV meant by "system default" (explicit or the Pi's
// automatic HDMI port), shown in its label; empty = ALSA's own default.
std::vector<Choice> choices(const std::vector<std::string> &sdlNames, bool alsa, const std::string &defaultAlsa);

// Index of the saved choice; -1 if that device is gone.
int find(const std::vector<Choice> &list, const std::string &saved);
} // namespace matnes::audiodev
