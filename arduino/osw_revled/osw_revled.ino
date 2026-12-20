#include <FastLED.h>

#define LED_PIN     6
#define NUM_LEDS    16
#define BRIGHTNESS  110
#define LED_TYPE    WS2812B
#define COLOR_ORDER GRB

CRGB leds[NUM_LEDS];

struct __attribute__((packed)) McuSerialFrame {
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

static_assert(sizeof(McuSerialFrame) == 19, "McuSerialFrame must be 19 bytes");

uint8_t rx_buf[sizeof(McuSerialFrame)];
uint8_t rx_pos = 0;
unsigned long last_rx_ms = 0;

void render_frame(const McuSerialFrame& f) {
    FastLED.clear();

    // 1. Barra RPM dal bitmask a 16 bit
    for (uint8_t i = 0; i < NUM_LEDS && i < 16; ++i) {
        if ((f.led_bits >> i) & 0x01U) {
            if (i < 6)       leds[i] = CRGB(0, 255, 20);
            else if (i < 11) leds[i] = CRGB(255, 190, 0);
            else             leds[i] = CRGB(255, 0, 0);
        }
    }

    // 2. Bandiere gara sui LED esterni (1=Gialla, 2=Blu, 3=Bianca, 4=Scacchi)
    if (f.flag_code > 0 && NUM_LEDS >= 2) {
        const bool blink = ((millis() / 150UL) % 2UL) == 0UL;
        CRGB fc = CRGB::Black;
        if (blink) {
            if (f.flag_code == 1)      fc = CRGB(255, 200, 0);
            else if (f.flag_code == 2) fc = CRGB(0, 80, 255);
            else if (f.flag_code == 3) fc = CRGB(255, 255, 255);
            else if (f.flag_code == 4) fc = CRGB(0, 255, 80);
        }
        leds[0] = fc;
        leds[NUM_LEDS - 1] = fc;
    }

    // 3. Spotter prossimita' (bit 0 = SX, bit 1 = DX)
    if (NUM_LEDS >= 2) {
        if (f.spotter & 0x01U) leds[0] = CRGB(255, 50, 0);
        if (f.spotter & 0x02U) leds[NUM_LEDS - 1] = CRGB(255, 50, 0);
    }

    FastLED.show();
}

void setup() {
    Serial.begin(115200);
    FastLED.addLeds<LED_TYPE, LED_PIN, COLOR_ORDER>(leds, NUM_LEDS).setCorrection(TypicalLEDStrip);
    FastLED.setBrightness(BRIGHTNESS);
    FastLED.clear(true);
}

void loop() {
    while (Serial.available() > 0) {
        const uint8_t b = static_cast<uint8_t>(Serial.read());
        if (rx_pos == 0 && b != 0xAA) continue;
        if (rx_pos == 1 && b != 0x55) { rx_pos = 0; continue; }

        rx_buf[rx_pos++] = b;
        if (rx_pos == sizeof(McuSerialFrame)) {
            uint8_t xsum = 0;
            for (uint8_t i = 0; i < sizeof(McuSerialFrame) - 1; ++i) {
                xsum ^= rx_buf[i];
            }
            if (xsum == rx_buf[sizeof(McuSerialFrame) - 1]) {
                McuSerialFrame frame{};
                memcpy(&frame, rx_buf, sizeof(McuSerialFrame));
                render_frame(frame);
                last_rx_ms = millis();
            }
            rx_pos = 0;
        }
    }

    // Spegne i LED dopo 2 secondi di inattivita'
    if (last_rx_ms > 0 && (millis() - last_rx_ms) > 2000UL) {
        FastLED.clear(true);
        last_rx_ms = 0;
    }
}
