# Induction heater – firmware pro Raspberry Pi Pico 1 (bez Wi-Fi), ovládání dotykovým TFT

Varianta projektu `induction_heater_fw` (Pico 2 W + web). Regulace je stejná – PIO generátor
pro polomost s dead-time, PIO měření fáze, PLL/PI smyčka na core1. Místo webu je ovládání
**dotykovým displejem** mcufriend 2,4"/2,8" (ILI9341, 8bit paralelní, odporový dotyk, microSD).

## Zapojení (`hardware/wiring.kicad_sch`)

| Pico | Signál | Poznámka |
|---|---|---|
| GP2 / GP3 | gate HS / LS | do budiče polomostu |
| GP4 | PHASE | výstup komparátoru (deska phase_sense, LM393CN) |
| GP6–GP13 | LCD_D0–D7 | PIO1, 8bit sběrnice |
| GP27 (ADC1) | LCD_WR | PIO side-set; zároveň dotyk YP (varianta B) |
| GP26 (ADC0) | LCD_RS | zároveň dotyk XM |
| GP28 (ADC2) | LCD_CS | zároveň dotyk YP (varianta A) |
| GP14 | LCD_RST | |
| 3V3 | LCD_RD | displej jen pro zápis (74HC245 jsou jednosměrné) |
| GP16/17/18/19 | SD_DO/SS/SCK/DI | SPI0, zatím nevyužito |
| 3V3_OUT | shield 3V3 | **shield jen z 3,3 V**, pin 5V nezapojovat |
| VBUS | +5 V | napájení LM393 na desce phase_sense |

Dotyk sdílí piny s displejem, proto jsou WR/RS/CS na třech ADC pinech. Existují dvě zapojení
dotyku (XP/YM = D0/D1 nebo D6/D7) – firmware variantu pozná při prvním dotyku.

## DEMO 1 – nepájivé pole (bez izolace, 12 V lab zdroj, limit 3 A)

| Odkud | Kam |
|---|---|
| Lab zdroj 12 V (limit nejdřív ~0,5 A) | Vbus polomostu + napájení budičů |
| GND lab zdroje | GND polomostu **a** GND Pica (společná zem – bez izolace) |
| Pico GP2 / GP3 | vstupy budiče HS / LS (3,3 V logika – ověř, že budič bere 3,3 V) |
| Polomost → C 2u2 → Ls 47 µH → CT → trafo 10:1 → Cw ‖ Lw | test_tank.kicad_sch |
| CT sekundár | deska/obvod phase_sense (22 R, LM393CN) → Pico GP4 |
| Pico VBUS (5 V z USB) | LM393 VCC |
| Tlačítko START | GP20 ↔ GND |
| Tlačítko STOP (+ reset poruchy) | GP21 ↔ GND |
| Tlačítko −výkon (θ +5°) | GP22 ↔ GND |
| TFT shield | podle tabulky níže (napájení jen 3V3) |

Tlačítka používají interní pull-upy, žádné rezistory nejsou potřeba. Pico napájej z USB z PC
(sériový výpis stavu); pokud je PC na stejné zemi s lab zdrojem, je to v pořádku jen bez sítě na Vbus.
Vždy nejdřív pusť polomost bez zátěže a osciloskopem ověř dead-time na GP2/GP3 a na gatech.

## Ovládání

- **Hlavní obrazovka:** stav, frekvence, θ, f_lock, počet kapacitních zásahů, sloupec výkonu,
  tlačítka START, STOP (zároveň reset poruchy), − / + (výkon = nastavená θ), SET.
- **SET:** všechny parametry (θ set, f min/max, θ min, kompenzace zpoždění, dead-time, Kp, Ki,
  rychlost sweepu, referenční fáze, invert). Výběr řádku dotykem, UP/DOWN, − / +, BACK.
  Tlačítko CAL spustí kalibraci dotyku.
- **Kalibrace dotyku:** 3 křížky; uloží se do posledního sektoru flash (jen když ohřev stojí).
  Spustí se sama při prvním startu.
- Parametry se zatím neukládají (po restartu výchozí hodnoty).

## Bezpečnost
- Hlavní smyčka core0 (UI) „krmí“ heartbeat; když se zasekne na > 1 s, ohřev přejde do FAULT.
- Ostatní ochrany stejné jako u Pico 2 W verze (kapacitní režim, chybějící fáze, rezonance nenalezena).

## Build

Pico SDK 2.2.0, board `pico` (RP2040).

```bash
cmake -S . -B build -G Ninja
cmake --build build
picotool load -x build/induction_heater_pico1.uf2
```

Při zrcadleném / obráceném obrazu změň `LCD_MADCTL` v `src/board_pins.h` (tento shield 0xA8).

## Soubory
- `src/heater.pio`, `src/heater_ctrl.c/h` – regulace (sdílená s Pico 2 W verzí)
- `src/lcd.pio`, `src/lcd.c/h` – ILI9341 přes PIO1, text 8×16 (`src/font8x16.h`, `tools/gen_font.py`)
- `src/touch.c/h` – odporový dotyk + kalibrace ve flash
- `src/ui.c/h` – obrazovky
- `tools/gen_wiring.py`, `tools/kisch.py` – generátor KiCad schématu zapojení

## Stav
- [x] přeloží se (53 kB)
- [x] test na HW: ILI9341 OK, MADCTL 0xA8, dotyk varianta B
- Debug: sériová konzole na USB (help): pin/walk/wire/init/fill/cmd/cal; cal nebo STOP při zapnutí = kalibrace dotyku
- [ ] ukládání parametrů do flash

## Dálkové ovládání – SCPI přes USB sériovku (COM, 115200)

Stejný port jako debug konzole. Řádek začínající `*`, obsahující `:` nebo končící `?`
(nebo `OUTP` / `MODE` / `FREQ` / `DUTY`) se bere jako SCPI – bez echa, dotaz vrací jeden řádek.
Velikost písmen nehraje roli, krátký i dlouhý tvar (`FREQ` = `FREQuency`), více příkazů přes `;`.

| Příkaz | Význam |
|---|---|
| `*IDN?`, `*RST`, `*OPC?` | identifikace / výstupy vypnout + výchozí open-loop hodnoty / `1` |
| `MODE OPEN\|PLL`, `MODE?` | co spustí `OUTP ON` – open loop nebo PLL (sweep + zámek) |
| `OUTP ON\|OFF`, `OUTP?` | start / stop + reset poruchy |
| `FREQ <Hz>`, `FREQ?` | frekvence open loop (15–200 kHz) |
| `DUTY <%>`, `DUTY?` | střída HS open loop (5–95 %) |
| `CONF:DEAD\|THET\|THMI\|FMIN\|FMAX\|DEL\|KP\|KI\|RATE\|REF\|INV <v>` (+ `?`) | parametry regulace |
| `MEAS:FREQ? THET? PHI? SAMP? DUTY? CAP? STAT? FAUL?` | měření |
| `MEAS:ALL?` | `stav,f_Hz,duty_%,theta,phi,samples,cap` |
| `SYST:ERR?` | poslední chyba |

Příklad: `FREQ 75000;DUTY 40;OUTP ON` → osciloskopem ověřeno 75,00 kHz, HS 5,14 µs, LS 7,70 µs.
Periodický výpis stavu je ve výchozím stavu vypnutý (`q` ho zapne).
