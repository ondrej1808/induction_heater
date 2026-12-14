# MISRA C:2012 analýza firmwaru

- **Nástroj:** Cppcheck 2.22.0 + addon `misra.py` (MISRA C:2012 vč. Amendment 1 a 2), spuštěno nad `build_new/compile_commands.json`, filtr `src/*.c`.
- **Datum:** 14. 12. 2026, stav po přeformátování (Allman) a makrech ILI9341, před commitem.
- **Rozsah:** 9 souborů `src/*.c` a jejich hlavičky. SDK a generované `*.pio.h` jsou mimo rozsah.
- **Surový výstup:** `tools/misra_raw.txt` (897 řádků, z toho 879 v `src/`).
- Texty pravidel MISRA jsou licencované a nejsou součástí nástroje; popisy níže jsou zkrácené vlastními slovy.

## 1. Souhrn podle pravidel

| Pravidlo | Kategorie | Počet | Co říká (zkráceno) | Hodnocení |
|---|---|---:|---|---|
| 15.6 | Required | 155 | tělo `if`/`for`/`while` musí být ve `{}` | styl; `if (x) break;` na jednom řádku |
| 17.3 | Mandatory | 146 | žádná implicitní deklarace funkce | **falešné** – cppcheck nerozbalil hlavičky SDK (`tusb_compiler.h: #error`), GCC překládá bez varování |
| 12.1 | Advisory | 90 | závorkovat priority operátorů | styl |
| 17.7 | Required | 71 | návratovou hodnotu nevyhazovat bez `(void)` | `printf`, `snprintf`, `pio_claim...` |
| 10.8 | Required | 64 | složený výraz nepřetypovat na jiný esenciální typ | převody float↔int ve výpočtech |
| 21.6 | Required | 63 | nepoužívat `<stdio.h>` | vědomá odchylka: konzole a SCPI |
| 10.4 | Required | 59 | operandy stejné kategorie (signed/unsigned) | chybějící `u` u konstant |
| 10.1 | Required | 53 | nevhodný typ operandu (bool v aritmetice, posuvy signed) | |
| 12.3 | Advisory | 38 | nepoužívat operátor čárka | `for (...; s++, x += ...)` |
| 15.5 | Advisory | 20 | jeden `return` na konci funkce | časné návraty v parserech |
| 17.8 | Advisory | 14 | neměnit parametr funkce | |
| 15.7 | Required | 12 | řetěz `if … else if` zakončit `else` | |
| 14.4 | Required | 10 | podmínka musí být esenciálně bool | `while (*p)`, `if (n & INIT_DELAY)` |
| 8.9 | Advisory | 7 | objekt použitý v jedné funkci definovat v ní | např. `s_init_seq` (přesunuto záměrně) |
| 10.3 | Required | 7 | přiřazení do užšího/jiného typu | |
| 21.7 | Required | 6 | nepoužívat `atoi`/`atof` | `debug.c` |
| 2.5 | Advisory | 6 | nepoužitá makra | `board_pins.h` (SD karta) |
| 7.3, 18.4, 13.3, 5.9, 22.8, 22.9, 13.4 | R/A | 4–5 | přípona `l`, aritmetika ukazatelů, `*p++`, unikátní jména, `errno` u `strtol`, přiřazení ve výrazu | |
| 2.2, 14.1, 14.2, 11.9 | Required | 2 | mrtvý kód, **float jako řídicí proměnná smyčky**, tvar `for`, `NULL` | viz 2. |
| 7.4, 21.15, 16.4, 15.1, 12.2 | R/A | 1 | literál do ne-const, typy u `memcpy`, `switch` bez `default`, `goto`, rozsah posuvu | viz 2. |

Mimo MISRA: 11× „proměnná může být `const`“ a 1× `uninitvar` (`debug.c:264`, falešné – čte se jen `n` naplněných bajtů).

## 2. Nálezy, které stojí za pozornost

1. **`wrap180()` – `heater_ctrl.c:269` (14.1).** Smyčky `while (a > 180) a -= 360;` používají float jako řídicí proměnnou. Kromě porušení pravidla je tu skutečné riziko: pro velmi velkou hodnotu (≥ 2^24·360) se `a - 360` už nezmění a smyčka je **nekonečná – zablokovala by jádro 1 včetně ochran**. V provozu je argument omezen měřením (vzorky nad 120° se zahazují), přesto je bezpečnější `fmodf()` nebo kontrola rozsahu.
2. **`switch (st)` bez `default` – `heater_ctrl.c:380` (16.4).** Všechny stavy jsou ošetřeny, ale při poškození proměnné by automat nic neudělal a výstupy by zůstaly v posledním stavu. Doporučení: `default: go_fault(...)`.
3. **`strtol` bez kontroly `errno`, `atoi` (22.8, 22.9, 21.7)** – jen servisní konzole `debug.c`; chybné číslo se tiše převede na 0. Nízké riziko.
4. **Návratové hodnoty (17.7)** – např. `snprintf` se nekontroluje na zkrácení; výstupní buffery jsou dimenzované, riziko nízké.
5. **Smíšené signed/unsigned a float↔int (10.x, 105× dohromady)** – žádný konkrétní přetok jsem nenašel, ale jde o nejčastější zdroj skrytých chyb.
6. **Falešné nálezy:** 17.3 (146×) a pravděpodobně 7.4 (`s_err` je pole, ne ukazatel) a 12.2 (`0xFFu << 6` je v rozsahu).

## 3. Vědomé odchylky (deviations)

| Pravidlo | Důvod |
|---|---|
| 21.6 `<stdio.h>` | USB/UART konzole a SCPI jsou postavené na `printf`/`getchar` Pico SDK |
| 15.1 `goto` v `lcd_init()` | jediný skok přes jednorázovou inicializaci PIO při re-inicializaci displeje |
| 8.9 `s_init_seq` | tabulka je záměrně mezi globálními daty modulu kvůli čitelnosti |
| 15.5 vícenásobný `return` | parsery SCPI a dotyku; zjednodušuje ošetření chyb |
| 18.4 / 13.3 `*p++` | průchod inicializační tabulkou a řetězci |

## 4. Závěr

Firmware MISRA C:2012 nesplňuje, což je u prototypu na Pico SDK očekávané (SDK samo MISRA nedodržuje). Naprostá většina nálezů je stylová (závorky, `{}`, `u` přípony, `(void)`). Funkčně významné jsou dva body: **nekonečná smyčka ve `wrap180()` při extrémní hodnotě** a **chybějící `default` ve stavovém automatu**. Úprava by se dala udělat v rámci budoucích vylepšení bez změny chování.

Opakování: `cppcheck --project=build_new/compile_commands.json --file-filter="*src/*.c" --addon=<cesta>/misra.py --addon-python=python --enable=warning,style`.

## 5. Stav po opravách (2026-12-14)

Nálezy v `src/` mimo 17.3 (falešně pozitivní – SDK hlavičky) a 21.6 (stdio, odchylka): **529 → 35**.

Opraveno mj.: `wrap180()` přes `fmodf` (už se nemůže zacyklit), `switch` stavového automatu má
`default` → FAULT, jeden výstup z funkcí, žádné `goto`/`continue`, `(void)` u ignorovaných
návratů, `strtof/strtol` s kontrolou `errno`, pojmenované konstanty místo magických čísel,
explicitní porovnání místo `!strcmp`, `heater_core1_entry` rozdělen na kroky
(`tick_begin`, `supervise`, `state_step`, `guard_and_output`, `publish`).
Debug příkaz `pin` nově přijme jen piny LCD (dřív šlo sáhnout i na hradla IGBT).

Zbývající (35): 8.9 (tabulky na úrovni souboru – odchylka), 7.3/7.4/12.1/10.4/10.8 drobnosti
stylu (malé `f` u literálů, závorky), 5.9 (`s_status` ve dvou souborech), `misra-config`
(neznámá SDK makra). Funkční vliv nemají.

**Pozor:** změny strukturu kódu mění – před provozem s výkonovou částí nutno otestovat na HW
(start/stop, PLL zámek, PDM, detekce tyče, SCPI přes ESP32).
