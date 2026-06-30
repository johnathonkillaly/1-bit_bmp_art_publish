# 1-Bit BMP Art Frame

Public/shareable version of a 400x300 1-bit e-paper art project.

This repo contains:

- `art/` - 195 ready-to-use 400x300 1-bit BMP files for an SD card.
- `preview/` - contact sheets for browsing the set on a normal screen.
- `sketch/eink_art_frame/` - an Arduino sketch for the ELECROW CrowPanel ESP32 4.2-inch E-Paper HMI display.

No Wi-Fi credentials, API keys, generation scripts, virtualenvs, or private history are included.

## Use The Art

1. Format a TF/microSD card as FAT32.
2. Create an `/art` directory at the root of the card.
3. Copy the `.bmp` files from this repo's `art/` folder into the card's `/art` folder.
4. Put the card in the display.

The Arduino sketch looks for uncompressed `400x300`, 1-bit BMP files in `/art`.

## Upload The Sketch

Open `sketch/eink_art_frame/eink_art_frame.ino` in Arduino IDE.

Recommended Arduino IDE settings:

- Board: `ESP32S3 Dev Module`
- Flash Size: `8MB (64Mb)`
- Partition Scheme: `Huge APP (3MB No OTA/1MB SPIFFS)`
- PSRAM: `OPI PSRAM`

The sketch uses the ESP32 board package's built-in `SD` and `SPI` libraries. The local `EPD.*`, `EPD_GUI.*`, `EPD_SPI.*`, and `EPD_font.h` files are included beside the sketch so it can use ELECROW's display helper API directly.

## Controls

- Press `MENU` to advance to another shuffled artwork image.
- Press the rotary knob to advance to another shuffled artwork image.
- Move the rotary control up or down to advance too.
- Press `EXIT` to rescan the SD card, useful after swapping card contents.

The art refreshes automatically every 30 minutes.

## Image Requirements

Each artwork file must be:

- BMP format
- uncompressed
- `400x300`
- 1-bit black and white

The included files already match those requirements.
