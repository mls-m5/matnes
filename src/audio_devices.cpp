#include "audio_devices.h"

#include <cctype>

namespace matnes::audiodev {
namespace {
std::string upper(std::string text) {
    for (char &c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}
bool contains(const std::string &text, const char *part) { return text.find(part) != std::string::npos; }
// Pi HDMI port in an SDL description or an ALSA name: 0, 1 or -1.
int piHdmiPort(const std::string &name) {
    for (int port = 0; port < 2; ++port) {
        const std::string n = std::to_string(port);
        if (contains(name, ("vc4-hdmi-" + n).c_str()) || contains(name, ("vc4hdmi" + n).c_str())) return port;
    }
    return -1;
}
} // namespace

std::string label(const std::string &sdlName) {
    const int port = piHdmiPort(sdlName);
    if (port == 0) return "HDMI 0 (BY POWER)";
    if (port == 1) return "HDMI 1";
    if (contains(sdlName, "Headphones") || contains(sdlName, "CARD=Headphones")) return "HEADPHONE JACK";
    std::string text = sdlName.substr(0, sdlName.find(','));
    while (!text.empty() && text.back() == ' ') text.pop_back();
    if (text.size() > 24) text.resize(24);
    return upper(text.empty() ? sdlName.substr(0, 24) : text);
}

std::string piHdmiAlsaName(const std::string &sdlName) {
    const int port = piHdmiPort(sdlName);
    return port < 0 ? std::string{} : "hdmi:CARD=vc4hdmi" + std::to_string(port) + ",DEV=0";
}

std::vector<Choice> choices(const std::vector<std::string> &sdlNames, bool alsa, const std::string &defaultAlsa) {
    std::vector<Choice> list;
    list.push_back({defaultAlsa.empty() ? "SYSTEM DEFAULT" : "AUTO: " + label(defaultAlsa), "", "", defaultAlsa});
    for (const std::string &name : sdlNames) {
        Choice choice{label(name), name, name, ""};
        if (alsa) {
            if (const std::string hdmi = piHdmiAlsaName(name); !hdmi.empty()) {
                choice.sdlName.clear();
                choice.alsaName = hdmi;
            }
        }
        list.push_back(choice);
    }
    return list;
}

int find(const std::vector<Choice> &list, const std::string &saved) {
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].saved == saved) return static_cast<int>(i);
    }
    return -1;
}
} // namespace matnes::audiodev
