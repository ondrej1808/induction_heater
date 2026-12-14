# Induction heater with PLL (FINAL DEMO)

An induction heater for a steel rod built around an IGBT half-bridge and a parallel resonant tank.
A Raspberry Pi Pico (RP2040) keeps the converter locked to resonance with a **digital phase-locked
loop (PLL)**, detects whether a rod is inserted, regulates power and can be controlled from a touch
display, push buttons or remotely over Wi-Fi (SCPI).

**Video demo:** https://www.youtube.com/watch?v=zl8ycpioWkE

Full documentation (Czech): [`dokumentace/dokumentace/HLAVACEK_Ondrej_indukce_FINAL.pdf`](dokumentace/dokumentace/HLAVACEK_Ondrej_indukce_FINAL.pdf),
schematics: [`dokumentace/FINAL_DEMO_schemata.pdf`](dokumentace/FINAL_DEMO_schemata.pdf).

## Key parameters

| | |
|---|---|
| DC bus in the demo | 57 V open circuit, 44 V under load |
| Operating frequency | 78–80 kHz |
| Phase setpoint θ | 40° (inductive region, ZVS) |
| Switches | 2× IGW25N120H3, 1200 V / 25 A |
| Gate driver | Infineon 2EDL, bootstrap supply |
| Transformer | ETD44, ratio 28:10 |
| Resonant tank | 4.4 µF ∥ ≈1 µH (f₀ 77.4 kHz empty, 74.8 kHz with rod; Q ≈ 18 / 4.4) |
| Power control | pulse-density modulation (PDM), 20 ms window, 10–100 % |
| Rod detection | lock frequency threshold 78.5 kHz, hysteresis 300 Hz |
| Control | Raspberry Pi Pico (RP2040) + ESP32 as a Wi-Fi bridge |
| User interface | ILI9341 touch display, 4 buttons, SCPI over Wi-Fi (TCP 5025) |

## How it works

The half-bridge drives the tank through the matching transformer. A shunt in the primary feeds an
LM393 comparator; its edges give the phase of the current relative to the bridge voltage.

- **Phase detector** – a PIO state machine (`phase_timer`) timestamps the comparator edge against
  the PWM period with 16 ns resolution (2 clock cycles at 125 MHz).
- **Loop filter** – a PI controller (kp 40, ki 4) on core 1 runs every 1 ms and turns the phase error
  θ − 40° into a frequency correction.
- **Oscillator (VCO)** – a second PIO program (`hb_pwm`) generates the complementary gate signals
  with dead time; a new frequency is just a new 32-bit word in its FIFO.

Working slightly above resonance keeps the bridge inductive, so the IGBTs turn on at zero voltage.
If the phase ever drops toward the capacitive region, the frequency jumps up immediately.

### Operating states

`IDLE` → `NOLOAD` (short probe bursts every 250 ms, looking for a rod) → `RUN` (PLL locked, PDM
power) → `STOPPING` (frequency ramps up, then outputs off). `OPEN` is an open-loop test mode with a
fixed frequency and duty. `FAULT` latches until reset.

### Protections

- no phase signal for 20 ms → fault
- capacitive operation (θ < 5°) → frequency jump, fault after 50 consecutive ms
- rod removed (lock frequency shift > 250 Hz, or below the threshold) → back to `NOLOAD`
- UI heartbeat from core 0 missing for 1 s → outputs off
- invalid state → fault

## Firmware

Pico SDK, C, CMake. Core 0 runs the UI, buttons, SCPI and the debug console; core 1 runs only the
1 ms control loop. The cores share a command word and a status snapshot protected by a hardware
spinlock. The code follows MISRA C:2012 with documented deviations
([`firmware/MISRA_REPORT.md`](firmware/MISRA_REPORT.md)).

| Module | Purpose |
|---|---|
| `heater.pio` | half-bridge PWM with dead time, phase timer (PIO0) |
| `heater_ctrl.c` | state machine, PLL, PDM, rod detection, protections (core 1) |
| `main.c`, `buttons.c` | init, main loop 15 ms, START / STOP / LESS / MORE buttons |
| `lcd.c`, `lcd.pio` | ILI9341 over an 8-bit 8080 bus (PIO1), 8×16 font |
| `touch.c` | resistive touch on shared LCD pins, calibration in flash |
| `ui.c` | touch-screen pages |
| `scpi.c` | SCPI parser (USB and UART) |
| `debug.c` | service console over USB |

Build:

```sh
cd firmware
cmake -B build -G Ninja
cmake --build build
# flash build/induction_heater_pico1.uf2 (BOOTSEL drive or picotool)
```

## Remote control (SCPI)

The ESP32 bridges TCP port 5025 to the Pico UART, so the laptop is galvanically isolated from the
power stage. Examples:

```
*IDN?                 identification
MODE PLL              closed-loop mode
OUTP ON / OUTP OFF    start / stop
MEAS:ALL?             state, f [Hz], duty [%], theta, phi, samples, capacitive events
CONF:POW 50           power 5–100 %
CONF:THET 40          phase setpoint [deg]
SYST:ERR?             last error
```

Tools in `firmware/tools/`: `wifi_log.py` (CSV logging), `power_sweep.py` (remote power sweep).

## Results

- Locked at θ = 40.0 ± 0.2° during steady heating; a heated rod slowly lowers the resonance and the
  loop follows it.
- Rod detection: lock at 78.15 kHz empty vs. 79.05–79.2 kHz with the rod; the heater starts by
  itself within 0.5 s after the rod is inserted and returns to `NOLOAD` when it is pulled out.
- Power sweep 100 → 10 → 100 % with the rod stays in `RUN` without faults; the lock frequency rises
  by about 1.2 kHz at low power.

## Repository layout

| Folder | Content |
|---|---|
| `firmware/` | Pico firmware (C, Pico SDK, PIO), tools, MISRA report |
| `dokumentace/` | KiCad project, schematics PDF, documentation (LaTeX + PDF, Czech) |
| `esp32/` | ESP32 Wi-Fi bridge TCP 5025 ↔ UART (PlatformIO) |

## Safety

The tank carries around 100 A peak at full bus voltage and the bridge runs from a mains-derived DC
bus in the full version. Never connect USB to the Pico while the power stage is on; use the Wi-Fi
bridge instead.
