// The 12x8 LED matrix: login codes, the IP address at boot, and a flash on each IR send.
//
// Text is shown two characters per "page" in a 5x7 font, with a progress bar on the bottom row
// so you can tell which pair you're looking at:
//
//   ##### #####      first two digits of the code
//   ...
//   ##..........     page 1 of 4
#pragma once
#include "Arduino_LED_Matrix.h"

namespace display {

const uint8_t ROWS = 8, COLS = 12;

// 5x7 glyphs, one byte per row, bit 4 = leftmost column. 0-9, then '.'.
const uint8_t GLYPHS[11][7] = {
  {0b01110, 0b10001, 0b10011, 0b10101, 0b11001, 0b10001, 0b01110},  // 0
  {0b00100, 0b01100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110},  // 1
  {0b01110, 0b10001, 0b00001, 0b00010, 0b00100, 0b01000, 0b11111},  // 2
  {0b11111, 0b00010, 0b00100, 0b00010, 0b00001, 0b10001, 0b01110},  // 3
  {0b00010, 0b00110, 0b01010, 0b10010, 0b11111, 0b00010, 0b00010},  // 4
  {0b11111, 0b10000, 0b11110, 0b00001, 0b00001, 0b10001, 0b01110},  // 5
  {0b00110, 0b01000, 0b10000, 0b11110, 0b10001, 0b10001, 0b01110},  // 6
  {0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b01000, 0b01000},  // 7
  {0b01110, 0b10001, 0b10001, 0b01110, 0b10001, 0b10001, 0b01110},  // 8
  {0b01110, 0b10001, 0b10001, 0b01111, 0b00001, 0b00010, 0b01100},  // 9
  {0b00000, 0b00000, 0b00000, 0b00000, 0b00000, 0b01100, 0b01100},  // .
};

// Icons, 8 rows of 12 columns.
const char *const ICON_UP[ROWS] = {
  ".....##.....", "....####....", "...######...", "..########..",
  ".....##.....", ".....##.....", ".....##.....", "............"};
const char *const ICON_DOWN[ROWS] = {
  "............", ".....##.....", ".....##.....", ".....##.....",
  "..########..", "...######...", "....####....", ".....##....."};
const char *const ICON_MUTE[ROWS] = {
  "............", "...#....#...", "....#..#....", ".....##.....",
  ".....##.....", "....#..#....", "...#....#...", "............"};
const char *const ICON_DOT[ROWS] = {
  "............", "............", "............", ".....##.....",
  ".....##.....", "............", "............", "............"};

ArduinoLEDMatrix matrix;
uint8_t frame[ROWS][COLS];

char text[24];          // what's being paged through ("" = nothing)
bool textLoops = false; // the login code loops; the boot IP shows once
uint32_t pageMs = 1500;
uint8_t page = 0;
uint32_t pageAt = 0;
uint32_t flashUntil = 0;

void render() { matrix.renderBitmap(frame, ROWS, COLS); }

void drawGlyph(char c, uint8_t col) {
  int g = c == '.' ? 10 : (c >= '0' && c <= '9' ? c - '0' : -1);
  if (g < 0) return;
  for (uint8_t r = 0; r < 7; r++)
    for (uint8_t x = 0; x < 5; x++)
      frame[r][col + x] = (GLYPHS[g][r] >> (4 - x)) & 1;
}

uint8_t pageCount() { return (strlen(text) + 1) / 2; }

void drawPage() {
  memset(frame, 0, sizeof frame);
  size_t i = page * 2;
  drawGlyph(text[i], 0);
  if (text[i + 1]) drawGlyph(text[i + 1], 7);
  uint8_t n = pageCount();
  uint8_t from = page * COLS / n, to = (page + 1) * COLS / n;  // [from, to)
  if (to - from > 1) to--;  // leave a gap between segments
  for (uint8_t x = from; x < to; x++) frame[7][x] = 1;
  render();
}

void drawIcon(const char *const icon[ROWS]) {
  for (uint8_t r = 0; r < ROWS; r++)
    for (uint8_t c = 0; c < COLS; c++) frame[r][c] = icon[r][c] == '#';
  render();
}

void clear() {
  text[0] = 0;
  memset(frame, 0, sizeof frame);
  render();
}

void begin() {
  matrix.begin();
  clear();
}

// Page through `s` (digits and dots), two characters at a time.
void showText(const char *s, bool loops, uint32_t ms = 1500) {
  strncpy(text, s, sizeof text - 1);
  text[sizeof text - 1] = 0;
  textLoops = loops;
  pageMs = ms;
  page = 0;
  pageAt = millis();
  flashUntil = 0;
  drawPage();
}

// Show an icon briefly, then go back to whatever was showing.
void flash(const char *const icon[ROWS], uint32_t ms = 350) {
  drawIcon(icon);
  flashUntil = millis() + ms;
}

// Call from loop().
void tick() {
  uint32_t now = millis();
  if (flashUntil) {
    if ((int32_t)(now - flashUntil) < 0) return;
    flashUntil = 0;
    if (text[0]) drawPage(); else clear();
    pageAt = now;
    return;
  }
  if (!text[0] || now - pageAt < pageMs) return;
  pageAt = now;
  if (++page >= pageCount()) {
    if (!textLoops) { clear(); return; }
    page = 0;
  }
  drawPage();
}

}  // namespace display
