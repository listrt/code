// ============================================================
//  ESP32-S3 + SPI TFT (ST7789 240x320) 软件 SPI 驱动 + ASCII 文字输出
//  编译环境：Mind+ 上传模式（手动编辑）
//  接线：CS=10  DC=8  RST=9  MOSI=13  SCLK=12  BL=(见下方宏)
// ============================================================

#include <Arduino.h>
#include <stdarg.h>
#include <stdio.h>

// ---------------- 引脚 ----------------
#define TFT_CS   10
#define TFT_DC    8
#define TFT_RST   9
#define TFT_MOSI 13
#define TFT_SCLK 12
#define TFT_BL   -1        // 有背光脚就改成实际 GPIO（例如 7），没有保持 -1

// ---------------- 屏幕参数 ----------------
#define TFT_W 240
#define TFT_H 320
#define TFT_OFFSET_X 0     // 240x240 的屏通常 Y 偏移 80
#define TFT_OFFSET_Y 0

// ============================================================
//  一、底层：GPIO 直写 + 软件 SPI
// ============================================================

#define BIT(n) (1UL << (n))

#define GPIO_OUT_W1TS_REG  (*(volatile uint32_t *)0x60004008UL)
#define GPIO_OUT_W1TC_REG  (*(volatile uint32_t *)0x6000400CUL)
#define GPIO_ENABLE_W1TS   (*(volatile uint32_t *)0x60004024UL)

static inline void gpio_fast_set(uint8_t pin)  { GPIO_OUT_W1TS_REG = BIT(pin); }
static inline void gpio_fast_clr(uint8_t pin)  { GPIO_OUT_W1TC_REG = BIT(pin); }
static inline void gpio_fast_output(uint8_t p) { GPIO_ENABLE_W1TS  = BIT(p); }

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

void writeCmd(uint8_t cmd) {
  gpio_fast_clr(TFT_DC);
  gpio_fast_clr(TFT_CS);
  sendByte_fast(cmd);
  gpio_fast_set(TFT_CS);
}

void writeData(uint8_t data) {
  gpio_fast_set(TFT_DC);
  gpio_fast_clr(TFT_CS);
  sendByte_fast(data);
  gpio_fast_set(TFT_CS);
}

void setWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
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

void tft_clear(uint16_t color) {
  setWindow(0, 0, TFT_W - 1, TFT_H - 1);
  gpio_fast_set(TFT_DC);
  gpio_fast_clr(TFT_CS);

  uint8_t ch = color >> 8;
  uint8_t cl = color & 0xFF;
  uint32_t total = (uint32_t)TFT_W * TFT_H;

  while (total--) {
    sendByte_fast(ch);
    sendByte_fast(cl);
  }

  gpio_fast_set(TFT_CS);
}

// ============================================================
//  二、绘图层
// ============================================================

#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

void drawPixel(int16_t x, int16_t y, uint16_t color) {
  if (x < 0 || y < 0 || x >= TFT_W || y >= TFT_H) return;
  setWindow(x, y, x, y);
  gpio_fast_set(TFT_DC);
  gpio_fast_clr(TFT_CS);
  sendByte_fast(color >> 8);
  sendByte_fast(color & 0xFF);
  gpio_fast_set(TFT_CS);
}

void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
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

void fillScreen(uint16_t color) { fillRect(0, 0, TFT_W, TFT_H, color); }

void drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
  if (w <= 0 || h <= 0) return;
  fillRect(x, y, w, 1, color);
  fillRect(x, y + h - 1, w, 1, color);
  fillRect(x, y, 1, h, color);
  fillRect(x + w - 1, y, 1, h, color);
}

void drawHLine(int16_t x, int16_t y, int16_t w, uint16_t color) { fillRect(x, y, w, 1, color); }
void drawVLine(int16_t x, int16_t y, int16_t h, uint16_t color) { fillRect(x, y, 1, h, color); }

// ============================================================
//  三、5x7 ASCII 字库（0x20 ~ 0x7E，共 95 个字符）
//  每个字符 5 列 × 7 行，列优先，bit0 = 最上面一行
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
#define ADV_W   6    // 5 列 + 1 列字距
#define LINE_H  8    // 7 行 + 1 行行距

// ============================================================
//  四、文字输出
// ============================================================

void drawChar(int16_t x, int16_t y, char ch, uint16_t fg, uint16_t bg, uint8_t size) {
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

// 输出字符串：支持 \n 换行、自动折行；非 ASCII 的 UTF-8 字符显示为 '?'
void drawText(int16_t x, int16_t y, const char *s, uint16_t fg, uint16_t bg, uint8_t size) {
  if (size == 0) size = 1;
  int16_t cx = x;
  while (*s) {
    char c = *s++;
    if (c == '\r') continue;
    if (c == '\n') { cx = x; y += LINE_H * size; continue; }

    if ((uint8_t)c >= 0x80) {                        // 跳过整个 UTF-8 序列
      while (((uint8_t)*s & 0xC0) == 0x80) s++;
      c = '?';
    }

    if (cx + ADV_W * size > TFT_W) {                 // 自动折行
      cx = x;
      y += LINE_H * size;
    }
    if (y + LINE_H * size > TFT_H) break;

    drawChar(cx, y, c, fg, bg, size);
    cx += ADV_W * size;
  }
}

// 带格式化输出，方便打印变量
void drawTextf(int16_t x, int16_t y, uint16_t fg, uint16_t bg, uint8_t size,
               const char *fmt, ...) {
  char buf[80];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  drawText(x, y, buf, fg, bg, size);
}

// 字符串像素宽度（居中/右对齐用）
int16_t textWidth(const char *s, uint8_t size) {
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
//  五、初始化 + 示例
// ============================================================

void tft_init() {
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

  writeCmd(0x01); delay(120);   // 软件复位
  writeCmd(0x11); delay(120);   // 退出睡眠
  writeCmd(0x3A); writeData(0x55);   // 16bit 色
  writeCmd(0x36); writeData(0x48);   // 方向；镜像就换 0x08 / 0x88
  writeCmd(0x29); delay(20);    // 开显示
}

void drawSplash() {
  const uint16_t BG    = 0x0000;
  const uint16_t WHITE = 0xFFFF;
  const uint16_t BAR   = RGB565(0, 90, 180);
  const uint16_t GREEN = 0x07E0;
  const uint16_t GRAY  = 0x7BEF;

  fillScreen(BG);

  // 标题条
  fillRect(0, 0, TFT_W, 26, BAR);
  drawText(8, 9, "ESP32-S3 + TFT SPI", WHITE, BAR, 1);

  // 大字号
  drawText(8, 44, "Hello,", WHITE, BG, 2);
  drawText(8, 64, "World!", 0xFFE0, BG, 2);

  // 字符集示例
  drawText(8, 96, "ASCII 0x20-0x7E", GREEN, BG, 1);
  drawText(8, 112, "0123456789", WHITE, BG, 2);
  drawText(8, 136, "ABC abc !?@#$%", WHITE, BG, 1);
  drawText(8, 152, "()[]{}+-*/=<>|~^_", WHITE, BG, 1);
  drawText(8, 168, "\"quoted\" and 'single'", WHITE, BG, 1);

  // 自动折行演示
  drawText(8, 192, "long line wraps automatically, keep typing until it breaks", GRAY, BG, 1);

  // 进度条外框
  drawRect(8, 232, 224, 14, WHITE);
  drawText(8, 214, "progress:", WHITE, BG, 1);

  // 页脚
  drawText(8, 268, "drawText / drawTextf / fillRect", GRAY, BG, 1);
  drawRect(0, 0, TFT_W, TFT_H, WHITE);
}

void setup() {
  Serial.begin(115200);

  tft_init();

  // 上电自检：三原色
  tft_clear(0xF800); delay(200);
  tft_clear(0x07E0); delay(200);
  tft_clear(0x001F); delay(200);

  drawSplash();

  Serial.println("TFT ready");
}

void loop() {
  static uint32_t last = 0;
  if (millis() - last < 200) return;
  last = millis();

  // 动态数字：固定宽度保证右对齐不抖动
  drawTextf(8, 248, 0xFFE0, 0x0000, 2, "%5lu s", millis() / 1000);

  // 动态进度条（内宽 222）
  static int16_t lastW = -1;
  int16_t w = (int16_t)((millis() / 60) % 223);
  if (w != lastW) {
    if (w > lastW) fillRect(9, 233, w, 12, 0x07E0);
    else           fillRect(9, 233, lastW, 12, 0x0000);
    lastW = w;
  }
}
