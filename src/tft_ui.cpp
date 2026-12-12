#include "tft_ui.h"

#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <SPI.h>
#include <XPT2046_Touchscreen.h>
#include <cstring>
#include <math.h>

#include "config.h"
#include "http_device_api.h"
#include "pins.h"
#include "pool_state.h"
#include "rtc_clock.h"
#include "wifi_manager.h"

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

// Touch raw → screen map (typical ILI9341 + XPT2046; tweak on hardware).
constexpr int16_t TOUCH_X_MIN = 200;
constexpr int16_t TOUCH_X_MAX = 3800;
constexpr int16_t TOUCH_Y_MIN = 240;
constexpr int16_t TOUCH_Y_MAX = 3800;

// Hardware SPI bus (pins set in begin via SPI.begin).
Adafruit_ILI9341 g_tft(&SPI, LYNX_TFT_DC, LYNX_TFT_CS, LYNX_TFT_RST);
XPT2046_Touchscreen g_ts(LYNX_TOUCH_CS);

bool g_ready = false;
uint32_t g_lastDrawMs = 0;
uint32_t g_lastTouchMs = 0;
bool g_touchDown = false;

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
  if (!valid) {
    return INT16_MIN;
  }
  return (int16_t)lroundf(c * 10.0f);
}

UiFinger captureFinger(const pool::Snapshot& s) {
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

int16_t mapTouch(int16_t v, int16_t inMin, int16_t inMax, int16_t outMax) {
  if (v < inMin) {
    v = inMin;
  }
  if (v > inMax) {
    v = inMax;
  }
  return (int16_t)(((int32_t)(v - inMin) * outMax) / (inMax - inMin));
}

bool readTouch(int16_t& sx, int16_t& sy) {
  if (!g_ts.touched()) {
    return false;
  }
  TS_Point p = g_ts.getPoint();
  // Portrait raw → landscape, then +90° CW to match ILI9341 rotation 1 on this module.
  const int16_t x = mapTouch(p.y, TOUCH_Y_MIN, TOUCH_Y_MAX, kW - 1);
  int16_t y = mapTouch(p.x, TOUCH_X_MIN, TOUCH_X_MAX, kH - 1);
  y = (int16_t)((kH - 1) - y);
  // (x,y) clockwise 90° into landscape 320×240 (y-down).
  sx = (int16_t)((int32_t)(kH - 1 - y) * (kW - 1) / (kH - 1));
  sy = (int16_t)((int32_t)x * (kH - 1) / (kW - 1));
  return true;
}

bool hit(const Btn& b, int16_t x, int16_t y) {
  return x >= b.x && x < (b.x + b.w) && y >= b.y && y < (b.y + b.h);
}

void drawButton(const Btn& b, bool selected, uint16_t selColor) {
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
  if (wifi::isConnected()) {
    http_api::postState(pool::snapshot(), false);
  }
}

void drawFull(const pool::Snapshot& s) {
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
}

void redrawNow() {
  const pool::Snapshot s = pool::snapshot();
  drawFull(s);
  g_lastFinger = captureFinger(s);
  g_haveFinger = true;
  g_lastDrawMs = millis();
}

void handleTouch(int16_t x, int16_t y) {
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

void setBacklight(bool on) {
  // Andrew PDF: TFT_BL GPIO13 PWM. Many 2.8" modules need a solid HIGH rail;
  // LEDC PWM left some boards dark, so drive DC HIGH for MVP.
  pinMode(LYNX_TFT_BL, OUTPUT);
  digitalWrite(LYNX_TFT_BL, on ? HIGH : LOW);
}

bool begin() {
  SPI.begin(LYNX_TFT_SCLK, LYNX_TFT_MISO, LYNX_TFT_MOSI, LYNX_TFT_CS);

  setBacklight(true);

  g_tft.begin();
  g_tft.setRotation(1);  // landscape 320×240
  g_tft.fillScreen(COL_BG);

  // Re-assert after panel init — some modules glitch BL during SPI reset.
  setBacklight(true);

  g_ts.begin();
  g_ts.setRotation(1);

  rtc_clock::begin();

  g_ready = true;
  redrawNow();
  setBacklight(true);
  Serial.printf("[tft] ILI9341 + XPT2046 UI ready (320x240) BL=GPIO%u HIGH\n",
                (unsigned)LYNX_TFT_BL);
  return true;
}

void loop() {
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
    handleTouch(sx, sy);
  }
  g_touchDown = down;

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
