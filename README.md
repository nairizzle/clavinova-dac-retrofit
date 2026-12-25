# Yamaha CVP-210 DAC retrofit: Pico 2 + GY-PCM5102

Replaces the two end of life PCM1702 DACs of a Clavinova which rely on legacy 20bit serial word format that modern DACs do not support. A Raspberry Pi Pico 2 taps the Yamaha DAC signals (20-bit, MSB first), rebuilds them as standard I2S which is the modern standard for serial audio data, and drives a GY-PCM5102 DAC module whose analog output goes to the piano's AUX IN. An EstarDyn 1.5" SH1107 128 x 128 I2C OLED (4 pins: VCC GND SCL SDA), a rotary encoder with push button and a few games give a status / diagnostics menu.

Demo video of every feature: https://youtu.be/31TfLOedQ3o

Status: built and running on the hardware (audio, OLED, encoder and menu confirmed by the owner). The newest change, the AUDIO group (volume, balance, bass/treble), was checked on a PC only and is not yet confirmed on the Pico.

## Files
| File | What it is |
|---|---|
| `main.c` | Firmware: PIO capture, I2S output (core 1), OLED/button/LED/metrics (core 0) |
| `ui.h` | All OLED pages and the animated splash. Pure drawing code, compiles on a PC |
| `game.h` | The Pong game (logic and drawing) |
| `games.h` | Breakout, Snake, Tetris and the wrapper main.c uses |
| `ui128.h` | Native 128 x 128 page layouts (used when `OLED_SH1107 1`) |
| `ssd1306.h` | Header-only SSD1306 / SH1106 / SH1107 driver with a 5x7 font |
| `ymh_i2s.pio` | PIO programs: `ymh_capture`, `ymh_i2s_out` (`ymh_capture_lo` is unused) |
| `ymh_pack.h` | Builds the 64-clock I2S frame (host-tested) |
| `CMakeLists.txt` | Example build file. If you use the Pico VS Code extension, keep its generated file and just add the libraries below |
| `docs/` (block_diagram, wiring_diagram, virtual_wiring_boards, pcm5102_jumpers) | Diagrams |
| `docs/screens_128x128_*.png`, `docs/splash_animation.gif` | Every 128 x 128 OLED screen, and the 5 s splash |

## Diagrams
Block diagram (signal flow from the Yamaha DAC footprint to the AUX IN):

![Block diagram](docs/block_diagram.png)

Wiring (Pico 2, PCM5102 module, OLED, encoder):

![Wiring diagram](docs/wiring_diagram.png)

The PCM1702 footprint and the Pico pins drawn as boards (verify pin 1 on your board):

![Virtual wiring boards](docs/virtual_wiring_boards.png)

GY-PCM5102 solder jumpers:

![PCM5102 jumpers](docs/pcm5102_jumpers.png)

## Photos from the build
The tap point on the DM board. The two blue marks on the PCB layout show the IC028 and IC029 pads where the signal wires were attached (verify against your own board before soldering):

![PCB layout around IC28 and IC29](docs/photos/pcb_layout_ic28_ic29.jpg)

Wires soldered to the DAC footprints and strain-relieved with hot glue:

![Wires on the DM board](docs/photos/wires_on_dm_board_closeup.jpg)

The DM board in the piano, with the wire bundle routed out to the Pico:

![DM board in the piano](docs/photos/dm_board_in_piano.jpg)

First lock: the Pico reports "SIGNAL ACQUIRED", FS 44.0 kHz and BCK 2.82 MHz (this photo is from an early build with a 0.96" 128 x 64 OLED; the current firmware uses the 1.5" 128 x 128 display):

![Pico showing signal lock](docs/photos/pico_first_signal_lock.jpg)

## Installation photos
Overview of the finished install: the Pico 2 and the GY-PCM5102 module, each on its own mount, inside the piano:

![Installation overview](docs/photos/install_overview.jpg)

Pico 2 (right) and PCM5102 module (left) close up:

![Pico and PCM5102 module](docs/photos/install_pico_and_pcm5102.jpg)

Two more angles of the wiring to the Pico and the module:

![Wiring, side view](docs/photos/install_wiring_side_view.jpg)

![Wiring, another angle](docs/photos/install_wiring_angle.jpg)

Power for the Pico: a small USB supply, covered, inside the piano. The USB cable runs along the foam-covered cable run to the Pico:

![USB supply cable](docs/photos/install_usb_supply_cable.jpg)

The supply is fed from the piano's transformer leads through wire nuts. **This is mains-adjacent wiring. Do not copy it unless you are qualified to work on it, and never tap mains yourself.**

![Wire nuts on the transformer leads](docs/photos/install_usb_supply_wire_nuts.jpg)

Final location of the rotary encoder: its knob sits on the underside panel next to the INPUT VOLUME knob, LINE switch and PHONES jacks:

![Encoder knob in its final location](docs/photos/encoder_final_location.jpg)

The OLED mounted on the control panel, showing the Quality page (DIAGNOSTICS group, page 1 of 8):

![OLED on the control panel](docs/photos/oled_on_control_panel.jpg)

## Signal format (measured on the Yamaha board)
BCK about 2.82 MHz (64 x 44.1 kHz). WCLK 44.1 kHz, 50 % duty. One data line per channel, 20-bit two's complement, MSB first, sent in the HIGH half of WCLK (12 idle BCK, then 20 bits ending on the WCLK falling edge). The low half is empty. This is not I2S, so the Pico re-packs each word into a normal 64-clock I2S frame.

## Pin map (Pico 2 GPIO / physical pin)
With the USB connector at the top, physical pins 1-20 run down the LEFT edge and 21-40 up the right edge.

| Pico | Pin | Signal |
|---|---|---|
| GP2 | 4 | Left DAC data (footprint pad 1 of one DAC) |
| GP3 | 5 | Right DAC data (pad 1 of the other DAC) |
| GP4 | 6 | WCLK in (footprint pad 7, LE) |
| GP5 | 7 | BCK in (footprint pad 2, CLK). Same wire also goes to the module BCK. Also feeds the BCK meter (PWM B pin) |
| GP6 | 9 | DIN out to the module |
| GP7 | 10 | LRCK out to the module LCK |
| GP12 | 16 | OLED SDA (I2C0) |
| GP13 | 17 | OLED SCL |
| GP15 | 20 | Menu button to GND (internal pull-up) |
| GP25 | on-board | LED: solid = signal acquired, blinking = no signal |
| GND | 3, 8, 13, 18, ... | Yamaha D.GND (pad 5), module GND, OLED GND, button |
| VSYS | 39 | 5 V to the module VIN (VBUS, pin 40, also works) |
| 3V3(OUT) | 36 | OLED VCC only (no 3V3 wire to the module is needed) |

Pad numbers (1 DATA, 2 CLK, 5 D.GND, 7 LE) come from the CVP-207/209 service manual and the PCM1702 datasheet. Verify them on your CVP-210 board. PCM1702 pins are numbered counter-clockwise seen from above, starting at the pin-1 dot; `virtual_wiring_boards.png` draws the footprint with pin 1 at the bottom right, so rotate it mentally to match how the footprint sits on your board.

## GY-PCM5102 module
Solder jumpers: FLT low, DEMP low, FMT low (I2S), XSMT high (set with the module's own solder jumper; no wire to 3V3 needed), SCK tied to GND. Output L, R, GND to the piano AUX IN. Module output is about 2 Vrms: start with the AUX volume low (optional 10k series / 10k to ground divider).

## Power and cautions
- Power the Pico from a USB charger, not from the piano's +5 V rail (it was noisy and weak). Power the Pico and piano together to limit ground-loop noise.
- Pico inputs are 3.3 V only. The Yamaha taps were wired direct (owner decision, no level shifter). Check each tap with a meter before connecting if unsure.
- The firmware turns internal pulls off on the capture pins (RP2350 pull-down erratum). Do not add pull-downs to them.
- Never tap mains.

## Build
1. Pico SDK 2.x. In the Pico VS Code extension: create a pico2 project with USB stdio, copy in the files above, add `main.c`, generate `ymh_i2s.pio` with `pico_generate_pio_header(<target> ${CMAKE_CURRENT_LIST_DIR}/ymh_i2s.pio)`.
2. Link: `pico_stdlib pico_multicore hardware_pio hardware_gpio hardware_i2c hardware_pwm hardware_adc`.
3. Hold BOOTSEL, plug in, copy the `.uf2`.

If CMake fails with "No CMAKE_CXX_COMPILER could be found" while building `pioasm`, the extension's own CMakeLists lines were lost. Restore the extension-generated file, add only the library line above, delete `build/` and reconfigure.

## OLED menu (button on GP15)
The pages are sorted into seven groups. **Turn the dial** to flip through the pages of the current group (it wraps round). **Short press** the button to jump to the next group, at the page you last used there; the group name pops up for a moment. **Hold** about 0.7 s = the page's action. USB serial: `n` = next group. The serial monitor also prints one status line per second.

| Group | Pages |
|---|---|
| NOW PLAYING | Status, Levels, VU meter, Peaks |
| SCOPES | Scope, Phase scope, Waterfall, Sample histogram |
| DIAGNOSTICS | Quality, Errors, Bit activity, FIFO load, Trend 1H, Temp, Supply, Uptime |
| SIGNAL PATH | Word convert, I2S out, Pipeline |
| AUDIO | Summary, Volume, Balance, Bass, Treble, Channels |
| GAMES | Pong, Breakout, Snake, Tetris (one page each: the dial moves the highlight) |
| SETTINGS | CPU 100, 125, 150, 200, 250 MHz (one page each), Display, Demo mode |

The header shows the position inside the group (for example 2/4) and the dots at the bottom are the pages of the group.

| Page | Shows (large text) | Hold does |
|---|---|---|
| 1 STATUS | SIGNAL OK / NO SIGNAL, sample rate, BCK, small stereo bar | nothing |
| 2 LEVELS | L and R level in dBFS with bars | nothing |
| 3 VU METER | three looks: edge meters (default), LED segments with a VU readout, classic needles. Scale -20 to +3 VU, 0 VU = -18 dBFS (`VU_REF_DBFS` in `main.c`), classic VU response (300 ms to full deflection), peak-hold marker (1.5 s), lamp when a sample comes within 3 dB of full scale | next look |
| 4 PEAKS | peak hold L and R in dBFS, clip count | reset peaks and clips |
| 5 SCOPE | waveform of what goes to the DAC | L, R, then L/R |
| 6 UPTIME | time since power-up, frames/s | nothing |
| 7 ERRORS | lock losses, clips, FIFO stalls (RX = capture overflow, TX = output underrun) | reset counters |
| 8 TEMP | Pico die temperature, maximum since boot | nothing |
| 9 SUPPLY | VSYS voltage, CPU clock, FIFO backlog | nothing |
| 10 CPU | CPU clock now and the next setting (100 / 125 / 150 / 200 / 250 MHz) | switch to the next clock and reboot |
| 11 WORD | one sample as the 20 input bits and as the 32-bit I2S slot (1 delay clock, 20 data bits, zero padding), in hex | left / right |
| 12 I2S OUT | LRCK, BCK and DIN of one frame, drawn from the latest samples (not probed from the output pins) | nothing |
| 13 PIPELINE | PADS > CAPT > FIFO > PACK > I2S > DAC with the capture FIFO fill; a block turns solid after a stall | nothing |
| 14 FIFO LOAD | capture (RX, solid) and output (TX, dotted) FIFO level over the last 35 s | nothing |
| 15 SAMPLE HIST | how often each amplitude occurs, DC offset, clip count | restart |
| 16 PHASE SCOPE | left against right, correlation bar (+1 mono, 0 wide, -1 out of phase) | nothing |
| 17 WATERFALL | spectrum scrolling down, newest at the top (512-point FFT, 86 Hz per bin, bent frequency axis: 0, 5 kHz, 22 kHz) | clear |
| 18 TREND 1H | die temperature and VSYS over the last hour (one point per 28 s) | clear |
| 19 QUALITY | checklist: LOCK (BCK = 64 x frame rate), CLOCK error in ppm, BITS live per channel, NOISE floor, GLITCH count, BAL (L minus R), and a PASS / WARN verdict | restart the checks |
| 20 BIT ACTIVITY | the 20 bits of each channel: solid = toggled, hollow = never toggled (needs a real signal) | restart the checks |
| 21 GAMES | PONG, BREAKOUT, SNAKE, TETRIS, see below | quit the game |
| 22 DISPLAY | brightness high / medium / low / blank 5M | next setting |

Boot: 0.35 s power-up wait, then a 5 s animated splash (`SPLASH_MS` in `ui.h`): YAMAHA, CVP-210 and DAC RETROFIT typed in over a waveform that settles, then the Status page. Settings are not saved across power cycles.

### Games
The GAMES group (`games.h`, with Pong in `game.h`) has one page per game, all showing the same list: turn the dial to move the highlight, **hold** the button to start the highlighted game.
While a game runs the dial is the controller, a short press is the action key and a hold quits. The display redraws about 28 times a second; the audio runs on the other core. The screen saver pauses a running game. Best scores are kept in RAM and are lost at power-off.

| Game | Turn | Short push | Hold |
|---|---|---|---|
| PONG | move the paddle (`PONG_INVERT`, `PONG_STEP` in game.h) | pause / resume / again | quit |
| BREAKOUT | move the paddle | pause / resume / again | quit |
| SNAKE | steer: clockwise = turn right, anticlockwise = turn left | pause / resume / again | quit |
| TETRIS | move the piece | rotate (resume / again when paused or over) | pause; hold again to quit |

Tetris: push and turn at the same time = soft drop, one row per click. Pong is first to 7; Breakout has 3 lives and speeds up each level; Snake ends on a wall or itself and speeds up as it grows.

### How the QUALITY checks work
These judge the stream arriving at the DAC pads, not the PCM5102 or the analog stage. A clean page with the whine still present points at the analog side.
- LOCK: BCK frequency divided by frame rate must be 64.0 (WARN outside 63.9 to 64.1).
- CLOCK: frames counted over 10 s against the Pico's crystal, in ppm of 44.1 kHz (WARN beyond 500 ppm; the Pico's own crystal adds a few tens of ppm).
- BITS: over 5 s windows with a real signal (louder than about -30 dBFS), which of the 20 bits ever changed. WARN if any of bits 19 to 8 never changed; low bits that stay still just mean a 16 or 18 bit source.
- NOISE: measured in any second quieter than about -48 dBFS, DC removed. `DIGITAL 0` means the stream was exact zero. WARN above -80 dBFS.
- GLITCH: single-sample spikes (second difference above `GLITCH_THRESH` in `main.c`, 0.375 full scale). WARN if one was seen in the last minute. Very loud content above about 8 kHz can false-trigger it; raise the threshold if so.
- BAL: left minus right level during signal. Only information, since stereo piano samples are legitimately uneven. WARN only for a dead channel (one channel silent while the other plays).

### Rotary encoder with push switch
Wire a KY-040 style encoder (or any 3-pin-plus-switch encoder) like this:

| Encoder pin | Pico pin |
|---|---|
| CLK (A) | GP16 (pin 21) |
| DT (B) | GP17 (pin 22) |
| SW (push) | GP15 (pin 20), the same pin as the existing button, so the button can stay or be replaced |
| + | 3V3 OUT (pin 36), **not** 5 V |
| GND | any GND |

- Turning flips through the pages of the current group: clockwise = next, anticlockwise = previous. The first click after the screen was off or in the saver only wakes it.
- The push switch works as the button always did: short press = next group, hold = the page's action.
- If it turns the wrong way, set `ENC_REVERSE 1` in `main.c`. If one click skips two pages or needs two clicks to move one, change `ENC_STEPS_PER_DETENT` (4 is right for most KY-040 modules; some encoders need 2).

### Screen savers and the clip flash
- `BLANK 5M`: the display switches off after 5 minutes without a button press. Any press or encoder click wakes the screen and does nothing else.
- Clip flash (`CLIP_FLASH` in `main.c`, 1 = on): the display inverts for 200 ms when a sample comes within about -65 dBFS of full scale.
- The CLIPS counter now counts those near-full-scale samples. Before, it could never count, because a 20-bit capture cannot exceed 20 bits.

### Not included yet
The bit-stream timing view, the data-timing (eye) histogram, the frame-jitter graph and the piano keyboard view are not in this build. The first three need new PIO capture programs; the keyboard view needs a much longer FFT. All pages above use data the firmware already has plus a 512-sample FFT buffer.

## Troubleshooting
- OLED blank at cold boot: the code already waits 300 ms before the init. Check SDA/SCL (GP12/GP13), 3V3 and GND, and the I2C address (0x3C, 0x3D on some modules: `OLED_ADDR` in `ssd1306.h`).
- Static or pulsing noise in the piano speakers: Pico powered from the piano rail. Use a USB charger.
- Silent on one side only: check the module's R output, the cable and that the AUX input is stereo. (The earlier "missing notes" were this: the right data line was real but the right output path was not reaching the speakers.)
- No signal: BCK, WCLK and ground taps; the piano must be on. Frames/s should read 44100.
- Wrong pitch or distorted: the capture assumes data changes on the BCK falling edge and a 12-clock idle after the WCLK rising edge (`SKIP_CLOCKS` in `ymh_i2s.pio`).
- Left/right swapped: swap the GP2 and GP3 wires (or `PIN_DATA_L/R` in `main.c`).

## OLED: EstarDyn 1.5" SH1107 128 x 128 (I2C, 4 pins)
This is the default build (`OLED_SH1107 1` in `ssd1306.h`). Wiring:

| Module pin | Pico | Pin |
|---|---|---|
| VCC | 3V3(OUT) | 36 |
| GND | GND | 38 |
| SDA | GP12 | 16 |
| SCL | GP13 | 17 |

I2C address 0x3C (`OLED_ADDR`; some modules have a solder pad for 0x3D). Use 3.3 V for VCC so the I2C lines stay at 3.3 V.
`ui_draw()` uses `ui128.h`: all 29 pages are laid out natively for 128 x 128, and the games and splash use the full screen too (screenshots in `docs/`). For a 128 x 64 SSD1306 or SH1106 set `OLED_SH1107 0` (and `OLED_SH1106 1` for the SH1106); the 64-row layouts in `ui.h` are used then.
- **Common frame:** title and page number on top, content from y 14 to 112, a hint line (the hold action) and a row of 22 page dots at the bottom.
- **If the screen stays dark:** try `OLED_SH1107_DCDC 0x8A` or `0x8B` in `ssd1306.h` (the module either uses the chip's internal DC-DC converter or its own boost converter).
- **If the picture is shifted or wraps vertically:** try `OLED_DISP_OFFSET 0x60` (or `0x20`). `OLED_FLIP 1` rotates it 180 degrees.
- A full refresh takes about 46 ms at 400 kHz. `oled_flush` only sends the pages (8-row strips) whose pixels changed, so a still page costs no I2C time and a moving bar or number only rewrites its own strips. Games redraw nearly the whole screen and run at roughly 17 frames a second. `OLED_I2C_HZ` in `ssd1306.h` can be raised to 1000000 to roughly halve the refresh time (short wires and normal 4.7k pull-ups needed). The panel's own oscillator is set to a higher refresh rate (`0xD5 0x80`).
- Not yet tested on the real module: the start-up commands follow the usual SH1107 128 x 128 sequence, and the screenshots are rendered on a PC.

## Calibrating temperature and VSYS

The readings come from the Pico's own ADC, which uses the 3V3 rail as its reference, so they are only as good as that rail.
- **Temperature** is the chip's die temperature, not the air temperature. Expect it to run well above ambient (about 25 to 45 C is normal). The sensor is only accurate to a few degrees. Trim with `TEMP_OFFSET_DC` (0.1 C steps) against a thermometer reading of the chip after the board has been idle for several minutes.
- **VSYS** is measured through the divider on GP29. Many clone boards (including some WeAct boards) do not have that divider, so the pin floats and the reading is meaningless: set `VSYS_ENABLE` to 0 and the page shows "--". On a board that has it, compare with a multimeter at pin 39 and trim with `ADC_VREF_MV` (measure pin 36) and `VSYS_SCALE_PERMILLE`.
- With USB power, VSYS reads about 0.2 to 0.4 V below the 5 V on VBUS, because of the board's diode.

## CPU clock setting (page 9)

Hold the button on the CPU page and the Pico reboots at the next clock in the list. The choice is stored in the watchdog scratch registers, applied first thing after the reboot, and forgotten at the next power cycle or manual reset, which returns to the default 150 MHz. 200 and 250 MHz raise the core voltage to 1.15 V first. The clock does not change the audio: the capture and output state machines follow the piano's own bit clock, so the sample rate is unaffected. Expect a short interruption and a pop while the Pico reboots, and a slightly higher die temperature at 200 and 250 MHz (see the Temp page). Build note: `CMakeLists.txt` now also links `hardware_vreg`, `hardware_watchdog` and `hardware_clocks`.

## Stack size
Core 0 runs the whole UI on a small stack (`PICO_STACK_SIZE=0x1000` in `CMakeLists.txt`). Large buffers (the games object, the scope and phase sample copies) are `static`, not locals. If you add a big local array to code that runs on core 0, make it `static` too: a stack overflow corrupts other memory and can silence the audio.

## Clicks in the audio / stall counters (screen 19)
The audio loop on core 1 now runs entirely from RAM (`__not_in_flash_func`) and has priority on the memory bus, and `main.c` is always compiled with -O2. Before, a flash-cache miss caused by core 0 (display, games) could delay core 1 by several microseconds, and the capture FIFO only holds a few frames. Stall counters: "rx" = capture FIFO overflowed, "tx" = output FIFO ran dry (audible click). If clicks remain only while a game or heavy page is shown, stay off that page, or remove the GAMES entry from the menu.

## Audio group (volume, balance, tone, channels)
Processing happens on core 1 in `audio_fx.h`, before the sample is packed for the DAC. With everything at its neutral value (0 dB, centre, flat, stereo) it is bypassed and the sound is bit-exact.

| Page | Range | How |
|---|---|---|
| AUDIO (summary) | shows all settings | hold = reset everything to flat |
| VOLUME | 0 to -30 dB in 1 dB steps (attenuation only, a boost would clip the 20-bit word) | hold = edit |
| BALANCE | L 12 dB to R 12 dB; turns the opposite side down | hold = edit |
| BASS | -10 to +10 dB low shelf, corner 100 Hz | hold = edit |
| TREBLE | -10 to +10 dB high shelf, corner 8 kHz | hold = edit |
| CHANNELS | STEREO, MONO (L+R summed to both), INVERT L, INVERT R, INVERT L+R (polarity) | hold = next |

**Edit mode**: on VOLUME, BALANCE, BASS and TREBLE a hold shows EDIT and the dial now changes the value (clockwise = louder / more right / more boost). Press, hold or wait 8 s to go back to page flipping. There is no mute. Boosting bass or treble can clip: the output is hard-limited at 20 bits, so lower VOLUME a few dB if it distorts on loud music. The scope, VU, levels and histogram pages show the processed signal (what reaches the DAC); only the CLIP counter looks at the input. Quality and bit-activity checks also see the processed signal, so judge the incoming stream with the AUDIO settings flat. Settings are not saved across power cycles. After changing them, glance at the Quality/Errors stall counters: they should stay 0.

## Screen captures
![Pages 1](docs/screens_128x128_pages_1.png)
![Pages 2](docs/screens_128x128_pages_2.png)
![Audio pages](docs/screens_128x128_audio.png)
![Games](docs/screens_128x128_games.png)
![Splash](docs/splash_animation.gif)

## Demo mode
Go to SETTINGS > DEMO MODE and hold the button to start the demo. It steps through the pages by itself (about 5 s each; VU meter shows all three looks, scope both views), shows "DEMO" in the header, and keeps the screen awake. Any button press or dial click stops it. The CPU clock page and the games are not run; the GAMES menu is shown but not started.

## CPU clock selection
In the SETTINGS group there is one CPU page per clock. Turn the dial to pick 100, 125, 150, 200 or 250 MHz (the marked box and "SET TO" line follow the dial), then hold the button to reboot into the picked clock. Holding with the current clock picked does nothing. A power cycle returns to 150 MHz.
