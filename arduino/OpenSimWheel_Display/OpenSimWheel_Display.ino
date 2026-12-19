#include <Arduino.h>

// Imposta a 1 per abilitare il display SPI 480x320 ILI9488
// Libreria richiesta: "GFX Library for Arduino" (Arduino_GFX_Library)
#define ENABLE_TFT_ILI9488 1

#if ENABLE_TFT_ILI9488
  #include <Arduino_GFX_Library.h>
  // Pinout SPI standard Arduino UNO Q / UNO R4 (modificabile a piacere)
  #define TFT_CS   10
  #define TFT_DC    9
  #define TFT_RST   8
  #define TFT_BL    7

  Arduino_DataBus *bus = new Arduino_HWSPI(TFT_DC, TFT_CS);
  Arduino_GFX *gfx = new Arduino_ILI9488(bus, TFT_RST, 1 /* Landscape 480x320 */);
#endif

#if defined(ARDUINO_UNO_Q) || defined(ARDUINO_ARCH_ARDUINOCORE_ZEPHYR) || __has_include(<Arduino_RouterBridge.h>)
  #include <Arduino_RouterBridge.h>
  BridgeUDP<> oswUdp(Bridge);
  #define HAS_UNOQ_UDP 1
#endif

struct __attribute__((packed)) OswTelemetryFrame {
  uint8_t  magic1;
  uint8_t  magic2;
  uint16_t rpm;
  uint16_t max_rpm;
  uint16_t speed;
  uint8_t  gear;
  uint8_t  ers_pct;
  uint8_t  ers_flags;
  uint16_t led_bits;
  uint8_t  flag_code;
  uint8_t  spotter;
  uint16_t fuel_x10;
  uint8_t  tc_abs;
  uint8_t  checksum;
};

OswTelemetryFrame telem;
OswTelemetryFrame prevTelem;
bool firstDraw = true;
uint8_t rxBuf[sizeof(OswTelemetryFrame)];
uint8_t rxIdx = 0;

// Palette colori RGB565 stile Lovely GT3
#define C_BG        0x0841
#define C_PANEL     0x10A2
#define C_BORDER    0x39E7
#define C_WHITE     0xFFFF
#define C_MUTED     0x9CD3
#define C_GREEN     0x07E0
#define C_YELLOW    0xFFE0
#define C_ORANGE    0xFD20
#define C_RED       0xF800
#define C_BLUE      0x04FF
#define C_CYAN      0x07FF

void setUnoQLeds(bool r, bool g, bool b) {
  int sr = r ? LOW : HIGH;
  int sg = g ? LOW : HIGH;
  int sb = b ? LOW : HIGH;
#ifdef LED1_R
  digitalWrite(LED1_R, sr); digitalWrite(LED1_G, sg); digitalWrite(LED1_B, sb);
#endif
#ifdef LED2_R
  digitalWrite(LED2_R, sr); digitalWrite(LED2_G, sg); digitalWrite(LED2_B, sb);
#endif
#ifdef LED_RED
  digitalWrite(LED_RED, sr);
#endif
#ifdef LED_GREEN
  digitalWrite(LED_GREEN, sg);
#endif
#ifdef LED_BLUE
  digitalWrite(LED_BLUE, sb);
#endif
}

#if ENABLE_TFT_ILI9488
void drawStaticLayout() {
  gfx->fillScreen(C_BG);

  gfx->drawRoundRect(12, 48, 128, 76, 6, C_BORDER);
  gfx->drawRoundRect(12, 132, 128, 76, 6, C_BORDER);
  gfx->drawRoundRect(12, 216, 128, 92, 6, C_BORDER);

  gfx->setTextSize(2);
  gfx->setTextColor(C_CYAN);
  gfx->setCursor(22, 56);  gfx->print("TC");
  gfx->setTextColor(C_YELLOW);
  gfx->setCursor(22, 140); gfx->print("ABS");
  gfx->setTextColor(C_GREEN);
  gfx->setCursor(22, 224); gfx->print("FUEL (L)");

  gfx->drawRoundRect(148, 48, 184, 212, 8, C_BORDER);
  gfx->drawFastHLine(158, 198, 164, C_BORDER);
  gfx->setTextSize(1);
  gfx->setTextColor(C_MUTED);
  gfx->setCursor(224, 246); gfx->print("KM/H");

  gfx->drawRoundRect(148, 268, 184, 40, 6, C_BORDER);
  gfx->setTextSize(1);
  gfx->setTextColor(C_MUTED);
  gfx->setCursor(156, 274); gfx->print("ERS / BATTERY");

  gfx->drawRoundRect(340, 48, 128, 86, 6, C_BORDER);
  gfx->drawRoundRect(340, 142, 128, 82, 6, C_BORDER);
  gfx->drawRoundRect(340, 232, 128, 76, 6, C_BORDER);

  gfx->setTextSize(2);
  gfx->setTextColor(C_ORANGE);
  gfx->setCursor(350, 56);  gfx->print("RPM");
  gfx->setTextColor(C_MUTED);
  gfx->setCursor(350, 150); gfx->print("SHIFT %");
  gfx->setCursor(350, 240); gfx->print("LINK");

  gfx->setTextSize(1);
  gfx->setTextColor(C_GREEN);
#ifdef HAS_UNOQ_UDP
  gfx->setCursor(352, 272); gfx->print("UNO Q UDP:20779");
#else
  gfx->setCursor(352, 272); gfx->print("USB 115200bps");
#endif
  gfx->setTextColor(C_MUTED);
  gfx->setCursor(352, 288); gfx->print("OpenSimWheel v1.7");
}

void drawRpmBar(uint16_t led_bits, uint32_t pct) {
  const int numLeds = 15;
  const int startX = 16;
  const int stepX = 30;
  bool shiftFlash = (pct >= 94) && ((millis() / 80) % 2 == 0);

  for (int i = 0; i < numLeds; ++i) {
    bool on = (led_bits != 0) ? ((led_bits >> i) & 0x01) : (pct >= (uint32_t)((i + 1) * 100 / (numLeds + 1)));
    uint16_t col = C_PANEL;
    if (shiftFlash) {
      col = C_BLUE;
    } else if (on) {
      if (i < 5) col = C_GREEN;
      else if (i < 10) col = C_YELLOW;
      else col = C_RED;
    }
    gfx->fillRoundRect(startX + i * stepX, 8, 24, 26, 4, col);
  }
}

void drawFlagBanner(uint8_t flag_code) {
  if (flag_code == 0) return;
  uint16_t bg = C_YELLOW;
  uint16_t fg = C_BG;
  const char* label = "YELLOW FLAG";

  if (flag_code == 2) { bg = C_BLUE; fg = C_WHITE; label = "BLUE FLAG"; }
  else if (flag_code == 3) { bg = C_GREEN; fg = C_BG; label = "GREEN FLAG"; }
  else if (flag_code == 4) { bg = C_RED; fg = C_WHITE; label = "RED / PENALTY"; }

  gfx->fillRoundRect(148, 48, 184, 30, 6, bg);
  gfx->setTextSize(2);
  gfx->setTextColor(fg);
  gfx->setCursor(164, 56);
  gfx->print(label);
}

void drawSpotter(uint8_t spotter) {
  uint16_t colLeft  = (spotter & 0x01) ? C_ORANGE : C_BG;
  uint16_t colRight = (spotter & 0x02) ? C_ORANGE : C_BG;
  gfx->fillRect(0, 44, 8, 272, colLeft);
  gfx->fillRect(472, 44, 8, 272, colRight);
}

void renderDashboard(const OswTelemetryFrame& f) {
  uint32_t pct = (f.max_rpm > 0) ? ((uint32_t)f.rpm * 100UL) / f.max_rpm : 0;
  uint32_t prevPct = (prevTelem.max_rpm > 0) ? ((uint32_t)prevTelem.rpm * 100UL) / prevTelem.max_rpm : 0;

  if (firstDraw || f.led_bits != prevTelem.led_bits || pct != prevPct || pct >= 94) {
    drawRpmBar(f.led_bits, pct);
  }

  if (firstDraw || f.spotter != prevTelem.spotter) {
    drawSpotter(f.spotter);
  }

  if (firstDraw || f.gear != prevTelem.gear || f.flag_code != prevTelem.flag_code) {
    gfx->fillRect(156, 54, 168, 140, C_BG);
    if (f.flag_code != 0) {
      drawFlagBanner(f.flag_code);
    }
    char gChar = 'N';
    uint16_t gCol = C_GREEN;
    if (f.gear == 0) { gChar = 'R'; gCol = C_RED; }
    else if (f.gear == 1) { gChar = 'N'; gCol = C_GREEN; }
    else if (f.gear >= 2 && f.gear <= 10) {
      gChar = '0' + (f.gear - 1);
      gCol = (pct >= 90) ? C_RED : C_WHITE;
    }
    gfx->setTextSize(12);
    gfx->setTextColor(gCol);
    gfx->setCursor(208, 92);
    gfx->print(gChar);
  }

  if (firstDraw || f.speed != prevTelem.speed) {
    gfx->fillRect(172, 206, 136, 36, C_BG);
    char buf[8];
    snprintf(buf, sizeof(buf), "%3u", f.speed);
    gfx->setTextSize(4);
    gfx->setTextColor(C_WHITE);
    gfx->setCursor(204, 208);
    gfx->print(buf);
  }

  if (firstDraw || f.tc_abs != prevTelem.tc_abs) {
    uint8_t tc  = (f.tc_abs >> 4) & 0x0F;
    uint8_t abs = f.tc_abs & 0x0F;

    gfx->fillRect(24, 80, 104, 38, C_BG);
    gfx->setTextSize(4);
    gfx->setTextColor(C_WHITE);
    gfx->setCursor(54, 82);
    gfx->print(tc);

    gfx->fillRect(24, 164, 104, 38, C_BG);
    gfx->setTextSize(4);
    gfx->setTextColor(C_WHITE);
    gfx->setCursor(54, 166);
    gfx->print(abs);
  }

  if (firstDraw || f.fuel_x10 != prevTelem.fuel_x10) {
    gfx->fillRect(20, 250, 112, 48, C_BG);
    char fbuf[10];
    snprintf(fbuf, sizeof(fbuf), "%u.%u", f.fuel_x10 / 10, f.fuel_x10 % 10);
    gfx->setTextSize(3);
    gfx->setTextColor(f.fuel_x10 < 30 ? C_RED : C_WHITE);
    gfx->setCursor(26, 260);
    gfx->print(fbuf);
  }

  if (firstDraw || f.rpm != prevTelem.rpm) {
    gfx->fillRect(348, 84, 112, 42, C_BG);
    char rbuf[8];
    snprintf(rbuf, sizeof(rbuf), "%4u", f.rpm);
    gfx->setTextSize(3);
    gfx->setTextColor(C_WHITE);
    gfx->setCursor(356, 90);
    gfx->print(rbuf);

    gfx->fillRect(348, 178, 112, 38, C_BG);
    char pbuf[8];
    snprintf(pbuf, sizeof(pbuf), "%3lu%%", pct);
    gfx->setTextSize(3);
    gfx->setTextColor(pct >= 90 ? C_RED : C_CYAN);
    gfx->setCursor(362, 182);
    gfx->print(pbuf);
  }

  if (firstDraw || f.ers_pct != prevTelem.ers_pct) {
    uint8_t ers = (f.ers_pct > 100) ? 100 : f.ers_pct;
    int barW = (168 * ers) / 100;
    gfx->fillRect(156, 286, 168, 16, C_PANEL);
    if (barW > 0) {
      gfx->fillRect(156, 286, barW, 16, (ers < 20) ? C_RED : C_GREEN);
    }
  }

  memcpy(&prevTelem, &f, sizeof(OswTelemetryFrame));
  firstDraw = false;
}
#endif

void applyFrame(const OswTelemetryFrame& f) {
  uint32_t pct = (f.max_rpm > 0) ? ((uint32_t)f.rpm * 100UL) / f.max_rpm : 0;
  if (pct >= 85) setUnoQLeds(true, false, false);
  else if (pct >= 60) setUnoQLeds(false, false, true);
  else if (f.rpm > 300) setUnoQLeds(false, true, false);
  else setUnoQLeds(false, false, true);

#if ENABLE_TFT_ILI9488
  renderDashboard(f);
#endif
}

void feedByte(uint8_t b) {
  if (rxIdx == 0) {
    if (b == 0xAA) rxBuf[rxIdx++] = b;
  } else if (rxIdx == 1) {
    if (b == 0x55) rxBuf[rxIdx++] = b;
    else rxIdx = (b == 0xAA) ? 1 : 0;
  } else {
    rxBuf[rxIdx++] = b;
    if (rxIdx == sizeof(OswTelemetryFrame)) {
      uint8_t xsum = 0;
      for (size_t i = 0; i < sizeof(OswTelemetryFrame) - 1; ++i) xsum ^= rxBuf[i];
      if (xsum == rxBuf[sizeof(OswTelemetryFrame) - 1]) {
        memcpy(&telem, rxBuf, sizeof(OswTelemetryFrame));
        applyFrame(telem);
      }
      rxIdx = 0;
    }
  }
}

void setup() {
#ifdef LED1_R
  pinMode(LED1_R, OUTPUT); pinMode(LED1_G, OUTPUT); pinMode(LED1_B, OUTPUT);
#endif
#ifdef LED2_R
  pinMode(LED2_R, OUTPUT); pinMode(LED2_G, OUTPUT); pinMode(LED2_B, OUTPUT);
#endif
#ifdef LED_RED
  pinMode(LED_RED, OUTPUT);
#endif
#ifdef LED_GREEN
  pinMode(LED_GREEN, OUTPUT);
#endif
#ifdef LED_BLUE
  pinMode(LED_BLUE, OUTPUT);
#endif
  setUnoQLeds(true, false, false);  delay(200);
  setUnoQLeds(false, true, false);  delay(200);
  setUnoQLeds(false, false, true);  delay(200);
  setUnoQLeds(false, false, false);

#if ENABLE_TFT_ILI9488
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);
  gfx->begin();
  drawStaticLayout();
  memset(&telem, 0, sizeof(telem));
  telem.max_rpm = 8500;
  telem.gear = 1;
  renderDashboard(telem);
#endif

  Serial.begin(115200);
#ifdef HAS_UNOQ_UDP
  Bridge.begin();
  oswUdp.begin(20779);
#endif
}

void loop() {
  while (Serial.available() > 0) feedByte((uint8_t)Serial.read());
#ifdef HAS_UNOQ_UDP
  int pktLen = 0;
  while ((pktLen = oswUdp.parsePacket()) > 0) {
    if (pktLen >= (int)sizeof(OswTelemetryFrame)) {
      uint8_t udpBuf[sizeof(OswTelemetryFrame)];
      if (oswUdp.read(udpBuf, sizeof(OswTelemetryFrame)) == (int)sizeof(OswTelemetryFrame)) {
        uint8_t xsum = 0;
        for (size_t i = 0; i < sizeof(OswTelemetryFrame) - 1; ++i) xsum ^= udpBuf[i];
        if (udpBuf[0] == 0xAA && udpBuf[1] == 0x55 && xsum == udpBuf[sizeof(OswTelemetryFrame) - 1]) {
          memcpy(&telem, udpBuf, sizeof(OswTelemetryFrame));
          applyFrame(telem);
        }
      }
    }
  }
#endif
}
