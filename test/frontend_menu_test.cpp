#include "audio_devices.h"
#include "frontend_menu.h"
#include "mls-unit-test/unittest.h"

namespace {
using namespace matnes;
using namespace matnes::menu;
std::string name(int32_t key) { return key < 128 ? std::string(1, static_cast<char>(key)) : "KEY" + std::to_string(key & 0xff); }
}

TEST_SUIT_BEGIN(FrontendMenu)

TEST_CASE("The main page lists the settings and its commands come back to the frontend") {
    PauseMenu menu;
    int slot = 1;
    menu.show();
    Status status;
    status.version = "0.1.9.abc";
    status.mode = "60 Hz NTSC";
    const auto rows = menu.lines(status, input::defaults(), name);
    EXPECT_EQ(rows[1], "MODE: 60 HZ NTSC");
    EXPECT_EQ(rows[2], "SLOT: 1 (EMPTY)");
    EXPECT_EQ(rows[8], "SCALING: INTEGER");
    EXPECT_EQ(rows[9], "DISPLAY: AUTO");
    EXPECT_EQ(rows[10], "BLEND: AUTO");
    EXPECT_EQ(rows[11], "PIXELS: SHARP");
    EXPECT_EQ(rows[12], "SPRITES: ALL (NO FLICKER)");
    EXPECT_EQ(rows[13], "RUN-AHEAD: OFF");
    EXPECT_EQ(rows[14], "AUDIO DELAY: 50 MS");
    EXPECT_EQ(rows[15], "AUDIO OUT: SYSTEM DEFAULT");
    menu.handle(MenuInput::Down, slot);
    EXPECT_TRUE(menu.handle(MenuInput::Select, slot).kind == CommandKind::CycleMode);
    menu.handle(MenuInput::Down, slot);
    menu.handle(MenuInput::Right, slot);
    EXPECT_EQ(slot, 2);
    menu.handle(MenuInput::Left, slot);
    menu.handle(MenuInput::Left, slot);
    EXPECT_EQ(slot, 0);
    for (int i = 0; i < 5; ++i) menu.handle(MenuInput::Down, slot); // Fullscreen.
    EXPECT_TRUE(menu.handle(MenuInput::Select, slot).kind == CommandKind::ToggleFullscreen);
    menu.handle(MenuInput::Down, slot);
    menu.handle(MenuInput::Down, slot); // DISPLAY: Left/Right step through the modes.
    const Command back = menu.handle(MenuInput::Left, slot);
    EXPECT_TRUE(back.kind == CommandKind::CycleDisplayMode && back.step == -1);
    menu.handle(MenuInput::Down, slot); // BLEND
    EXPECT_TRUE(menu.handle(MenuInput::Select, slot).kind == CommandKind::CycleBlend);
    menu.handle(MenuInput::Down, slot); // PIXELS: Left/Right and Select step through the modes.
    const Command pixels = menu.handle(MenuInput::Left, slot);
    EXPECT_TRUE(pixels.kind == CommandKind::CyclePixels && pixels.step == -1);
    EXPECT_TRUE(menu.handle(MenuInput::Select, slot).kind == CommandKind::CyclePixels);
    // AUDIO OUT: Left/Right and Select step through the devices.
    for (int i = 0; i < 4; ++i) menu.handle(MenuInput::Down, slot);
    const Command audio = menu.handle(MenuInput::Left, slot);
    EXPECT_TRUE(audio.kind == CommandKind::CycleAudioOutput && audio.step == -1);
    EXPECT_TRUE(menu.handle(MenuInput::Select, slot).kind == CommandKind::CycleAudioOutput);
    // The 18 rows scroll: the last one (QUIT) is drawn when selected.
    for (int i = 0; i < 2; ++i) menu.handle(MenuInput::Down, slot);
    debugview::Image picture(256, 240);
    menu.draw(picture, status, input::defaults(), name);
    EXPECT_EQ(menu.cursor(), 17u);
    EXPECT_TRUE(menu.handle(MenuInput::Back, slot).kind == CommandKind::Resume);
    EXPECT_TRUE(!menu.open());
}

TEST_CASE("Rebinding a key: reserved keys are refused and a key is moved, never duplicated") {
    PauseMenu menu;
    int slot = 1;
    input::Bindings bindings = input::defaults();
    menu.show();
    for (int i = 0; i < 5; ++i) menu.handle(MenuInput::Down, slot); // BUTTONS PLAYER 1.
    menu.handle(MenuInput::Select, slot);
    const Command command = menu.handle(MenuInput::Select, slot);  // Row A.
    EXPECT_TRUE(command.kind == CommandKind::StartCapture && command.keyboard && command.button == 0);
    EXPECT_TRUE(menu.capturing());
    EXPECT_TRUE(!menu.acceptKey(bindings, 'f'));   // Fullscreen shortcut.
    EXPECT_TRUE(!menu.acceptKey(bindings, '3'));   // Slot shortcut.
    EXPECT_TRUE(menu.capturing());
    EXPECT_TRUE(menu.acceptKey(bindings, 'j'));    // J was B: now A only.
    EXPECT_EQ(bindings.players[0].keys[0], 'j');
    EXPECT_EQ(bindings.players[0].keys[1], 0);
    EXPECT_TRUE(!menu.capturing());
    const auto rows = menu.lines(Status{}, bindings, name);
    EXPECT_EQ(rows[1], "A      J");
    EXPECT_EQ(rows[2], "B      -");
}

TEST_CASE("Rebinding a controller button makes the player's controller layout custom") {
    PauseMenu menu;
    int slot = 1;
    input::Bindings bindings = input::defaults();
    menu.show();
    for (int i = 0; i < 6; ++i) menu.handle(MenuInput::Down, slot); // BUTTONS PLAYER 2.
    menu.handle(MenuInput::Select, slot);
    menu.handle(MenuInput::Up, slot);       // DEVICE row.
    menu.handle(MenuInput::Select, slot);   // -> controller.
    EXPECT_EQ(menu.lines(Status{}, bindings, name)[4], "START  STANDARD");
    menu.handle(MenuInput::Down, slot);
    menu.handle(MenuInput::Down, slot);
    menu.handle(MenuInput::Down, slot);
    menu.handle(MenuInput::Down, slot);     // START row.
    EXPECT_TRUE(menu.handle(MenuInput::Select, slot).kind == CommandKind::StartCapture);
    menu.acceptPad(bindings, input::PadInput{input::PadInput::Kind::Button, 9, 0});
    EXPECT_TRUE(bindings.players[1].padCustom);
    EXPECT_TRUE((bindings.players[1].pad[3] == input::PadInput{input::PadInput::Kind::Button, 9, 0}));
    EXPECT_EQ(menu.lines(Status{}, bindings, name)[4], "START  BUTTON 9");
    debugview::Image picture(256, 240);
    Status status;
    status.mode = "PAL LOCKED";
    status.message = "SAVED";
    menu.draw(picture, status, bindings, name);
    EXPECT_TRUE(picture.rgba[(8 * 256 + 8) * 4] == 252); // Frame colour drawn.
}

TEST_CASE("Audio outputs: Raspberry Pi ports get plain names and open through their HDMI device") {
    using namespace matnes::audiodev;
    EXPECT_EQ(label("vc4-hdmi-0, MAI PCM i2s-hifi-0"), "HDMI 0 (BY POWER)");
    EXPECT_EQ(label("vc4-hdmi-1, MAI PCM i2s-hifi-0"), "HDMI 1");
    EXPECT_EQ(label("bcm2835 Headphones, bcm2835 Headphones"), "HEADPHONE JACK");
    EXPECT_EQ(label("USB Audio Device, USB Audio"), "USB AUDIO DEVICE");
    EXPECT_EQ(label("hdmi:CARD=vc4hdmi1,DEV=0"), "HDMI 1");
    const auto list = choices({"vc4-hdmi-0, MAI PCM i2s-hifi-0", "bcm2835 Headphones, bcm2835 Headphones"}, true,
                              "hdmi:CARD=vc4hdmi1,DEV=0");
    ASSERT_EQ(list.size(), 3u);
    EXPECT_EQ(list[0].label, "AUTO: HDMI 1");
    EXPECT_EQ(list[0].alsaName, "hdmi:CARD=vc4hdmi1,DEV=0");
    EXPECT_TRUE(list[1].sdlName.empty());
    EXPECT_EQ(list[1].alsaName, "hdmi:CARD=vc4hdmi0,DEV=0");
    EXPECT_EQ(list[1].saved, "vc4-hdmi-0, MAI PCM i2s-hifi-0");
    EXPECT_EQ(list[2].sdlName, "bcm2835 Headphones, bcm2835 Headphones");
    EXPECT_EQ(find(list, "bcm2835 Headphones, bcm2835 Headphones"), 2);
    EXPECT_EQ(find(list, ""), 0);
    EXPECT_EQ(find(list, "gone"), -1);
    // Not ALSA (PulseAudio, Windows): every device by its SDL name.
    const auto desktop = choices({"vc4-hdmi-0"}, false, "");
    EXPECT_EQ(desktop[0].label, "SYSTEM DEFAULT");
    EXPECT_EQ(desktop[1].sdlName, "vc4-hdmi-0");
}

TEST_SUIT_END
