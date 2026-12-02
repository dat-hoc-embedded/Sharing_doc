## 0. `EFR32BG27C320` Hardware Profile (Read First!)
*(Datasheet Tables 2.1, 4.2, 4.3, 4.4, 4.29; RM §13.3.7)*

| Parameter | **Buck DC-DC Mode (`VREGVDD`)** | **Boost DC-DC Mode (`VBAT`)** |
|---|---|---|
| **Exact OPNs** | `EFR32BG27C320F768GJ39-B` (-40..85 °C) / `IJ39-B` (-40..125 °C) — **WLCSP39**, 768 kB Flash, 64 kB RAM, 19 GPIOs | Same silicon; **PCB must hardwire ONLY ONE mode** *(Table 4.2 Note 3)* |
| **Input Voltage ($V_{\text{in}}$)** | **2.2 – 3.8 V** (60 mA reg.) · **1.8 – 3.8 V** (≤ 5 mA or Bypass) | **0.8 – 1.7 V** (typ 1.5 V single-cell) |
| **Regulated Output ($V_{\text{OUT}}$)** | **1.8 V** (`DVDD`, typ **91%** efficiency) | **1.8 V** (`DVDD`, typ **91%** efficiency) |
| **Max Output Load ($I_{\text{LOAD}}$)** | **60 mA** (EM0/1 & Bypass) · **5 mA** (EM2/3) | **25 mA** (EM0–EM3) · **≤ 0.5 mA** off-chip at startup |
| **Required PCB Pin Ties** | Tie `VBAT` & `BOOST_EN` to **`VSS` (GND)**; $L = 2.2\,\mu\text{H}, C = 4.7\,\mu\text{F}$ | Tie `VREGVDD` directly to **`DVDD`**; $L = 2.2\,\mu\text{H}, C = 10\,\mu\text{F}$ |
| **Max BLE TX Power** | **`+4 dBm`** (`+4.2 dBm` typ, Table 4.29) — **+6 / +8 dBm NOT supported on C320!** | **`+4 dBm`** max — **+6 / +8 dBm NOT supported on C320!** |
| **Deepest Shutdown Mode** | **EM4** (`0.18 µA`, via Buck Bypass — `BURAM` kept) | **Boost Shutdown** (`BOOST_EN = 0`: **`10.4 nA`** — **EM4 NOT supported**, `BURAM` lost) |
| **WLCSP39 Special Notes** | `tMODE_SWITCH` (EM2/3→EM0/1) = **16 µs typ / 32 µs max** (same as Boost); bare silicon die is **light-sensitive** (opaque cover needed to prevent photo-leakage) | Same |

> **Why Boost current (mA/µA) is ~2× Buck current:** Both converters run at ~91% efficiency into `1.8 V DVDD`, so **actual power ($P = V_{\text{in}} \cdot I_{\text{in}}$) is nearly identical** — Boost draws ~2× current simply because its battery voltage (`1.5 V`) is half of Buck's (`3.0 V`). Both **Current** and **Power ($P = V \cdot I$)** are shown below.

---

## 1. MCU Energy Modes: EM0, EM1, EM2, EM3, EM4 & Boost Shutdown
*Typical at $T_A = 25\,^\circ\text{C}$, `AVDD=DVDD=IOVDD=RFVDD=PAVDD=1.8 V` from DC-DC, all peripherals disabled (Datasheet Tables 4.7, 4.8, 4.9, 4.10).*

| Mode | Clock / Condition | **Buck @ 3.0 V** — Current (`Power`) | **Boost @ 1.5 V** — Current (`Power`) | Hardware Wake Time *(Table 4.14)* |
|---|---|---|---|---|
| **EM0** (Active) | 76.8 MHz HFRCO+DPLL, VSCALE2 — `while` loop | **29 µA/MHz** ≈ 2.23 mA (`6.68 mW`) | **59 µA/MHz** ≈ 4.53 mA (`6.80 mW`) | — |
| **EM0** (Active) | 76.8 MHz HFRCO+DPLL, VSCALE2 — `Prime` | **32 µA/MHz** ≈ 2.46 mA (`7.37 mW`) | **65 µA/MHz** ≈ 4.99 mA (`7.49 mW`) | — |
| **EM0** (Active) | 76.8 MHz HFRCO+DPLL, VSCALE2 — **`CoreMark`** *(real load)* | **42 µA/MHz** ≈ **3.23 mA** (`9.68 mW`) | **86 µA/MHz** ≈ **6.60 mA** (`9.91 mW`) | — |
| **EM0** (Active) | 38.4 MHz HFXO, VSCALE1 — `while` / `Prime` | **30 µA/MHz** ≈ 1.15 mA (`3.46 mW`) | **60 / 61 µA/MHz** ≈ 2.30 / 2.34 mA (`3.46 / 3.51 mW`) | — |
| **EM0** (Active) | 38.4 MHz HFXO, VSCALE1 — **`CoreMark`** *(real load)* | **43 µA/MHz** ≈ **1.65 mA** (`4.95 mW`) | **86 µA/MHz** ≈ **3.30 mA** (`4.95 mW`) | — |
| **EM0** (Active) | 38 MHz HFRCO, VSCALE1 — `while` | **25 µA/MHz** ≈ 0.95 mA (`2.85 mW`) | **50 µA/MHz** ≈ 1.90 mA (`2.85 mW`) | — |
| **EM0** (Active) | 26 / 16 / 1 MHz HFRCO, VSCALE1 — `while` | 27 / 33 / 229 µA/MHz (`2.11 / 1.58 / 0.69 mW`) | 55 / 65 / 447 µA/MHz (`2.15 / 1.56 / 0.67 mW`) | — |
| **EM1** (Sleep) | 76.8 MHz HFRCO+DPLL, VSCALE2 | **19 µA/MHz** ≈ **1.46 mA** (`4.38 mW`) | **38 µA/MHz** ≈ **2.92 mA** (`4.38 mW`) | 3 HCLKs (Flash) / 1.44 µs (RAM) |
| **EM1** (Sleep) | 38.4 MHz HFXO, VSCALE1 | **20 µA/MHz** ≈ **0.77 mA** (`2.30 mW`) | **41 µA/MHz** ≈ **1.57 mA** (`2.36 mW`) | 3 HCLKs (Flash) / 1.44 µs (RAM) |
| **EM1** (Sleep) | 38 / 26 / 16 / 1 MHz HFRCO, VSCALE1 | 16 / 18 / 23 / 220 µA/MHz | 31 / 35 / 46 / 428 µA/MHz | 3 HCLKs (Flash) / 1.44 µs (RAM) |
| **EM2** (Deep Sleep) | VSCALE0, **Full 64 kB RAM** + RTC (LFXO or LFRCO) | **1.6 µA** (`4.80 µW`) | **3.1 µA** (`4.65 µW`) | 13.1 µs (no VS) · 37.7 µs (+1 VS) · **50.2 µs** (+2 VS) |
| **EM2** (Deep Sleep) | VSCALE0, **24 kB RAM** + RTC (LFXO) | **1.4 µA** (`4.20 µW`) | **2.6 µA** (`3.90 µW`) | *(+160 µs typ if HFXO restart needed)* |
| **EM2** (Deep Sleep) | VSCALE0, **24 kB RAM** + RTC (LFRCO **Precision / PD0C**) | **1.8 µA** (`5.40 µW`) | **3.5 µA** (`5.25 µW`) | *(same)* |
| **EM2** (Deep Sleep) | VSCALE0, **8 kB RAM** + RTC (LFXO or LFRCO) | **1.3 µA** (`3.90 µW`) | **2.5 µA** (`3.75 µW`) | *(same)* |
| **EM2** (Deep Sleep) | VSCALE0, **8 kB RAM** + RTC (LFXO, no RadioRAM/cache/EM01 ret.) | **1.1 µA** (`3.30 µW`) | **2.1 µA** (`3.15 µW`) | *(same)* |
| **EM3** (Stop) | VSCALE0, **8 kB RAM** + RTC on **ULFRCO** | **1.1 µA** (`3.30 µW`) | **2.2 µA** (`3.30 µW`) | 13.1 / 37.7 / 50.2 µs |
| **EM4** (Shutoff) | **Bypass @ 3.0 V**: No BURTC, no LF osc *(Table 4.9)* | **0.18 µA** typ / 0.4 µA max (`0.54 µW`) *(0.14 µA @ 1.8 V)* | **N/A — Unsupported in Boost** | **10.4 ms** + Secure Boot (**16–64.5 ms**, Table 4.15) |
| **EM4** (Shutoff) | **Bypass @ 3.0 V**: BURTC + LFXO *(Table 4.9)* | **0.51 µA** (`1.53 µW`) *(0.43 µA @ 1.8 V)* | **N/A — Unsupported in Boost** | *(same)* |
| **EM4** (Shutoff) | **Bypass @ 3.0 V**: ETAMPDET active (ULFRCO 100 Hz) | **0.42 µA** (`1.26 µW`) | **N/A — Unsupported in Boost** | *(same)* |
| **Boost Shutdown** | `BOOST_EN = 0`, all rails unpowered (`ISHDN`) | **N/A (Buck ties `BOOST_EN` to GND)** | **10.4 nA** typ / 20 nA max (`0.0156 µW`) | **5–10 ms** Boost start + Secure Boot (**16–64.5 ms**) |
| **Boost Shutdown** | `BOOST_EN = 0`, `IOVDD` still powered externally | **N/A** | **31.3 nA** typ / 50 nA max (`0.047 µW`) | *(same)* |
| **Hard Pin Reset** | `RESETn` held low (`IRST`) | **530 µA** *(3.0 V No-DCDC / Bypass)* | **629 µA** (`BOOST_EN = 1`) | — |

---

## 2. BLE Radio Consumption on `EFR32BG27C320` (RX & TX up to `+4 dBm`)
*Measured at `RHCLK = 38.4 MHz`, `2.4 GHz`, all MCU peripherals disabled, $T_A = 25\,^\circ\text{C}$ (Datasheet Tables 4.11 & 4.12).*

| BLE Mode | PHY / PA Setting | Power State | **Buck @ 3.0 V** — Current (`Power`) | **Boost @ 1.5 V** — Current (`Power`) |
|---|---|---|---|---|
| **RX Active / Listen** | **BLE 1M** (2GFSK) | **EM1P** *(Radio clocks only, VSCALE1)* | **3.6 / 3.6 mA** (`10.8 mW`) | **7.5 / 7.6 mA** (`11.3 / 11.4 mW`) |
| **RX Active / Listen** | **BLE 1M** (2GFSK) | EM1 (VSCALE1 / VSCALE2) | 3.8–3.9 / 4.0 mA (`11.4–12.0 mW`) | 8.0–8.1 / 8.4–8.5 mA (`12.0–12.8 mW`) |
| **RX Active / Listen** | **BLE 2M** (2GFSK) | **EM1P** *(VSCALE1)* | **4.0 / 4.1 mA** (`12.0 / 12.3 mW`) | **8.4 / 8.6 mA** (`12.6 / 12.9 mW`) |
| **RX Active / Listen** | **BLE 2M** (2GFSK) | EM1 (VSCALE1 / VSCALE2) | 4.3 / 4.5 mA (`12.9 / 13.5 mW`) | 8.9–9.1 / 9.4–9.6 mA (`13.4–14.4 mW`) |
| **RX Active / Listen** | **BLE Coded 125k / 500k** | **EM1P** *(VSCALE1)* | **3.8 / 3.8 mA** (`11.4 mW`) | **7.9–8.0 mA** (`11.9–12.0 mW`) |
| **RX Active / Listen** | **BLE Coded 125k / 500k** | EM1 (VSCALE1 / VSCALE2) | 4.0–4.1 / 4.2–4.3 mA (`12.0–12.9 mW`) | 8.4–8.5 / 8.8–8.9 mA (`12.6–13.4 mW`) |
| **TX @ `0 dBm`** | **0 dBm Low-Power PA** *(use this!)* | **EM1P** *(VSCALE1)* | **4.1 mA** (`12.3 mW`) | **8.2 mA** (`12.3 mW`) |
| **TX @ `0 dBm`** | **0 dBm Low-Power PA** | EM1 (VSCALE1 / VSCALE2) | 4.3 / 4.5 mA (`12.9 / 13.5 mW`) | 8.7 / 9.0 mA (`13.1 / 13.5 mW`) |
| **TX @ `0 dBm`** | High-Power PA *(inefficient at 0 dBm)* | EM1P / EM1 (VS1) / EM1 (VS2) | 5.8 / 6.1 / 6.2 mA (`17.4–18.6 mW`) | 12.2 / 12.7 / 12.9 mA (`18.3–19.4 mW`) |
| **TX @ `+4 dBm`** | **High-Power PA (`C320` Max TX!)** | **EM1P** *(VSCALE1)* | **7.6 mA** (`22.8 mW`) | **15.9 mA** (`23.9 mW`) |
| **TX @ `+4 dBm`** | **High-Power PA (`C320` Max TX!)** | EM1 (VSCALE1 / VSCALE2) | 7.9 / 8.0 mA (`23.7 / 24.0 mW`) | 16.4 / 16.6 mA (`24.6 / 24.9 mW`) |
| **TX @ `+6 / +8 dBm`** | High-Power PA | — | **Not supported on `EFR32BG27C320`** *(max = +4 dBm)* | **Not supported on `EFR32BG27C320`** *(max = +4 dBm)* |

---

## 3. Flash & NVM3 Consumption (Hardware Spec + Derived Operation Energy)
*Datasheet Table 4.13 specifies Flash array max current at `VFLASH` (`DVDD = 1.8 V`, $T_A = 25\,^\circ\text{C}$); it does **not** publish separate Buck/Boost rows for Flash. Flash write/erase **requires EM0 + VSCALE2** (blocks EM2/EM3 & halts SRAM for 32 µs if upscaling from VSCALE1 — Table 4.14; [NVM3_Verified_Knowledge.md](file:///e:/STUDY/AI_Learning/Silabs_IoT/Knowledge_map/NVM3_Verified_Knowledge.md)).*

| Flash / NVM3 Operation | Duration (Typ / Max) | Datasheet Flash Rail Spec (`DVDD = 1.8 V`) | Est. Battery Input Current *(Flash + EM0 VS2)* `[CALC @ η=91%]` | Approx. Energy / Event `[CALC]` |
|---|---|---|---|---|
| **NVM3 Read (`nvm3_readData`)** | Few µs *(RAM cache hit: 8 B/entry)* | Memory-mapped read (included in EM0) | Buck: ~**2.5–3.2 mA** · Boost: ~**5.0–6.6 mA** *(EM0 only)* | **< 0.1 µJ** |
| **Flash 1-Word Program (32-bit)** | **44 µs** (40–48 µs) | $I_{\text{WRITE}} \le \mathbf{2.5\,\text{mA}}$ | Flash part: **≤ 1.65 mA** (Buck) / **≤ 3.30 mA** (Boost) + EM0 VS2 | **~0.5–0.6 µJ** |
| **Flash 128-Word Burst (512 B)** / **Typical NVM3 Write** | **11 µs/word** (10–12 µs) → **1.41 ms** for 512 B | $I_{\text{WRITE}} \le \mathbf{2.5\,\text{mA}}$ | Flash part: **≤ 1.65 mA** (Buck) / **≤ 3.30 mA** (Boost) + EM0 VS2 | **~16–20 µJ** *(per 512 B)* |
| **Flash 8 kB Page Erase** / **NVM3 Repack (`nvm3_repack`)** | **13 ms** (11–15 ms) *(IRQs locked on S2!)* | $I_{\text{ERASE}} \le \mathbf{1.7\,\text{mA}}$ | Flash part: **≤ 1.12 mA** (Buck) / **≤ 2.24 mA** (Boost) + EM0 VS2 | **~130–170 µJ** *(≈ **30–35 sec** of EM2 sleep!)* |
| **Mass Erase** | **77 ms** (62–87 ms) | $I_{\text{MERASE}} \le \mathbf{1.8\,\text{mA}}$ | Flash part: **≤ 1.19 mA** (Buck) / **≤ 2.37 mA** (Boost) + EM0 VS2 | **~0.8–1.0 mJ** |
| **Endurance / Voltage Limit** | `ECFLASH` ≥ **10,000 cycles**, `RETFLASH` ≥ **10 yrs** | $V_{\text{FLASH}} = \mathbf{1.71 - 3.8\,\text{V}}$ | ⚠️ Watch Boost 25 mA limit & coin-cell IR drop during concurrent BLE + NVM3! | — |

---

## 4. Power Domains, Oscillators & Peripherals Consumption

### 4A. Blocks with Separate Buck (3.0 V) vs. Boost (1.5 V) Datasheet Rows *(Tables 4.7–4.8)*
| Block / Power Domain | Lowest EM | **Buck @ 3.0 V** | **Boost @ 1.5 V** | Notes |
|---|---|---|---|---|
| **PD0B Domain Base Overhead** (`I_PD0B_VS`) | EM2 / EM3 | **+1.2 µA** (`+3.6 µW`) | **+2.3 µA** (`+3.45 µW`) | Added if **any** of `LETIMER0, IADC0, ACMP0, I2C0, WDOG0, EUSART0, PRS` is enabled in EM2/3 *(excludes peripheral's own current)* |
| **RAM Bank Retention** (`I_RAM`) — **8 kB** | EM2 / EM3 | **+0.043 µA** | **+0.086 µA** | Per retained 8 kB bank |
| **RAM Bank Retention** (`I_RAM`) — **24 kB** | EM2 / EM3 | **+0.13 µA** | **+0.26 µA** | Per retained 24 kB bank |
| **RAM Bank Retention** (`I_RAM`) — **32 kB** | EM2 / EM3 | **+0.17 µA** | **+0.34 µA** | Per retained 32 kB bank |
| **PD0C Overhead (LFRCO Precision Mode)** | EM2 | **+0.4 µA** *(1.4 → 1.8 µA)* | **+0.9 µA** *(2.6 → 3.5 µA)* | Includes periodic calibration against HFXO |

### 4B. Oscillators & Peripherals *(Datasheet Tables 4.16, 4.41–4.50 & RM §13; specified at nominal 3.0 V / AVDD / IOVDD rail unless noted)*
| Module | Power Domain | Lowest EM | Typical Current (Datasheet Rail Spec) | Key Constraint / Startup |
|---|---|---|---|---|
| **HFXO** (38.4 MHz crystal) | PD1 | EM1 | **415 µA** | Startup **160 µs** typ *(excl. `TIMEOUTSTEADY`)* |
| **HFRCO** (internal HF RC) | PD1 | EM1 | **28 µA** (4 MHz) · **92 µA** (19 MHz) · **172 µA** (38 MHz) · **289 µA** (80 MHz) + 3 µA/MHz clkout | Startup **0.6–1.2 µs** |
| **LFXO** (32.768 kHz crystal) | PDHV | EM4 *(BURTC)* | **254 nA** | Startup **43 ms** |
| **LFRCO** (32.768 kHz RC) | PDHV / PD0C | EM4 *(normal)* | **183 nA** (Normal) · **664 nA** (Precision, PD0C) | Startup **211 µs** (Normal) / **11.7 ms** (Precision) |
| **IADC0** (12-bit ADC) | **PD0B** | EM3 | **290 µA** typ / 385 µA max (1 Msps cont.) · **16 µA** (Standby, 1 µs wake) | Power-down wake **5 µs**; adds `I_PD0B_VS` in EM2/3 |
| **ACMP0** (Comparator) | **PD0B** | EM3 *(edge)* | **63 nA** (`BIAS=0`) to **47 µA** typ / 80 µA max (`BIAS=7`); w/ 30 mV hyst: **81 nA – 67 µA** | `VREFDIV` cont. **3.2–7.0 µA** vs sample/hold **66–72 nA**; `VSENSEDIV` cont. **1.7 µA** vs S/H **55 nA**; adds `I_PD0B_VS` in EM2/3 |
| **RFSENSE** (Wake-on-RF) | **PDHV** | **EM4** | **138 nA** (idle) · **131 nA** (selective OOK) | Works down to EM4 (Buck) |
| **BURTC + LFXO** | **PDHV** | **EM4** | **~0.33 µA** delta over EM4 base (`0.51 µA` total @ 3 V / `0.43 µA` @ 1.8 V) | Lost in Boost Shutdown (`DVDD = 0 V`) |
| **ETAMPDET** | **PDHV** | **EM4** | **~0.24 µA** delta over EM4 base (`0.42 µA` total @ 3 V, 100 Hz ULFRCO, 1 nF) | Works down to EM4 (Buck) |
| **GPIO** (19 pins on WLCSP39) | PDHV / IOVDD | EM4 *(EM4WU)* | Disabled pin leakage: **2.5 nA** (@ 3.0 V) / **1.5 nA** (@ 1.5 V) @ 25 °C (**250 / 200 nA** max @ 85–125 °C) | Pull-up/down $R_{\text{PULL}} = \mathbf{44\,\text{k}\Omega}$ (@3 V → **~68 µA** if shorted!) / **42 kΩ** (@1.5 V → **~36 µA**) |
| **EM2 Debug (`EM2DBGEN=1`)** | Debug | EM2 / EM3 | **~0.5 µA** extra *(RM §13.3.1.4)* | Active debugger attached forces emulated EM2 (HF clocks on!) |
| **EUSART0, I2C0, LETIMER0, WDOG0, PRS** | **PD0B** | EM2 / EM3 *(Port A/B only)* | *No standalone µA row in BG27 datasheet* — incurs **`I_PD0B_VS` (+1.2 µA Buck / +2.3 µA Boost)** + LF clock switching | `EUSART0` EM2 = 9600 baud UART or SPI secondary; `I2C0` EM2/3 = address match only *(Table 3.3)* |
| **USART0/1, TIMER0–4, I2C1, PDM, CRYPTOACC, GPCRC** | **PD1** | **EM1 only** | *No standalone µA row in BG27 datasheet* — consumes HF bus/peripheral dynamic current in EM0/EM1 only | Powered off in EM2/3 (holding `EM1` blocks EM2!) |
| **RTCC & EMU Temp Sensor** | PD0A | EM2 / EM3 | **Included** in EM2/EM3 baseline (`1.6 µA` Buck / `3.1 µA` Boost) | Temp sensor auto-samples every 250 ms in EM0–EM3 (off in EM4) |

---

Would you like me to **sync your updated [power_manager_knowledge_map.md](file:///e:/STUDY/AI_Learning/Silabs_IoT/Knowledge_map/power_manager_knowledge_map.md)** in your new `Knowledge_map` folder with all of our verified Chunks 1–4 notes, Energy Profiler setup, and this complete `EFR32BG27C320` Buck vs. Boost consumption table? Or are you ready to continue **Chunk 5's Retrieval Gate**?