# SYNC0P · SWTD AUDIO

**Measures how late every device in your DAWless rig plays.** The TR-8S sounds a touch late, the volca
drifts: SYNC0P sends clock and test notes to each device, listens through one cable back into your audio
interface and tells you to the millisecond who plays how late and how much its clock wobbles.
One click hands the values to [BR41NROD](https://github.com/swtdr34mz-afk/BR41NROD) as a clock offset per
device. Spoken "sync-op". Free, offline, no account, no tracking. Windows 10/11, macOS 11 or newer, and Linux.

**Download:** [Releases](https://github.com/swtdr34mz-afk/SYNC0P/releases) ·
**Bugs & ideas:** [Discord](https://discord.gg/QEp8KqBcdG) · **Support:** [Ko-fi](https://ko-fi.com/swtdr34mz)

## How it works

1. **AUDIO:** choose your audio interface. Click the INPUT box in the header to pick the input the cable
   goes into (or all inputs together).
2. **Connect** the audio out of one device to that input. Reverb and delay off; a short, punchy sound
   measures best (for drum machines: the kick).
3. **MEASURE** plays 12 test notes on the device's channel and times each one from the moment it leaves
   the computer until it is heard.
   With **CLOCK TEST** the device then plays its own pattern to SYNC0P's clock (Start, 4 bars).
   SYNC0P compares every hit with the beat: how late it plays to the clock, and how much it wobbles.
   It needs a pattern with hits on the beat (a four-on-the-floor kick is perfect), swing off, and the
   device set to follow external MIDI clock.
4. **SEND TO BR41NROD** sets the clock offset of each device in BR41NROD. The fastest device stays at 0,
   the later ones get their clock earlier, so everything lands on the same beat.

**MEASURE ALL** goes through every ticked device. Without a mixer it stops before each one so you can plug
in its cable (handy: **PHONE** in the header puts GO, SKIP and MEASURE ALL on your phone over Wi-Fi, so you can
press GO standing at the rack); with **ALL ON ONE MIXER** (every device reaches the input through a mixer) it runs straight
through.
**EDIT** on the phone makes it your own page: hide controls, move and rename them, pick knob or fader and make your own tabs (saved on this computer; **DEFAULT** brings the original back).

## Reading the results

- **Notes:** typical delay from MIDI note to sound, ± how much it varies, and how many test notes were heard.
- **Clock:** typical delay of the device's own pattern behind SYNC0P's clock, and its wobble.
- **Clock offset:** the value BR41NROD gets. Based on the clock test when there is one, else on the notes.
- **Timing map:** all devices lined up, fastest at the top. Dots are single hits, the bar is the typical
  delay, the shaded band is the wobble. Green = steady, yellow = wobbles more than 1 ms,
  red = too few hits to trust.

The numbers include everything on the way: USB or MIDI interface, the device itself, the audio
interface input. What matters for lining devices up is the difference between them, and that is exact
to a fraction of a millisecond.

## BR41NROD hand-over

SYNC0P writes `SYNC0P Offsets.json` into the shared *SWTD AUDIO* settings folder. A running BR41NROD
(1.1.0 or newer) takes the values over within a second and confirms it; a closed one does it at its next
start. The header in SYNC0P then says *Offsets applied*. Devices are matched by their MIDI port name.

**Windows:** on older Windows MIDI a port can only be open in one app. Close BR41NROD (and your DAW) while
measuring, then start it again: the values are waiting for it.

## First start

- **macOS:** SYNC0P is free and not registered with Apple. Move *SYNC0P.app* to *Applications* and
  double-click it. When macOS says it cannot check the app, open *System Settings → Privacy & Security* and
  click *Open Anyway*. If it says the app "is damaged", run `xattr -cr /Applications/SYNC0P.app` in
  *Terminal*. macOS asks once for access to audio input: allow it, otherwise SYNC0P hears nothing.
- **Windows:** SmartScreen may warn about an unknown app. Click *More info* → *Run anyway*.
- **Linux:** unpack and start `SYNC0P/SYNC0P` (ALSA).

## Building

Needs CMake 3.22+ and a C++20 compiler (Visual Studio 2022, Xcode 15+ or GCC 11+). JUCE 8.0.10 is
downloaded automatically, or put it in `./JUCE`.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release      # core tests
```

`-DSYNC0P_SELFTEST=ON` builds a test version with a simulated rig (start it with `SYNC0P_DEMO=1`).
Never used for releases.

## Layout

```
core/       test plans, onset detection, latency/jitter statistics, clock grid, offsets, audio ring
            buffer and audio-to-system time mapping (plain C++, no JUCE, unit-tested)
app/        JUCE app: audio input, high-priority MIDI sender, measurement, interface, BR41NROD hand-over
swtd-core/  shared SWTD AUDIO look
tests/      core tests (synthetic devices with known delay and wobble)
```

Timing: every audio callback reports when it ran, so each recorded sample gets a system time; the
test MIDI goes out from its own high-priority thread, which notes when each message really left.

## Releases

When a new version number in `CMakeLists.txt` reaches `main`, GitHub builds Windows, macOS and Linux
and publishes the release with the text from `RELEASE_NOTES.md`. Nothing else to do.

Support development: [Ko-fi](https://ko-fi.com/swtdr34mz)
