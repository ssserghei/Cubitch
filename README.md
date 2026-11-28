# Cubitch

A desk cube built on the **Kvadrat 2.0** board: a weather station and a Pomodoro timer
(flipping the cube sets a new timer value), with I2S sound (MAX98357A amplifier + INMP441
microphone), an accelerometer for orientation, a round 240x240 display and 8 GB of eMMC.

## Repository layout

The hardware lives outside this repository: KiCad 10 project of the main board in
`D:\GitHub\SSSoft_Projects\Kvadrat\Kvadrat 2.0\` (`Kvadrat_2.0.kicad_sch`, `Kvadrat_2.0.kicad_pcb`).

| Path | What |
|---|---|
| `firmware/hello_s3/` | Minimal sanity check: prints chip, flash and PSRAM size every second |
| `firmware/flashtest/` | SPI flash erase/write/verify/speed (upper 4 MB) + non-destructive eMMC test with backup/restore |
| `firmware/emmc_test/` | eMMC bring-up: init + R/W check + speed in every bus width / clock (non-destructive) |
| `firmware/emmc_stress/` | eMMC stress menu: speed table, 256 MB verify, random R/W, bus matrix, surface scan, soak |
| `firmware/kvadrat_display/` | GC9A01 display + read-only FAT32 animation player from eMMC (board 1 wiring, see below) |

Display datasheets (ER-TFT1.28-3, GC9A01): `D:\SSSWork\Koteach\koteach-pcb\Cat body v2.1\Datasheets\ER-TFT1.28-3\`.

## Board

| Ref | Part | Function |
|---|---|---|
| U1 | ESP32-S3-WROOM-1-N8R8 | MCU: 8 MB quad SPI flash (GigaDevice), 8 MB **octal** PSRAM |
| U2 | KLM8G1GETF-B041 | eMMC 8 GB (7.82 GB user area), 8-bit bus, VCCQ = 3.3 V |
| U3 | USBLC6-2SC6 | ESD protection on USB D+/D− |
| U4 | AMS1117CD-3.3 | 5 V → 3.3 V LDO |
| Q1 | AO3401A | P-MOSFET high-side switch for the display 3.3 V (gate = IO12) |
| P1 | TYPE-C-31-M-12 | USB-C: power + native USB-Serial/JTAG |
| D1/D2/D3 | LEDs | red / green / blue on IO1 / IO2 / IO3 |
| SW1 / SW2 | push buttons | Reset (EN) / user button (IO38) |
| J1 | FFC 20 pin 0.5 mm | to the head board (display, audio, I2C) |
| J2 | 4 pin | UART2 |
| J4 | IDC 2x5 1.27 mm SMD | external JTAG (spare GPIO header) |
| J11 | IDC 2x3 1.27 mm SMD | programming: EN / IO0 / UART0 |

Not on the main board: accelerometer, microphone, amplifier. They are wired as modules (below).

## ESP32-S3 pin map

From the netlist of `Kvadrat\Kvadrat 2.0\Kvadrat_2.0.kicad_sch` (checked against the `.kicad_pcb` pad nets, 2026-11-28).

| GPIO | Module pin | Net | Used for | Notes |
|---|---|---|---|---|
| IO0 | 27 | Boot | BOOT strap, J11.6 | board 1: display D/C after rework |
| IO1 | 39 | – | LED D1 red | board 1: display CLK after rework |
| IO2 | 38 | – | LED D2 green | |
| IO3 | 15 | – | LED D3 blue | strap (JTAG source), harmless |
| IO4 | 4 | Display_RES | display reset | J1.8 |
| IO5 | 5 | EMMC_D6 | eMMC | |
| IO6 | 6 | EMMC_CLK | eMMC | |
| IO7 | 7 | EMMC_D0 | eMMC | |
| IO8 | 12 | EMMC_D1 | eMMC | |
| IO9 | 17 | EMMC_D2 | eMMC | |
| IO10 | 18 | EMMC_D3 | eMMC | |
| IO11 | 19 | EMMC_CMD | eMMC | |
| IO12 | 20 | 3v3_disp_MC | display power (Q1 gate) | LOW = display on |
| IO13 | 21 | Display_SPI2_CS | display CS | J1.11 |
| IO14 | 22 | TX_2 | UART2 TX, J2.2 | **free**: accelerometer SDA |
| IO15 | 8 | RX_2 | UART2 RX, J2.3 | **free**: accelerometer SCL |
| IO16 | 9 | EMMC_D4 | eMMC | |
| IO17 | 10 | EMMC_D5 | eMMC | |
| IO18 | 11 | EMMC_D7 | eMMC | |
| IO19 | 13 | (unconnected in files) | USB D− | see "File mismatches" |
| IO20 | 14 | (unconnected in files) | USB D+ | see "File mismatches" |
| IO21 | 23 | Display_SPI2_MOSI | display MOSI | J1.9 |
| IO35 | 28 | Display_BLK_OUT | display backlight | **octal PSRAM pin** |
| IO36 | 29 | Display_SPI2_DS | display D/C | **octal PSRAM pin** |
| IO37 | 30 | Display_SPI2_CLK | display CLK | **octal PSRAM pin** |
| IO38 | 31 | btn | user button SW2 | |
| IO39 | 32 | SLAVE_MTCK | J4.4 | **free**: I2S BCLK |
| IO40 | 33 | SLAVE_MTDO | J4.6 | **free**: I2S WS |
| IO41 | 34 | SLAVE_MTDI | J4.8 | **free**: I2S DOUT → amp |
| IO42 | 35 | SLAVE_MTMS | J4.2 | **free**: I2S DIN ← mic |
| IO43 | 37 | ESP_TX | UART0 TX, J11.3 | spare; toggles with the ROM log at boot |
| IO44 | 36 | ESP_RX | UART0 RX, J11.5 | **free**: accelerometer INT |
| IO45 | 26 | – | test point only | strap (VDD_SPI), avoid |
| IO46 | 16 | – | R12 | strap, avoid |
| IO47 | 24 | EMMC_DS | eMMC data strobe | R13 |
| IO48 | 25 | EMMC_RST | eMMC reset | R6 pull-up |

The console runs over the native USB (`CDCOnBoot=cdc`), so UART0 (IO43/IO44) and UART2 (IO14/IO15)
are free. External JTAG is not needed (USB-JTAG is built in), so IO39–IO42 are free too.

eMMC: CMD and DAT lines have no external pull-ups; firmware enables the internal ones
(`SDMMC_SLOT_FLAG_INTERNAL_PULLUP`).

## Connectors

**J1 — FFC 20 pin to the head board**

| Pin | Net | Pin | Net |
|---|---|---|---|
| 1, 2, 3 | GND | 11 | Display_SPI2_CS (IO13) |
| 4, 5 | +5V | 12 | Display_SPI2_DS (IO36) |
| 6 | 3v3_display (switched by Q1) | 13 | AUDIO_I2S_DSDIN (TP 3V9) |
| 7 | AUDIO_CE_AMPL (TP 3V15) | 14 | AUDIO_I2S_MCLK (TP 3V8) |
| 8 | Display_RES (IO4) | 15 | I2C_SDA (TP 3V7) |
| 9 | Display_SPI2_MOSI (IO21) | 16 | I2C_SCL (TP 3V6) |
| 10 | Display_SPI2_CLK (IO37) | 17 | AUDIO_I2S_SCLK (TP 3V5) |
| | | 18 | AUDIO_I2S_LRCK (TP 3V4) |
| | | 19 | AUDIO_I2S_SDOUT (TP 3V3) |
| | | 20 | Display_BLK_OUT (IO35) |

The audio and I2C nets on J1 reach **only test points**, not the ESP32 (see "File mismatches").

**J2 — UART2, 4 pin:** 1 = +3V3, 2 = IO14 (TX_2), 3 = IO15 (RX_2), 4 = GND.

**J4 — JTAG 2x5 1.27 mm:** 1 = +3V3, 2 = IO42 (MTMS), 3 = GND, 4 = IO39 (MTCK), 5 = GND,
6 = IO40 (MTDO), 7 = GND, 8 = IO41 (MTDI), 9 = GND, 10 = n.c.

**J11 — programming 2x3 1.27 mm:** 1 = EN (Reset), 2 = +3V3, 3 = TXD0 (IO43), 4 = GND,
5 = RXD0 (IO44), 6 = IO0 (Boot).

## Proposed wiring of the modules

Amplifier and microphone are the same MAX98357A and INMP441 modules as in
`D:\GitHub\SSSoft_Projects\Home_alarm_ESP32-S3\` (proven there: `AudioI2S.h/.cpp`, `AudioTest`,
`WifiSpeaker`). One I2S port in full duplex, shared BCLK / WS, 32-bit stereo slots.

| Signal | ESP32 | Connector | MAX98357A | INMP441 |
|---|---|---|---|---|
| BCLK | IO39 | J4.4 | BCLK | SCK |
| WS / LRCLK | IO40 | J4.6 | LRC | WS |
| DOUT | IO41 | J4.8 | DIN | – |
| DIN | IO42 | J4.2 | – | SD |
| 3.3 V | – | J4.1 | – | VDD |
| 5 V | – | J1.4/5 or USB VBUS | VIN | – |
| GND | – | J4.3/5/7/9 | GND | GND, L/R (left slot) |
| SD_MODE | – | – | leave open (module pull-up = on) | – |

Accelerometer (model not chosen yet), I2C:

| Signal | ESP32 | Connector |
|---|---|---|
| SDA | IO14 | J2.2 |
| SCL | IO15 | J2.3 |
| INT | IO44 | J11.5 |
| 3.3 V / GND | – | J2.1 / J2.4 |

Add 4.7 kΩ pull-ups on SDA/SCL if the module has none. Spare after that: IO43 (J11.3) and the
LED pins IO1–IO3.

## Known problems

### Display on octal-PSRAM pins (IO35–IO37)

On the N8R8 module GPIO35/36/37 belong to the in-package octal PSRAM, but the display BL / DC / CLK
are routed there. With PSRAM enabled the display cannot work, and even with PSRAM disabled CLK and
DC did not work on board 1.

- **Board 1** (26.11.2026) is reworked: CLK cut from IO37 and wired to IO1 (red LED lost),
  D/C cut from IO36 and wired to IO0. BL stays on IO35. `firmware/kvadrat_display` is written for
  this wiring and is built with `PSRAM=disabled`.
- **Board 2** (28.11.2026) has no rework yet; the display needs the same two wires.
- **Next board revision:** move the display to free pins (e.g. IO39–IO42) and keep IO33–IO37 unused.

### File mismatches

- **USB:** in both the schematic and the PCB, USB D+/D− stop at U3 (USBLC6) and IO19/IO20 are marked
  unconnected, yet board 2 enumerates as USB-Serial/JTAG (303A:1001). Either the files are older than
  the manufactured board or the board has a rework. Check and update the files.
- **Audio / I2C on J1:** AUDIO_I2S_*, AUDIO_CE_AMPL and I2C_SDA/SCL go only to J1 and test points,
  not to the ESP32. To use audio or I2C on the head board, wire the test points to the free GPIOs above.

### eMMC 4-bit mode

1-bit and 8-bit work; 4-bit fails with CRC errors on data reads, while 8-bit (which uses the same
DAT0–DAT3 plus four more lines) is clean, so the wiring is fine and the cause is most likely the
driver. Use 8-bit.

## Bring-up results (board 2, 2026-11-28)

- Boot loop `invalid header: 0xffffffff` + `TG0WDT_SYS_RST` was a blank SPI flash, not a fault.
- Chip: ESP32-S3 (QFN56) rev v0.2, 8 MB PSRAM, 40 MHz crystal.
- SPI flash (GD, 8 MB): erase / write / verify of 4 MB passed; read 12.1 MB/s, write 0.43 MB/s.
- eMMC (8GTF4R, 7.82 GB, blank): 8-bit 40 MHz, 256 MB sequential verify + 800 random ops, no errors.
  64 KB blocks: write 22.4 MB/s, read 32.8 MB/s; 512 B blocks: write 0.9 MB/s.

## Build and flash

Arduino core esp32 3.3.8 (arduino-cli is bundled with Arduino IDE 2). The board shows up as a USB
serial port (native USB-Serial/JTAG); no BOOT button is needed for flashing.

```bash
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=8M,PSRAM=opi,FlashMode=qio firmware/emmc_stress
```

```bash
arduino-cli upload --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=8M,PSRAM=opi,FlashMode=qio -p COM21 firmware/emmc_stress
```

`kvadrat_display` needs `PSRAM=disabled` instead of `PSRAM=opi`.

`flashtest` and `hello_s3` print with `\n` only; the other sketches use `\r\n`.
