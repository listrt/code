// ============================================================
//  ESP32-S3 AI screen -- USB serial, no WiFi
//
//  ESP32-S3 --USB--> PC (serial_bridge.exe) --HTTPS--> DeepSeek
//           <-- answer on the TFT --
//
//  Wiring: CS=10 DC=8 RST=9 MOSI=13 SCLK=12 BL=-1  (ST7789 240x320)
//  Build : Mind+ upload mode, board ESP32S3 Dev Module,
//          USB CDC On Boot = Enabled
//  All strings are ASCII.
// ============================================================

#include <Arduino.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// ---------------- your questions ----------------
static const char* QUESTIONS[] = {
  "What is RAII? Answer in one sentence.",
  "Explain the TCP three-way handshake in one sentence.",
  "What does the C++ keyword static mean? Be brief.",
  /*"Give one tip for finding a memory leak in C++."*/"Write a long letter."
};
#define QUESTION_COUNT ((int)(sizeof(QUESTIONS) / sizeof(QUESTIONS[0])))

#define BTN_PIN 0          // BOOT button on most ESP32-S3 devkits

// ---------------- pins / panel ----------------
#define TFT_CS   10
#define TFT_DC    8
#define TFT_RST   9
#define TFT_MOSI 13
#define TFT_SCLK 12
#define TFT_BL   -1

#define TFT_W 240
#define TFT_H 320
#define TFT_OFFSET_X 0
#define TFT_OFFSET_Y 0

#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

// ============================================================
//  PART 1: GPIO + SOFTWARE SPI
// ============================================================
#define BIT(n) (1UL << (n))
#define GPIO_OUT_W1TS_REG ((volatile uint32_t *)0x60004008UL)
#define GPIO_OUT_W1TC_REG ((volatile uint32_t *)0x6000400CUL)
#define GPIO_ENABLE_W1TS  ((volatile uint32_t *)0x60004024UL)

static inline void gpio_fast_set(uint8_t pin)  { *GPIO_OUT_W1TS_REG = BIT(pin); }
static inline void gpio_fast_clr(uint8_t pin)  { *GPIO_OUT_W1TC_REG = BIT(pin); }
static inline void gpio_fast_output(uint8_t p) { *GPIO_ENABLE_W1TS  = BIT(p); }

static inline void sendByte_fast(uint8_t b) {
  uint8_t m = 0x80;
  do {
    if (b & m) gpio_fast_set(TFT_MOSI);
    else       gpio_fast_clr(TFT_MOSI);
    gpio_fast_clr(TFT_SCLK);
    gpio_fast_set(TFT_SCLK);
    m >>= 1;
  } while (m);
}

static void writeCmd(uint8_t cmd) {
  gpio_fast_clr(TFT_DC);
  gpio_fast_clr(TFT_CS);
  sendByte_fast(cmd);
  gpio_fast_set(TFT_CS);
}

static void writeData(uint8_t data) {
  gpio_fast_set(TFT_DC);
  gpio_fast_clr(TFT_CS);
  sendByte_fast(data);
  gpio_fast_set(TFT_CS);
}

static void setWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
  x0 += TFT_OFFSET_X; x1 += TFT_OFFSET_X;
  y0 += TFT_OFFSET_Y; y1 += TFT_OFFSET_Y;

  writeCmd(0x2A);
  writeData(x0 >> 8); writeData(x0 & 0xFF);
  writeData(x1 >> 8); writeData(x1 & 0xFF);

  writeCmd(0x2B);
  writeData(y0 >> 8); writeData(y0 & 0xFF);
  writeData(y1 >> 8); writeData(y1 & 0xFF);

  writeCmd(0x2C);
}

// ============================================================
//  PART 2: DRAWING
// ============================================================
static void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
  if (w <= 0 || h <= 0) return;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > TFT_W) w = TFT_W - x;
  if (y + h > TFT_H) h = TFT_H - y;
  if (w <= 0 || h <= 0) return;

  setWindow(x, y, x + w - 1, y + h - 1);
  gpio_fast_set(TFT_DC);
  gpio_fast_clr(TFT_CS);

  uint8_t ch = color >> 8;
  uint8_t cl = color & 0xFF;
  uint32_t n = (uint32_t)w * h;
  while (n--) {
    sendByte_fast(ch);
    sendByte_fast(cl);
  }
  gpio_fast_set(TFT_CS);
}

static void fillScreen(uint16_t color) { fillRect(0, 0, TFT_W, TFT_H, color); }

// ============================================================
//  PART 3: 5x7 ASCII FONT (0x20 - 0x7E)
// ============================================================
static const uint8_t font5x7[95][5] = {
  {0x00,0x00,0x00,0x00,0x00}, // ' '
  {0x00,0x00,0x5F,0x00,0x00}, // '!'
  {0x00,0x07,0x00,0x07,0x00}, // '"'
  {0x14,0x7F,0x14,0x7F,0x14}, // '#'
  {0x24,0x2A,0x7F,0x2A,0x12}, // '$'
  {0x23,0x13,0x08,0x64,0x62}, // '%'
  {0x36,0x49,0x55,0x22,0x50}, // '&'
  {0x00,0x05,0x03,0x00,0x00}, // '\''
  {0x00,0x1C,0x22,0x41,0x00}, // '('
  {0x00,0x41,0x22,0x1C,0x00}, // ')'
  {0x14,0x08,0x3E,0x08,0x14}, // '*'
  {0x08,0x08,0x3E,0x08,0x08}, // '+'
  {0x00,0x50,0x30,0x00,0x00}, // ','
  {0x08,0x08,0x08,0x08,0x08}, // '-'
  {0x00,0x60,0x60,0x00,0x00}, // '.'
  {0x20,0x10,0x08,0x04,0x02}, // '/'
  {0x3E,0x51,0x49,0x45,0x3E}, // '0'
  {0x00,0x42,0x7F,0x40,0x00}, // '1'
  {0x42,0x61,0x51,0x49,0x46}, // '2'
  {0x21,0x41,0x45,0x4B,0x31}, // '3'
  {0x18,0x14,0x12,0x7F,0x10}, // '4'
  {0x27,0x45,0x45,0x45,0x39}, // '5'
  {0x3C,0x4A,0x49,0x49,0x30}, // '6'
  {0x01,0x71,0x09,0x05,0x03}, // '7'
  {0x36,0x49,0x49,0x49,0x36}, // '8'
  {0x06,0x49,0x49,0x29,0x1E}, // '9'
  {0x00,0x36,0x36,0x00,0x00}, // ':'
  {0x00,0x56,0x36,0x00,0x00}, // ';'
  {0x08,0x14,0x22,0x41,0x00}, // '<'
  {0x14,0x14,0x14,0x14,0x14}, // '='
  {0x00,0x41,0x22,0x14,0x08}, // '>'
  {0x02,0x01,0x51,0x09,0x06}, // '?'
  {0x32,0x49,0x79,0x41,0x3E}, // '@'
  {0x7E,0x11,0x11,0x11,0x7E}, // 'A'
  {0x7F,0x49,0x49,0x49,0x36}, // 'B'
  {0x3E,0x41,0x41,0x41,0x22}, // 'C'
  {0x7F,0x41,0x41,0x22,0x1C}, // 'D'
  {0x7F,0x49,0x49,0x49,0x41}, // 'E'
  {0x7F,0x09,0x09,0x09,0x01}, // 'F'
  {0x3E,0x41,0x49,0x49,0x7A}, // 'G'
  {0x7F,0x08,0x08,0x08,0x7F}, // 'H'
  {0x00,0x41,0x7F,0x41,0x00}, // 'I'
  {0x20,0x40,0x41,0x3F,0x01}, // 'J'
  {0x7F,0x08,0x14,0x22,0x41}, // 'K'
  {0x7F,0x40,0x40,0x40,0x40}, // 'L'
  {0x7F,0x02,0x0C,0x02,0x7F}, // 'M'
  {0x7F,0x04,0x08,0x10,0x7F}, // 'N'
  {0x3E,0x41,0x41,0x41,0x3E}, // 'O'
  {0x7F,0x09,0x09,0x09,0x06}, // 'P'
  {0x3E,0x41,0x51,0x21,0x5E}, // 'Q'
  {0x7F,0x09,0x19,0x29,0x46}, // 'R'
  {0x46,0x49,0x49,0x49,0x31}, // 'S'
  {0x01,0x01,0x7F,0x01,0x01}, // 'T'
  {0x3F,0x40,0x40,0x40,0x3F}, // 'U'
  {0x1F,0x20,0x40,0x20,0x1F}, // 'V'
  {0x3F,0x40,0x38,0x40,0x3F}, // 'W'
  {0x63,0x14,0x08,0x14,0x63}, // 'X'
  {0x07,0x08,0x70,0x08,0x07}, // 'Y'
  {0x61,0x51,0x49,0x45,0x43}, // 'Z'
  {0x00,0x7F,0x41,0x41,0x00}, // '['
  {0x02,0x04,0x08,0x10,0x20}, // '\'
  {0x00,0x41,0x41,0x7F,0x00}, // ']'
  {0x04,0x02,0x01,0x02,0x04}, // '^'
  {0x40,0x40,0x40,0x40,0x40}, // '_'
  {0x00,0x01,0x02,0x04,0x00}, // '`'
  {0x20,0x54,0x54,0x54,0x78}, // 'a'
  {0x7F,0x48,0x44,0x44,0x38}, // 'b'
  {0x38,0x44,0x44,0x44,0x20}, // 'c'
  {0x38,0x44,0x44,0x48,0x7F}, // 'd'
  {0x38,0x54,0x54,0x54,0x18}, // 'e'
  {0x08,0x7E,0x09,0x01,0x02}, // 'f'
  {0x0C,0x52,0x52,0x52,0x3E}, // 'g'
  {0x7F,0x08,0x04,0x04,0x78}, // 'h'
  {0x00,0x44,0x7D,0x40,0x00}, // 'i'
  {0x20,0x40,0x44,0x3D,0x00}, // 'j'
  {0x7F,0x10,0x28,0x44,0x00}, // 'k'
  {0x00,0x41,0x7F,0x40,0x00}, // 'l'
  {0x7C,0x04,0x18,0x04,0x78}, // 'm'
  {0x7C,0x08,0x04,0x04,0x78}, // 'n'
  {0x38,0x44,0x44,0x44,0x38}, // 'o'
  {0x7C,0x14,0x14,0x14,0x08}, // 'p'
  {0x08,0x14,0x14,0x18,0x7C}, // 'q'
  {0x7C,0x08,0x04,0x04,0x08}, // 'r'
  {0x48,0x54,0x54,0x54,0x20}, // 's'
  {0x04,0x3F,0x44,0x40,0x20}, // 't'
  {0x3C,0x40,0x40,0x20,0x7C}, // 'u'
  {0x1C,0x20,0x40,0x20,0x1C}, // 'v'
  {0x3C,0x40,0x30,0x40,0x3C}, // 'w'
  {0x44,0x28,0x10,0x28,0x44}, // 'x'
  {0x0C,0x50,0x50,0x50,0x3C}, // 'y'
  {0x44,0x64,0x54,0x4C,0x44}, // 'z'
  {0x00,0x08,0x36,0x41,0x00}, // '{'
  {0x00,0x00,0x7F,0x00,0x00}, // '|'
  {0x00,0x41,0x36,0x08,0x00}, // '}'
  {0x08,0x04,0x08,0x10,0x08}, // '~'
};

#define GLYPH_W 5
#define ADV_W   6
#define LINE_H  8

// ============================================================
//  PART 4: TEXT
// ============================================================
static void drawChar(int16_t x, int16_t y, char ch, uint16_t fg, uint16_t bg, uint8_t size) {
  if (size == 0) size = 1;
  if (ch < 0x20 || ch > 0x7E) ch = '?';

  const uint8_t *g = font5x7[ch - 0x20];
  int16_t w = ADV_W * size;
  int16_t h = LINE_H * size;
  if (x < 0 || y < 0 || x + w > TFT_W || y + h > TFT_H) return;

  setWindow(x, y, x + w - 1, y + h - 1);
  gpio_fast_set(TFT_DC);
  gpio_fast_clr(TFT_CS);

  uint8_t fh = fg >> 8, fl = fg & 0xFF;
  uint8_t bh = bg >> 8, bl = bg & 0xFF;

  if (size == 1) {
    for (int16_t r = 0; r < LINE_H; r++) {
      for (int16_t c = 0; c < ADV_W; c++) {
        bool on = (c < GLYPH_W) && ((g[c] >> r) & 1);
        sendByte_fast(on ? fh : bh);
        sendByte_fast(on ? fl : bl);
      }
    }
  } else {
    for (int16_t r = 0; r < h; r++) {
      int16_t sr = r / size;
      for (int16_t c = 0; c < w; c++) {
        int16_t sc = c / size;
        bool on = (sc < GLYPH_W) && ((g[sc] >> sr) & 1);
        sendByte_fast(on ? fh : bh);
        sendByte_fast(on ? fl : bl);
      }
    }
  }
  gpio_fast_set(TFT_CS);
}

static void drawText(int16_t x, int16_t y, const char *s, uint16_t fg, uint16_t bg, uint8_t size) {
  if (size == 0) size = 1;
  int16_t cx = x;
  while (*s) {
    char c = *s++;
    if (c == '\r') continue;
    if (c == '\n') { cx = x; y += LINE_H * size; continue; }

    if ((uint8_t)c >= 0x80) {
      while (((uint8_t)*s & 0xC0) == 0x80) s++;
      c = '?';
    }
    if (cx + ADV_W * size > TFT_W) { cx = x; y += LINE_H * size; }
    if (y + LINE_H * size > TFT_H) break;

    drawChar(cx, y, c, fg, bg, size);
    cx += ADV_W * size;
  }
}

static int16_t textWidth(const char *s, uint8_t size) {
  if (size == 0) size = 1;
  int16_t maxw = 0, cur = 0;
  while (*s) {
    char c = *s++;
    if (c == '\n') { if (cur > maxw) maxw = cur; cur = 0; continue; }
    if ((uint8_t)c >= 0x80) { while (((uint8_t)*s & 0xC0) == 0x80) s++; }
    cur += ADV_W * size;
  }
  return cur > maxw ? cur : maxw;
}

// ============================================================
//  PART 5: TFT INIT
// ============================================================
static void tft_init() {
  gpio_fast_output(TFT_CS);
  gpio_fast_output(TFT_DC);
  gpio_fast_output(TFT_RST);
  gpio_fast_output(TFT_MOSI);
  gpio_fast_output(TFT_SCLK);

  if (TFT_BL >= 0) {
    gpio_fast_output(TFT_BL);
    gpio_fast_set(TFT_BL);
  }

  gpio_fast_set(TFT_RST);
  delay(10);
  gpio_fast_clr(TFT_RST);
  delay(10);
  gpio_fast_set(TFT_RST);
  delay(120);

  writeCmd(0x01); delay(120);
  writeCmd(0x11); delay(120);
  writeCmd(0x3A); writeData(0x55);
  writeCmd(0x36); writeData(0x48);   // try 0x08 / 0x88 / 0xC8 if mirrored
  writeCmd(0x29); delay(20);
}

// ============================================================
//  PART 6: LAYOUT / COLORS / CHROME
// ============================================================
#define HDR_H    16
#define Q_Y      22
#define Q_COLS   36
#define DIV_Y    48
#define ANS_X    3
#define ANS_Y    52
#define ANS_COLS 39
#define ANS_ROWS 32
#define FOOT_Y   311

static const uint16_t C_BG     = 0x0000;
static const uint16_t C_WHITE  = 0xFFFF;
static const uint16_t C_HDR    = RGB565(0, 70, 140);
static const uint16_t C_GRAY   = RGB565(150, 150, 150);
static const uint16_t C_DIM    = RGB565(70, 70, 70);
static const uint16_t C_CYAN   = RGB565(0, 200, 220);
static const uint16_t C_GREEN  = RGB565(0, 220, 80);
static const uint16_t C_YELLOW = RGB565(255, 210, 0);
static const uint16_t C_RED    = RGB565(255, 60, 60);

static void uiHeader(const char *right) {
  fillRect(0, 0, TFT_W, HDR_H, C_HDR);
  drawText(6, 4, "DeepSeek", C_WHITE, C_HDR, 1);
  if (right && *right) {
    int16_t w = textWidth(right, 1);
    if (w > 150) w = 150;
    drawText(TFT_W - 6 - w, 4, right, C_WHITE, C_HDR, 1);
  }
}

static void uiStatus(const char *s, uint16_t color) {
  fillRect(0, FOOT_Y - 2, TFT_W, 10, C_BG);
  drawText(3, FOOT_Y, s, color, C_BG, 1);
}

// ============================================================
//  PART 7: WORD WRAP
// ============================================================
static int wrapLine(const char *s, int start, int len, int cols, char *out) {
  int i = start;
  while (i < len && s[i] == ' ') i++;
  if (i >= len) { out[0] = 0; return len; }
  if (s[i] == '\n') { out[0] = 0; return i + 1; }

  int end = i, lastSpace = -1;
  while (end < len && s[end] != '\n' && (end - i) < cols) {
    if (s[end] == ' ') lastSpace = end;
    end++;
  }

  int cut;
  if (end >= len || s[end] == '\n') cut = end;
  else if (lastSpace > i)           cut = lastSpace;
  else                              cut = end;
  if (cut <= i) cut = i + 1;

  int n = cut - i;
  if (n > cols) n = cols;
  memcpy(out, s + i, (size_t)n);
  out[n] = 0;
  while (n > 0 && out[n - 1] == ' ') out[--n] = 0;

  int next = cut;
  while (next < len && s[next] == ' ') next++;
  if (next < len && s[next] == '\n') next++;
  return next;
}

static void drawWrappedText(int16_t x, int16_t y, const char *s, int cols,
                            int maxLines, uint16_t fg, uint16_t bg, bool ellipsis) {
  int len = (int)strlen(s);
  int pos = 0;
  char line[80];
  for (int li = 0; li < maxLines && pos < len; ++li) {
    pos = wrapLine(s, pos, len, cols, line);
    if (ellipsis && li == maxLines - 1 && pos < len) {
      int n = (int)strlen(line);
      if (n > cols - 3) n = cols - 3;
      if (n < 0) n = 0;
      line[n] = '.'; line[n + 1] = '.'; line[n + 2] = 0;
    }
    drawText(x, y + li * LINE_H, line, fg, bg, 1);
  }
}

static void uiQuestion(const char *q) {
  fillRect(0, HDR_H, TFT_W, DIV_Y - HDR_H - 1, C_BG);
  drawText(3, Q_Y, "Q:", C_CYAN, C_BG, 1);
  drawWrappedText(21, Q_Y, q, Q_COLS, 3, C_GRAY, C_BG, true);
  fillRect(0, DIV_Y, TFT_W, 1, C_DIM);
}

// ============================================================
//  PART 8: ANSWER BUFFER
// ============================================================
static char ansLines[40][ANS_COLS + 2];
static int  ansCount  = 0;
static char curLine[ANS_COLS + 2];
static int  curLen    = 0;
static bool lastBlank = false;

static void ansRedraw() {
  fillRect(0, ANS_Y, TFT_W, ANS_ROWS * LINE_H, C_BG);
  int first = (ansCount > ANS_ROWS) ? ansCount - ANS_ROWS : 0;
  for (int i = 0; i < ansCount - first; ++i)
    drawText(ANS_X, ANS_Y + i * LINE_H, ansLines[first + i], C_WHITE, C_BG, 1);
}

static void ansReset() {
  fillRect(0, ANS_Y, TFT_W, ANS_ROWS * LINE_H, C_BG);
  ansCount = 0;
  curLen = 0;
  curLine[0] = 0;
  lastBlank = false;
}

static void ansFlush() {
  while (curLen > 0 && curLine[curLen - 1] == ' ') curLine[--curLen] = 0;

  if (curLen == 0) {
    if (ansCount == 0 || lastBlank) { curLine[0] = 0; return; }
    lastBlank = true;
  } else {
    lastBlank = false;
  }

  if (ansCount >= 40) {
    for (int i = 1; i < 40; ++i)
      memcpy(ansLines[i - 1], ansLines[i], ANS_COLS + 2);
    ansCount = 39;
  }
  memcpy(ansLines[ansCount], curLine, (size_t)curLen + 1);
  ansCount++;

  if (ansCount <= ANS_ROWS)
    drawText(ANS_X, ANS_Y + (ansCount - 1) * LINE_H, ansLines[ansCount - 1], C_WHITE, C_BG, 1);
  else
    ansRedraw();

  curLen = 0;
  curLine[0] = 0;
}

static void ansFeed(char c) {
  if (c == '\r') return;
  if (c == '\n') { ansFlush(); return; }

  if ((uint8_t)c < 0x20) c = ' ';
  if ((uint8_t)c >= 0x80) c = '?';

  if (curLen >= ANS_COLS) {
    int sp = -1;
    for (int i = curLen - 1; i >= 0; --i)
      if (curLine[i] == ' ') { sp = i; break; }

    if (sp > 4) {
      char rest[ANS_COLS + 2];
      int rn = curLen - sp - 1;
      if (rn < 0) rn = 0;
      if (rn > ANS_COLS) rn = ANS_COLS;
      memcpy(rest, curLine + sp + 1, (size_t)rn);
      rest[rn] = 0;
      curLine[sp] = 0;
      curLen = sp;
      ansFlush();
      memcpy(curLine, rest, (size_t)rn);
      curLine[rn] = 0;
      curLen = rn;
    } else {
      ansFlush();
    }
  }

  if (curLen < ANS_COLS) {
    curLine[curLen++] = c;
    curLine[curLen] = 0;
  }
}

// ============================================================
//  PART 9: SERIAL PROTOCOL
// ============================================================
static char     g_payload[700];
static int      g_qIndex  = 0;
static bool     g_linked  = false;
static uint32_t g_lastHello = 0;
static uint32_t g_reqStart  = 0;

static int readLine(char *out, int cap) {
  static char buf[80];
  static int len = 0;

  uint32_t start = millis();
  while (millis() - start < 100) {
    while (Serial.available()) {
      int v = Serial.read();
      if (v < 0) break;
      char c = (char)v;
      if (c == '\r') continue;
      if (c == '\n') {
        buf[len] = 0;
        int n = len;
        len = 0;
        if (out && cap > 0) {
          strncpy(out, buf, (size_t)cap - 1);
          out[cap - 1] = 0;
        }
        return n;
      }
      if (len < (int)sizeof buf - 1) buf[len++] = c;
      else len = 0;
    }
    delay(1);
  }
  return -1;
}

static bool readPayload(char *dst, int n) {
  int got = 0;
  uint32_t start = millis();
  while (got < n && millis() - start < 5000) {
    while (got < n && Serial.available()) {
      int v = Serial.read();
      if (v < 0) break;
      dst[got++] = (char)v;
    }
    if (got < n) delay(2);
  }
  dst[got] = 0;
  return got == n;
}

static void waitAnswer() {
  char line[40];
  uint32_t deadline = millis() + 80000UL;
  uint32_t lastUi = millis();

  while ((int32_t)(deadline - millis()) > 0) {
    int n = readLine(line, sizeof line);
    if (n > 0) {
      if (line[0] == 'A' && line[1] == ' ') {
        int len = atoi(line + 2);
        if (len < 0) len = 0;
        if (len > (int)sizeof g_payload - 1) len = (int)sizeof g_payload - 1;
        if (!readPayload(g_payload, len)) { uiStatus("short answer", C_RED); return; }
        for (int i = 0; i < len; ++i) ansFeed(g_payload[i]);
        ansFlush();
        uiStatus("done - BOOT for next", C_GREEN);
        return;
      }
      if (line[0] == 'E' && line[1] == ' ') {
        int len = atoi(line + 2);
        if (len < 0) len = 0;
        if (len > (int)sizeof g_payload - 1) len = (int)sizeof g_payload - 1;
        readPayload(g_payload, len);
        fillRect(0, ANS_Y, TFT_W, ANS_ROWS * LINE_H, C_BG);
        drawText(ANS_X, ANS_Y, "Error", C_RED, C_BG, 1);
        drawWrappedText(ANS_X, ANS_Y + LINE_H + 2, g_payload, ANS_COLS, 8, C_GRAY, C_BG, false);
        uiStatus("pc error", C_RED);
        return;
      }
    }

    if (millis() - lastUi > 500) {
      lastUi = millis();
      char b[28];
      snprintf(b, sizeof b, "waiting %lus", (unsigned long)((millis() - g_reqStart) / 1000));
      uiStatus(b, C_YELLOW);
    }
  }

  uiStatus("no answer (timeout)", C_RED);
  g_linked = false;
}

static void sendQuestion() {
  const char *q = QUESTIONS[g_qIndex];
  g_qIndex = (g_qIndex + 1) % QUESTION_COUNT;

  uiQuestion(q);
  ansReset();
  uiStatus("sending...", C_YELLOW);
  g_reqStart = millis();

  char head[24];
  int hn = snprintf(head, sizeof head, "Q %d\n", (int)strlen(q));
  Serial.write((const uint8_t *)head, (size_t)hn);
  Serial.write((const uint8_t *)q, strlen(q));

  waitAnswer();
}

static bool handshake(uint32_t timeoutMs) {
  char line[32];
  uint32_t start = millis();

  while ((int32_t)(millis() - start) < (int32_t)timeoutMs) {
    if (millis() - g_lastHello > 1000) {
      g_lastHello = millis();
      Serial.println("HELLO");
      uiStatus("waiting for PC...", C_YELLOW);
    }
    int n = readLine(line, sizeof line);
    if (n > 0 && strcmp(line, "READY") == 0) return true;
  }
  return false;
}

// ============================================================
//  PART 10: SETUP / LOOP
// ============================================================
void setup() {
  Serial.begin(115200);
  delay(300);
  pinMode(BTN_PIN, INPUT_PULLUP);

  tft_init();
  fillScreen(C_BG);

  uiHeader("PC --");
  drawText(6, 30, "ESP32-S3 AI screen", C_WHITE, C_BG, 1);
  drawText(6, 46, "USB serial - no WiFi", C_GRAY, C_BG, 1);
  drawText(6, 74, "1. run serial_bridge.exe", C_GRAY, C_BG, 1);
  drawText(6, 90, "2. choose the COM port", C_GRAY, C_BG, 1);
  drawText(6, 106, "3. press BOOT to ask", C_GRAY, C_BG, 1);
  uiStatus("waiting for PC...", C_YELLOW);

  if (handshake(30000)) {
    g_linked = true;
    uiHeader("PC ok");
    uiStatus("linked - press BOOT", C_GREEN);
    delay(600);
    sendQuestion();
  } else {
    uiStatus("PC not found, retrying", C_RED);
  }
}

void loop() {
  if (!g_linked) {
    if (handshake(3000)) {
      g_linked = true;
      uiHeader("PC ok");
      uiStatus("linked - press BOOT", C_GREEN);
    }
    delay(10);
    return;
  }

  static int lastBtn = HIGH;
  int btn = digitalRead(BTN_PIN);
  if (lastBtn == HIGH && btn == LOW) {
    delay(40);
    if (digitalRead(BTN_PIN) == LOW) sendQuestion();
  }
  lastBtn = btn;
  delay(10);
}
