#include "tft_ui.h"

#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <SPI.h>
#include <XPT2046_Touchscreen.h>
#include <cstring>
#include <math.h>

#include "assets/splash_poolman.h"
#include "claim_qr.h"
#include "config.h"
#include "poolman_runtime.h"
#include "hw_cal.h"
#include "pins.h"
#include "pool_state.h"
#include "rtc_clock.h"
#include "wifi_manager.h"

#include "driver/gpio.h"
#include "ricmoo/qrcode.h"
#include "poolman_sync.h"

namespace lynx {
namespace tft_ui {
namespace {

// Landscape 320×240.
constexpr int16_t kW = 320;
constexpr int16_t kH = 240;

// Colors (RGB565)
constexpr uint16_t COL_BG = 0x0841;       // near-black blue
constexpr uint16_t COL_PANEL = 0x1082;    // dark panel
constexpr uint16_t COL_TEXT = 0xEF5D;     // off-white
constexpr uint16_t COL_MUTED = 0x8410;    // gray
constexpr uint16_t COL_ACCENT = 0x05BF;   // cyan-teal
constexpr uint16_t COL_OK = 0x07E0;       // green
constexpr uint16_t COL_WARN = 0xFE60;     // amber
constexpr uint16_t COL_OFF = 0x4208;      // dark gray button
constexpr uint16_t COL_ON = 0x056A;       // teal button selected
constexpr uint16_t COL_AUTO = 0x3A0F;     // indigo selected
constexpr uint16_t COL_BTN = 0x2124;      // idle button

// Fallback raw→screen map until per-device calibration is stored (pre-cal only).
constexpr int16_t TOUCH_X_MIN = 200;
constexpr int16_t TOUCH_X_MAX = 3800;
constexpr int16_t TOUCH_Y_MIN = 240;
constexpr int16_t TOUCH_Y_MAX = 3800;

constexpr uint32_t kSplashMs = 4000;
constexpr uint8_t kCalTargetSize = 15;

// Hardware SPI bus (pins set in begin via SPI.begin).
Adafruit_ILI9341 g_tft(&SPI, LYNX_TFT_DC, LYNX_TFT_CS, LYNX_TFT_RST);
XPT2046_Touchscreen g_ts(LYNX_TOUCH_CS);

bool g_ready = false;
uint32_t g_lastDrawMs = 0;
uint32_t g_lastTouchMs = 0;
bool g_touchDown = false;
bool g_showingQr = false;

// TFT_eSPI-compatible touch calibration (see Touch_calibrate.ino / setTouch).
uint16_t g_calX0 = 1;
uint16_t g_calX1 = 1;
uint16_t g_calY0 = 1;
uint16_t g_calY1 = 1;
bool g_calRotate = false;
bool g_calInvertX = false;
bool g_calInvertY = false;
bool g_calValid = false;

// Cached UI fingerprint — redraw only when something visible changes.
struct UiFinger {
  uint8_t pumpMode;
  bool pumpRunning;
  uint8_t solarMode;
  bool solarRunning;
  bool lightOn;
  uint8_t lightLevel;
  bool online;
  bool tempPoolValid;
  bool tempSolarValid;
  bool tempRoofValid;
  bool tempAmbientValid;
  int16_t tempPoolX10;
  int16_t tempSolarX10;
  int16_t tempRoofX10;
  int16_t tempAmbientX10;
  char clockHm[6];
  char name[20];
  char location[20];
};

UiFinger g_lastFinger{};
bool g_haveFinger = false;

int16_t tempX10(bool valid, float c) {
  lynx::sync::AppLock _poolmanLock;
  if (!valid) {
    return INT16_MIN;
  }
  return (int16_t)lroundf(c * 10.0f);
}

UiFinger captureFinger(const pool::Snapshot& s) {
  lynx::sync::AppLock _poolmanLock;
  UiFinger f{};
  f.pumpMode = (uint8_t)s.pumpMode;
  f.pumpRunning = s.pumpRunning;
  f.solarMode = (uint8_t)s.solarMode;
  f.solarRunning = s.solarRunning;
  f.lightOn = s.lightOn;
  f.lightLevel = s.lightLevel;
  f.online = wifi::isConnected();
  f.tempPoolValid = s.tempPoolValid;
  f.tempSolarValid = s.tempSolarValid;
  f.tempRoofValid = s.tempRoofValid;
  f.tempAmbientValid = s.tempAmbientValid;
  f.tempPoolX10 = tempX10(s.tempPoolValid, s.tempPoolC);
  f.tempSolarX10 = tempX10(s.tempSolarValid, s.tempSolarC);
  f.tempRoofX10 = tempX10(s.tempRoofValid, s.tempRoofC);
  f.tempAmbientX10 = tempX10(s.tempAmbientValid, s.tempAmbientC);
  strncpy(f.clockHm, "--:--", sizeof(f.clockHm));
  f.clockHm[sizeof(f.clockHm) - 1] = '\0';
  rtc_clock::formatHm(f.clockHm, sizeof(f.clockHm));
  strncpy(f.name, s.name.c_str(), sizeof(f.name) - 1);
  strncpy(f.location, s.location.c_str(), sizeof(f.location) - 1);
  return f;
}

bool fingerEqual(const UiFinger& a, const UiFinger& b) {
  lynx::sync::AppLock _poolmanLock;
  return memcmp(&a, &b, sizeof(UiFinger)) == 0;
}

struct Btn {
  int16_t x, y, w, h;
  const char* label;
};

// Pump Off/On/Auto
Btn g_pumpBtns[3] = {
    {56, 52, 70, 28, "Off"},
    {132, 52, 70, 28, "On"},
    {208, 52, 70, 28, "Auto"},
};
// Solar Off/On/Auto
Btn g_solarBtns[3] = {
    {56, 90, 70, 28, "Off"},
    {132, 90, 70, 28, "On"},
    {208, 90, 70, 28, "Auto"},
};
// Light Off/On + level − / +
Btn g_lightOff = {56, 128, 70, 28, "Off"};
Btn g_lightOn = {132, 128, 70, 28, "On"};
Btn g_levelMinus = {208, 128, 34, 28, "-"};
Btn g_levelPlus = {280, 128, 34, 28, "+"};
// Claim QR — bottom-right corner (over temps panel).
Btn g_qrBtn = {288, 208, 28, 28, "QR"};

int16_t mapTouch(int16_t v, int16_t inMin, int16_t inMax, int16_t outMax) {
  lynx::sync::AppLock _poolmanLock;
  if (v < inMin) {
    v = inMin;
  }
  if (v > inMax) {
    v = inMax;
  }
  return (int16_t)(((int32_t)(v - inMin) * outMax) / (inMax - inMin));
}

void applyTouchCal(const hw_cal::TouchCal& cal) {
  lynx::sync::AppLock _poolmanLock;
  g_calX0 = cal.data[0] ? cal.data[0] : 1;
  g_calX1 = cal.data[1] ? cal.data[1] : 1;
  g_calY0 = cal.data[2] ? cal.data[2] : 1;
  g_calY1 = cal.data[3] ? cal.data[3] : 1;
  g_calRotate = (cal.data[4] & 0x01) != 0;
  g_calInvertX = (cal.data[4] & 0x02) != 0;
  g_calInvertY = (cal.data[4] & 0x04) != 0;
  g_calValid = cal.valid;
}

void convertRawXY(uint16_t& x, uint16_t& y) {
  lynx::sync::AppLock _poolmanLock;
  // Mirrors TFT_eSPI::convertRawXY for calData[5] from calibrateTouch / setTouch.
  const uint16_t xTmp = x;
  const uint16_t yTmp = y;
  uint16_t xx;
  uint16_t yy;
  if (!g_calRotate) {
    xx = (uint16_t)(((int32_t)(xTmp - g_calX0) * kW) / g_calX1);
    yy = (uint16_t)(((int32_t)(yTmp - g_calY0) * kH) / g_calY1);
  } else {
    xx = (uint16_t)(((int32_t)(yTmp - g_calX0) * kW) / g_calX1);
    yy = (uint16_t)(((int32_t)(xTmp - g_calY0) * kH) / g_calY1);
  }
  if (g_calInvertX) {
    xx = (uint16_t)(kW - xx);
  }
  if (g_calInvertY) {
    yy = (uint16_t)(kH - yy);
  }
  x = xx;
  y = yy;
}

bool readRawTouch(uint16_t& rx, uint16_t& ry) {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ts.touched()) {
    return false;
  }
  const TS_Point p = g_ts.getPoint();
  if (p.z < 200) {
    return false;
  }
  rx = (uint16_t)p.x;
  ry = (uint16_t)p.y;
  return true;
}

bool readTouch(int16_t& sx, int16_t& sy) {
  lynx::sync::AppLock _poolmanLock;
  uint16_t rx = 0;
  uint16_t ry = 0;
  if (!readRawTouch(rx, ry)) {
    return false;
  }
  if (g_calValid) {
    convertRawXY(rx, ry);
    if (rx >= (uint16_t)kW || ry >= (uint16_t)kH) {
      return false;
    }
    sx = (int16_t)rx;
    sy = (int16_t)ry;
    return true;
  }
  // Pre-calibration fallback (pre-CW90 map — calibration is the real fix).
  sx = mapTouch((int16_t)ry, TOUCH_Y_MIN, TOUCH_Y_MAX, kW - 1);
  sy = mapTouch((int16_t)rx, TOUCH_X_MIN, TOUCH_X_MAX, kH - 1);
  sy = (int16_t)((kH - 1) - sy);
  return true;
}

bool waitRawTouchSample(uint16_t& rx, uint16_t& ry) {
  lynx::sync::AppLock _poolmanLock;
  // Average 8 stable samples (TFT_eSPI calibrateTouch style).
  uint32_t sumX = 0;
  uint32_t sumY = 0;
  uint8_t got = 0;
  while (got < 8) {
    uint16_t x = 0;
    uint16_t y = 0;
    if (!readRawTouch(x, y)) {
      delay(5);
      yield();
      continue;
    }
    sumX += x;
    sumY += y;
    ++got;
    delay(10);
    yield();
  }
  rx = (uint16_t)(sumX / 8);
  ry = (uint16_t)(sumY / 8);
  // Wait for release.
  const uint32_t start = millis();
  while (g_ts.touched() && (millis() - start) < 3000) {
    delay(10);
    yield();
  }
  delay(200);
  return true;
}

void drawCalCorner(uint8_t corner, uint16_t color) {
  lynx::sync::AppLock _poolmanLock;
  const int16_t s = kCalTargetSize;
  switch (corner) {
    case 0:  // top-left
      g_tft.drawLine(0, 0, 0, s, color);
      g_tft.drawLine(0, 0, s, 0, color);
      g_tft.drawLine(0, 0, s, s, color);
      break;
    case 1:  // bottom-left
      g_tft.drawLine(0, kH - s - 1, 0, kH - 1, color);
      g_tft.drawLine(0, kH - 1, s, kH - 1, color);
      g_tft.drawLine(s, kH - s - 1, 0, kH - 1, color);
      break;
    case 2:  // top-right
      g_tft.drawLine(kW - s - 1, 0, kW - 1, 0, color);
      g_tft.drawLine(kW - s - 1, s, kW - 1, 0, color);
      g_tft.drawLine(kW - 1, s, kW - 1, 0, color);
      break;
    case 3:  // bottom-right
      g_tft.drawLine(kW - s - 1, kH - s - 1, kW - 1, kH - 1, color);
      g_tft.drawLine(kW - 1, kH - 1 - s, kW - 1, kH - 1, color);
      g_tft.drawLine(kW - 1 - s, kH - 1, kW - 1, kH - 1, color);
      break;
    default:
      break;
  }
}

void runTouchCalibration() {
  lynx::sync::AppLock _poolmanLock;
  // Port of TFT_eSPI::calibrateTouch for Adafruit ILI9341 + XPT2046.
  int32_t values[8] = {0, 0, 0, 0, 0, 0, 0, 0};

  g_tft.fillScreen(ILI9341_BLACK);
  g_tft.setTextColor(ILI9341_WHITE, ILI9341_BLACK);
  g_tft.setTextSize(1);
  g_tft.setCursor(20, 0);
  g_tft.println(F("Touch corners as indicated"));

  for (uint8_t i = 0; i < 4; ++i) {
    g_tft.fillRect(0, 0, kCalTargetSize + 1, kCalTargetSize + 1, ILI9341_BLACK);
    g_tft.fillRect(0, kH - kCalTargetSize - 1, kCalTargetSize + 1, kCalTargetSize + 1, ILI9341_BLACK);
    g_tft.fillRect(kW - kCalTargetSize - 1, 0, kCalTargetSize + 1, kCalTargetSize + 1, ILI9341_BLACK);
    g_tft.fillRect(kW - kCalTargetSize - 1, kH - kCalTargetSize - 1, kCalTargetSize + 1, kCalTargetSize + 1,
                   ILI9341_BLACK);
    drawCalCorner(i, ILI9341_MAGENTA);
    if (i > 0) {
      delay(1000);
    }
    uint16_t rx = 0;
    uint16_t ry = 0;
    waitRawTouchSample(rx, ry);
    values[i * 2] = rx;
    values[i * 2 + 1] = ry;
    Serial.printf("[tft] cal corner %u raw=%u,%u\n", (unsigned)i, rx, ry);
  }

  hw_cal::TouchCal cal{};
  bool rotate = false;
  if (abs(values[0] - values[2]) > abs(values[1] - values[3])) {
    rotate = true;
    cal.data[0] = (uint16_t)((values[1] + values[3]) / 2);
    cal.data[1] = (uint16_t)((values[5] + values[7]) / 2);
    cal.data[2] = (uint16_t)((values[0] + values[4]) / 2);
    cal.data[3] = (uint16_t)((values[2] + values[6]) / 2);
  } else {
    cal.data[0] = (uint16_t)((values[0] + values[2]) / 2);
    cal.data[1] = (uint16_t)((values[4] + values[6]) / 2);
    cal.data[2] = (uint16_t)((values[1] + values[5]) / 2);
    cal.data[3] = (uint16_t)((values[3] + values[7]) / 2);
  }

  bool invertX = false;
  if (cal.data[0] > cal.data[1]) {
    const uint16_t t = cal.data[0];
    cal.data[0] = cal.data[1];
    cal.data[1] = t;
    invertX = true;
  }
  bool invertY = false;
  if (cal.data[2] > cal.data[3]) {
    const uint16_t t = cal.data[2];
    cal.data[2] = cal.data[3];
    cal.data[3] = t;
    invertY = true;
  }

  cal.data[1] = (uint16_t)(cal.data[1] - cal.data[0]);
  cal.data[3] = (uint16_t)(cal.data[3] - cal.data[2]);
  if (cal.data[0] == 0) {
    cal.data[0] = 1;
  }
  if (cal.data[1] == 0) {
    cal.data[1] = 1;
  }
  if (cal.data[2] == 0) {
    cal.data[2] = 1;
  }
  if (cal.data[3] == 0) {
    cal.data[3] = 1;
  }
  cal.data[4] = (uint16_t)((rotate ? 1 : 0) | (invertX ? 2 : 0) | (invertY ? 4 : 0));
  cal.valid = true;

  applyTouchCal(cal);
  hw_cal::saveTouch(cal);

  g_tft.fillScreen(ILI9341_BLACK);
  g_tft.setTextColor(ILI9341_GREEN, ILI9341_BLACK);
  g_tft.setCursor(20, 20);
  g_tft.println(F("Calibration complete!"));
  g_tft.setTextColor(ILI9341_WHITE, ILI9341_BLACK);
  g_tft.setCursor(20, 40);
  g_tft.printf("cal={%u,%u,%u,%u,%u}", cal.data[0], cal.data[1], cal.data[2], cal.data[3],
               cal.data[4]);
  delay(1500);
}

void drawSplashFast() {
  lynx::sync::AppLock _poolmanLock;
  // Bulk row writes — pixel-at-a-time drawRGBBitmap can leave the panel white for
  // a long time (or look "stuck white") on shared-SPI ILI9341 modules.
  digitalWrite(LYNX_TOUCH_CS, HIGH);
  g_tft.startWrite();
  g_tft.setAddrWindow(0, 0, SPLASH_W, SPLASH_H);
  uint16_t row[SPLASH_W];
  for (int16_t y = 0; y < SPLASH_H; ++y) {
    const uint16_t* src = &SPLASH_RGB565[(size_t)y * (size_t)SPLASH_W];
    for (int16_t x = 0; x < SPLASH_W; ++x) {
      row[x] = pgm_read_word(&src[x]);
    }
    g_tft.writePixels(row, SPLASH_W, true /* block */, false /* bigEndian */);
    if ((y & 0x1f) == 0) {
      yield();
    }
  }
  g_tft.endWrite();
}

void showSplashAndMaybeCalibrate() {
  lynx::sync::AppLock _poolmanLock;
  setBacklight(true);
  drawSplashFast();
  setBacklight(true);
  g_tft.setTextColor(ILI9341_LIGHTGREY);
  g_tft.setTextSize(1);
  g_tft.setCursor(8, kH - 14);
  g_tft.print(F("Tap to calibrate touch"));

  const uint32_t start = millis();
  bool armed = true;
  // Ignore touch already held at entry.
  while (g_ts.touched() && (millis() - start) < 500) {
    delay(10);
    yield();
  }
  while ((millis() - start) < kSplashMs) {
    if (armed && g_ts.touched()) {
      Serial.println(F("[tft] splash tap — touch calibration"));
      delay(150);
      while (g_ts.touched()) {
        delay(10);
        yield();
      }
      runTouchCalibration();
      setBacklight(true);
      return;
    }
    delay(20);
    yield();
  }
}

bool hit(const Btn& b, int16_t x, int16_t y) {
  lynx::sync::AppLock _poolmanLock;
  return x >= b.x && x < (b.x + b.w) && y >= b.y && y < (b.y + b.h);
}

void drawButton(const Btn& b, bool selected, uint16_t selColor) {
  lynx::sync::AppLock _poolmanLock;
  const uint16_t fill = selected ? selColor : COL_BTN;
  g_tft.fillRoundRect(b.x, b.y, b.w, b.h, 4, fill);
  g_tft.drawRoundRect(b.x, b.y, b.w, b.h, 4, selected ? COL_ACCENT : COL_MUTED);
  g_tft.setTextSize(1);
  g_tft.setTextColor(COL_TEXT);
  const int16_t tw = (int16_t)(strlen(b.label) * 6);
  g_tft.setCursor(b.x + (b.w - tw) / 2, b.y + 10);
  g_tft.print(b.label);
}

void drawTemp(int16_t x, int16_t y, const char* label, bool valid, float c) {
  lynx::sync::AppLock _poolmanLock;
  g_tft.setTextSize(1);
  g_tft.setTextColor(COL_MUTED);
  g_tft.setCursor(x, y);
  g_tft.print(label);
  g_tft.setTextColor(COL_TEXT);
  g_tft.setCursor(x + 48, y);
  if (valid) {
    g_tft.printf("%4.1fC", c);
  } else {
    g_tft.print("--.-C");
  }
}

void publishIfOnline() {
  lynx::sync::AppLock _poolmanLock;
  if (wifi::isConnected()) {
    // HTTPS is owned by pm_net — do not block the TFT task on Ace Host.
    runtime::requestStatePublish();
  }
}

void drawQrButton() {
  lynx::sync::AppLock _poolmanLock;
  // Compact square so it sits in the temps panel corner without looking like SoftAP.
  g_tft.fillRoundRect(g_qrBtn.x, g_qrBtn.y, g_qrBtn.w, g_qrBtn.h, 4, COL_BTN);
  g_tft.drawRoundRect(g_qrBtn.x, g_qrBtn.y, g_qrBtn.w, g_qrBtn.h, 4, COL_ACCENT);
  g_tft.setTextSize(1);
  g_tft.setTextColor(COL_ACCENT);
  const int16_t tw = (int16_t)(strlen(g_qrBtn.label) * 6);
  g_tft.setCursor(g_qrBtn.x + (g_qrBtn.w - tw) / 2, g_qrBtn.y + 10);
  g_tft.print(g_qrBtn.label);
}

/** Encode + draw opaque claim payload as a scannable QR; returns false if encode fails. */
bool drawQrMatrix(const char* text) {
  lynx::sync::AppLock _poolmanLock;
  // Opaque lynxdevices:claim:… ≈ 100 bytes. ECC_MEDIUM survives TFT glare better than LOW.
  // Version 10 ≈ 174 byte capacity @ ECC_MEDIUM — plenty for claim payloads.
  constexpr uint8_t kMaxVersion = 10;
  uint8_t qrcodeData[qrcode_getBufferSize(kMaxVersion)];
  QRCode qrcode;

  int8_t ok = -1;
  uint8_t usedVersion = 0;
  for (uint8_t v = 3; v <= kMaxVersion; ++v) {
    ok = qrcode_initText(&qrcode, qrcodeData, v, ECC_MEDIUM, text);
    if (ok == 0) {
      usedVersion = v;
      break;
    }
  }
  if (ok != 0) {
    Serial.printf("[tft] QR encode failed for %u-byte payload\n", (unsigned)strlen(text));
    return false;
  }

  // Leave room for title + hint; keep modules square and large enough to scan.
  constexpr int16_t kTop = 28;
  constexpr int16_t kBottom = 22;
  // ISO 18004 quiet zone = 4 modules. v0.1.19 used 8px (~1–2 modules) so dark COL_BG
  // dominated the border and phone cameras often failed to find the code.
  constexpr int16_t kQuietModules = 4;
  const int16_t availW = kW - 16;
  const int16_t availH = kH - kTop - kBottom;
  const int16_t matrixPlusQuiet = (int16_t)qrcode.size + (2 * kQuietModules);
  int16_t scale = availW / matrixPlusQuiet;
  if (availH / matrixPlusQuiet < scale) {
    scale = availH / matrixPlusQuiet;
  }
  // scale 1 on ILI9341 is often unscannable with phone cameras — prefer ≥3.
  if (scale < 3) {
    Serial.printf("[tft] QR scale %d small (modules=%u) — may not scan\n", (int)scale,
                  (unsigned)qrcode.size);
    if (scale < 1) {
      scale = 1;
    }
  }
  const int16_t quietPx = (int16_t)(kQuietModules * scale);
  const int16_t qrPx = (int16_t)(qrcode.size * scale);
  const int16_t totalPx = qrPx + (2 * quietPx);
  const int16_t ox = (int16_t)((kW - totalPx) / 2 + quietPx);
  const int16_t oy = (int16_t)(kTop + (availH - totalPx) / 2 + quietPx);

  // White card: full 4-module quiet zone on every side (dark modules, light surround).
  g_tft.fillRect((int16_t)((kW - totalPx) / 2), (int16_t)(kTop + (availH - totalPx) / 2), totalPx,
                 totalPx, ILI9341_WHITE);
  for (uint8_t y = 0; y < qrcode.size; ++y) {
    for (uint8_t x = 0; x < qrcode.size; ++x) {
      if (qrcode_getModule(&qrcode, x, y)) {
        g_tft.fillRect(ox + (int16_t)x * scale, oy + (int16_t)y * scale, scale, scale, ILI9341_BLACK);
      }
    }
    if ((y & 0x07) == 0) {
      yield();
    }
  }
  Serial.printf("[tft] claim QR v%u size=%u scale=%d quiet_modules=%d len=%u\n", (unsigned)usedVersion,
                (unsigned)qrcode.size, (int)scale, (int)kQuietModules, (unsigned)strlen(text));
  return true;
}

void redrawNow();  // defined below — used by hideQrOverlay

void showQrOverlay() {
  lynx::sync::AppLock _poolmanLock;
  g_showingQr = true;
  digitalWrite(LYNX_TOUCH_CS, HIGH);
  g_tft.fillScreen(COL_BG);

  g_tft.setTextSize(2);
  g_tft.setTextColor(COL_ACCENT);
  g_tft.setCursor(8, 6);
  g_tft.print(F("Claim QR"));

  String url;
  const bool have = claim_qr::getUrl(url);
  bool drawn = false;
  if (have) {
    drawn = drawQrMatrix(url.c_str());
  }

  g_tft.setTextSize(1);
  if (!have || !drawn) {
    g_tft.setTextColor(COL_WARN);
    g_tft.setCursor(16, 70);
    g_tft.println(F("No claim QR in factory NVS."));
    g_tft.setTextColor(COL_MUTED);
    g_tft.setCursor(16, 90);
    g_tft.println(F("After Admin register, write"));
    g_tft.setCursor(16, 104);
    g_tft.println(F("FACTORY_SET {qr_payload:...}."));
    g_tft.setCursor(16, 126);
    g_tft.println(F("Scan with Lynx Devices."));
    g_tft.setCursor(16, 140);
    g_tft.println(F("Or use SoftAP Wi-Fi portal."));
  }

  g_tft.setTextColor(COL_MUTED);
  g_tft.setCursor(8, kH - 14);
  g_tft.print(F("Tap anywhere to close"));
}

void hideQrOverlay() {
  lynx::sync::AppLock _poolmanLock;
  g_showingQr = false;
  redrawNow();
}

void drawFull(const pool::Snapshot& s) {
  lynx::sync::AppLock _poolmanLock;
  g_tft.fillScreen(COL_BG);

  // Header bar
  g_tft.fillRect(0, 0, kW, 40, COL_PANEL);
  g_tft.setTextSize(2);
  g_tft.setTextColor(COL_ACCENT);
  g_tft.setCursor(8, 6);
  g_tft.print(F("PoolMan"));

  g_tft.setTextSize(1);
  g_tft.setTextColor(COL_TEXT);
  g_tft.setCursor(110, 4);
  String title = s.name.length() ? s.name : String(F("PoolMan"));
  if (title.length() > 18) {
    title = title.substring(0, 18);
  }
  g_tft.print(title);
  g_tft.setTextColor(COL_MUTED);
  g_tft.setCursor(110, 16);
  String loc = s.location.length() ? s.location : String(F("—"));
  if (loc.length() > 18) {
    loc = loc.substring(0, 18);
  }
  g_tft.print(loc);

  char clockBuf[8] = "--:--";
  if (rtc_clock::formatHm(clockBuf, sizeof(clockBuf))) {
    // keep
  }
  g_tft.setTextSize(2);
  g_tft.setTextColor(COL_TEXT);
  g_tft.setCursor(250, 10);
  g_tft.print(clockBuf);

  // Status row
  const bool online = wifi::isConnected();
  g_tft.setTextSize(1);
  g_tft.setTextColor(online ? COL_OK : COL_WARN);
  g_tft.setCursor(8, 30);
  g_tft.print(online ? F("Online") : F("Offline"));
  g_tft.setTextColor(COL_MUTED);
  g_tft.print(F("  OTA idle  fw "));
  g_tft.print(LYNX_FIRMWARE_VERSION);

  // Pump row
  g_tft.setTextColor(COL_TEXT);
  g_tft.setCursor(8, 60);
  g_tft.print(F("Pump"));
  drawButton(g_pumpBtns[0], s.pumpMode == pool::Mode::Off, COL_OFF);
  drawButton(g_pumpBtns[1], s.pumpMode == pool::Mode::On, COL_ON);
  drawButton(g_pumpBtns[2], s.pumpMode == pool::Mode::Auto, COL_AUTO);
  g_tft.setTextColor(s.pumpRunning ? COL_OK : COL_MUTED);
  g_tft.setCursor(286, 60);
  g_tft.print(s.pumpRunning ? F("RUN") : F("---"));

  // Solar row
  g_tft.setTextColor(COL_TEXT);
  g_tft.setCursor(8, 98);
  g_tft.print(F("Solar"));
  drawButton(g_solarBtns[0], s.solarMode == pool::Mode::Off, COL_OFF);
  drawButton(g_solarBtns[1], s.solarMode == pool::Mode::On, COL_ON);
  drawButton(g_solarBtns[2], s.solarMode == pool::Mode::Auto, COL_AUTO);
  g_tft.setTextColor(s.solarRunning ? COL_OK : COL_MUTED);
  g_tft.setCursor(286, 98);
  g_tft.print(s.solarRunning ? F("RUN") : F("---"));

  // Light row
  g_tft.setTextColor(COL_TEXT);
  g_tft.setCursor(8, 136);
  g_tft.print(F("Light"));
  drawButton(g_lightOff, !s.lightOn, COL_OFF);
  drawButton(g_lightOn, s.lightOn, COL_ON);
  drawButton(g_levelMinus, false, COL_BTN);
  drawButton(g_levelPlus, false, COL_BTN);
  g_tft.fillRect(244, 128, 34, 28, COL_PANEL);
  g_tft.drawRect(244, 128, 34, 28, COL_MUTED);
  g_tft.setTextColor(COL_TEXT);
  g_tft.setCursor(248, 138);
  g_tft.printf("%3u", (unsigned)s.lightLevel);

  // Temps panel
  g_tft.fillRoundRect(8, 170, kW - 16, 62, 6, COL_PANEL);
  g_tft.setTextColor(COL_ACCENT);
  g_tft.setCursor(16, 178);
  g_tft.print(F("Temps"));
  drawTemp(16, 196, "Pool", s.tempPoolValid, s.tempPoolC);
  drawTemp(160, 196, "Solar", s.tempSolarValid, s.tempSolarC);
  drawTemp(16, 214, "Roof", s.tempRoofValid, s.tempRoofC);
  drawTemp(160, 214, "Amb", s.tempAmbientValid, s.tempAmbientC);

  // Provisioning QR entry (bottom-right) — Lynx Devices scan; not SoftAP.
  drawQrButton();
}

void redrawNow() {
  lynx::sync::AppLock _poolmanLock;
  const pool::Snapshot s = pool::snapshot();
  drawFull(s);
  g_lastFinger = captureFinger(s);
  g_haveFinger = true;
  g_lastDrawMs = millis();
}

void handleTouch(int16_t x, int16_t y) {
  lynx::sync::AppLock _poolmanLock;
  if (hit(g_qrBtn, x, y)) {
    Serial.println(F("[tft] open claim QR overlay"));
    showQrOverlay();
    return;
  }

  // Pump
  if (hit(g_pumpBtns[0], x, y)) {
    pool::setPumpMode(pool::Mode::Off, true);
    publishIfOnline();
    redrawNow();
    return;
  }
  if (hit(g_pumpBtns[1], x, y)) {
    pool::setPumpMode(pool::Mode::On, true);
    publishIfOnline();
    redrawNow();
    return;
  }
  if (hit(g_pumpBtns[2], x, y)) {
    pool::setPumpMode(pool::Mode::Auto, true);
    publishIfOnline();
    redrawNow();
    return;
  }

  // Solar
  if (hit(g_solarBtns[0], x, y)) {
    pool::setSolarMode(pool::Mode::Off, true);
    publishIfOnline();
    redrawNow();
    return;
  }
  if (hit(g_solarBtns[1], x, y)) {
    pool::setSolarMode(pool::Mode::On, true);
    publishIfOnline();
    redrawNow();
    return;
  }
  if (hit(g_solarBtns[2], x, y)) {
    pool::setSolarMode(pool::Mode::Auto, true);
    publishIfOnline();
    redrawNow();
    return;
  }

  // Light
  if (hit(g_lightOff, x, y)) {
    pool::setLight(false, pool::lightLevel(), true);
    publishIfOnline();
    redrawNow();
    return;
  }
  if (hit(g_lightOn, x, y)) {
    pool::setLight(true, pool::lightLevel(), true);
    publishIfOnline();
    redrawNow();
    return;
  }
  if (hit(g_levelMinus, x, y)) {
    uint8_t lvl = pool::lightLevel();
    if (lvl >= 10) {
      lvl = (uint8_t)(lvl - 10);
    } else {
      lvl = 0;
    }
    pool::setLight(pool::lightOn(), lvl, true);
    publishIfOnline();
    redrawNow();
    return;
  }
  if (hit(g_levelPlus, x, y)) {
    uint8_t lvl = pool::lightLevel();
    if (lvl <= 90) {
      lvl = (uint8_t)(lvl + 10);
    } else {
      lvl = LYNX_LIGHT_LEVEL_MAX;
    }
    pool::setLight(pool::lightOn(), lvl, true);
    publishIfOnline();
    redrawNow();
    return;
  }
}

}  // namespace

void refreshClaimQrOverlayIfOpen() {
  lynx::sync::AppLock _poolmanLock;
  if (g_showingQr) {
    showQrOverlay();
  }
}

void setBacklight(bool on) {
  lynx::sync::AppLock _poolmanLock;
  // Andrew PDF: TFT_BL GPIO13. Solid HIGH rail (#3). Reclaim LEDC mux once —
  // repeating gpio_reset_pin every splash tick can glitch the panel bus.
  static bool reclaimed = false;
  if (!reclaimed) {
    ledcDetachPin(LYNX_TFT_BL);
    gpio_reset_pin(static_cast<gpio_num_t>(LYNX_TFT_BL));
    reclaimed = true;
  }
  pinMode(LYNX_TFT_BL, OUTPUT);
  digitalWrite(LYNX_TFT_BL, on ? HIGH : LOW);
}

bool begin() {
  lynx::sync::AppLock _poolmanLock;
  // Shared SPI with XPT2046 — hold touch CS idle-high before any TFT traffic.
  pinMode(LYNX_TOUCH_CS, OUTPUT);
  digitalWrite(LYNX_TOUCH_CS, HIGH);

  // Light the panel before any SPI — BL must not depend on splash/UI success.
  setBacklight(true);

  SPI.begin(LYNX_TFT_SCLK, LYNX_TFT_MISO, LYNX_TFT_MOSI, LYNX_TFT_CS);

  setBacklight(true);

  g_tft.begin();
  g_tft.setRotation(1);  // landscape 320×240

  // Re-assert after panel init — some modules glitch BL during SPI reset.
  setBacklight(true);

  // Kill the default white raster immediately so a slow/failed splash is obvious.
  digitalWrite(LYNX_TOUCH_CS, HIGH);
  g_tft.fillScreen(COL_BG);
  setBacklight(true);

  g_ts.begin();
  // Keep touch rotation 0 — calibration maps raw → landscape screen coords.
  g_ts.setRotation(0);

  hw_cal::begin();
  hw_cal::TouchCal cal{};
  if (hw_cal::loadTouch(cal)) {
    applyTouchCal(cal);
    Serial.printf("[tft] touch cal loaded {%u,%u,%u,%u,%u}\n", cal.data[0], cal.data[1],
                  cal.data[2], cal.data[3], cal.data[4]);
  } else {
    Serial.println(F("[tft] no touch cal — tap splash to calibrate"));
  }

  showSplashAndMaybeCalibrate();

  rtc_clock::begin();

  g_ready = true;
  digitalWrite(LYNX_TOUCH_CS, HIGH);
  redrawNow();
  setBacklight(true);
  Serial.printf("[tft] ILI9341 + XPT2046 UI ready (320x240) BL=GPIO%u cal=%s\n",
                (unsigned)LYNX_TFT_BL, g_calValid ? "yes" : "default");
  return true;
}

void loop() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return;
  }

  const uint32_t now = millis();

  // Debounced edge-triggered touch.
  int16_t sx = 0;
  int16_t sy = 0;
  const bool down = readTouch(sx, sy);
  if (down && !g_touchDown && (now - g_lastTouchMs) > 250) {
    g_lastTouchMs = now;
    if (g_showingQr) {
      // Any subsequent touch exits back to the main page.
      Serial.println(F("[tft] close claim QR overlay"));
      hideQrOverlay();
    } else {
      handleTouch(sx, sy);
    }
  }
  g_touchDown = down;

  // While QR overlay is up, skip main-page fingerprint redraws.
  if (g_showingQr) {
    return;
  }

  // Poll for remote/state changes ~1 Hz; redraw only when UI fingerprint changes.
  if (now - g_lastDrawMs >= 1000) {
    g_lastDrawMs = now;
    const pool::Snapshot s = pool::snapshot();
    const UiFinger finger = captureFinger(s);
    if (!g_haveFinger || !fingerEqual(finger, g_lastFinger)) {
      drawFull(s);
      g_lastFinger = finger;
      g_haveFinger = true;
    }
  }
}

}  // namespace tft_ui
}  // namespace lynx
