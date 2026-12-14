# induction_heater_demo_final — FINAL_DEMO (stav podle reálné stavby, 2026-12-13)

Jeden hierarchický KiCad projekt `induction_heater_demo_final.kicad_pro`. PDF všech listů: `FINAL_DEMO_schemata.pdf`.

| Str. | Blok | Soubor | Obsah |
|---|---|---|---|
| 1 | blokové schéma | `induction_heater_demo_final.kicad_sch` | propojení bloků přes sheet piny |
| 2 | Control | `control.kicad_sch` | Pico 1, ESP32 MiniKit (UART), 7805 + 1N5819 → VSYS, 4 tlačítka, LCD shield |
| 3 | Gate driver | `driver.kicad_sch` | 2EDL, jen C3 100n na VDD (C4 4u7 a C6 100n nejsou osazené), C5 bootstrap, **bez gate odporů** |
| 4 | Power stage | `power.kicad_sch` | IGW25N120H3, HUR10120, snubbery 2n2+10R, dělič C4‖C7 / C5‖C11, **R16 80 mΩ mezi C5‖C11 a GND** |
| 5 | Transformer + tank | `tank.kicad_sch` | ETD44 28:10 (primár VS–VSC, sekundár), 2× 2u2 MKP ‖ pracovní cívka ~1 µH |
| 6 | Phase sense | `phase.kicad_sch` | LM393, R13 = 1 MΩ, svorka **2× 1N5819**, výstup PHASE → GP4 |

## UART Pico ↔ ESP32 (115200 8N1, 3,3 V)

| Pico 1 | ESP32 MiniKit |
|---|---|
| GP0 (pin 1) TX | IO16 (RX2) |
| GP1 (pin 2) RX | IO17 (TX2) |
| GND | GND |
| — | VCC ← +5 V (7805); 3V3 obou desek nespojovat |

ESP32 FW: `../esp32_scpi_bridge` (TCP 5025 ↔ UART2, `heater.local`, při ztrátě klienta pošle `OUTP OFF`).

## Regenerace

```
python tools/gen_project.py .
```

Symboly jsou v `ih.kicad_sym` (projektová knihovna). ERC: 0 nálezů (`erc.txt`).
