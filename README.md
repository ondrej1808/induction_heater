# Induction heater with PLL (FINAL DEMO)

Half-bridge induction heater (IGW25N120H3 IGBTs, ETD44 28:10 transformer, parallel tank ~75 kHz)
controlled by a Raspberry Pi Pico (RP2040) with a digital phase-locked loop.

**Video demo:** [![Induction heater with PLL – demo](https://img.youtube.com/vi/zl8ycpioWkE/hqdefault.jpg)](https://www.youtube.com/watch?v=zl8ycpioWkE)

https://www.youtube.com/watch?v=zl8ycpioWkE

| Folder | Content |
|---|---|
| `firmware/` | Pico firmware (C, Pico SDK, PIO): PLL loop on core 1, touch UI, SCPI, debug console |
| `dokumentace/` | Documentation (LaTeX + PDF, Czech), schematics |
| `esp32/` | ESP32 Wi-Fi bridge: TCP 5025 <-> UART (SCPI), PlatformIO |

Build firmware: `cmake -B build -G Ninja && cmake --build build` (needs Pico SDK).
