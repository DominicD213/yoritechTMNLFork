#include <Arduino.h>
#ifdef AVOLYN_GXEPD2_HELLO
#include <GxEPD2_BW.h>
#include <SPI.h>
#include <cstring>

namespace {
#ifdef AVOLYN_GXEPD2_LEGACY_PINS
  // Original XIAO D4, D1, D3, D0, D2, D8, D10.
  // GPIO3 is a JTAG-selection strapping pin; validate cold boots.
  constexpr int PWR = 5, CS = 2, DC = 4, RST = 1, EPD_BUSY = 3, CLK = 7, DIN = 9;
  constexpr const char *IMAGE_TEXT = "Original Pins OK";
#else
  // XIAO D1, D7, D5, D4, D3, D8, D10.
  constexpr int PWR = 2, CS = 44, DC = 6, RST = 5, EPD_BUSY = 4, CLK = 7, DIN = 9;
  constexpr const char *IMAGE_TEXT = "Hello Avolyn!";
#endif
  using Panel = GxEPD2_579_GDEY0579T93;
  using Display = GxEPD2_BW<Panel, Panel::HEIGHT>;
  Display checkedDisplay(Panel(CS, DC, RST, EPD_BUSY));
  Display timedDisplay(Panel(CS, DC, RST, -1));
  bool attempted = false;
  bool busyObserved = false;
  char line[32] = {};
  size_t length = 0;
  bool discard = false;

  void disablePanel() {
    digitalWrite(CS, LOW);
    digitalWrite(DC, LOW);
    digitalWrite(RST, LOW);
    pinMode(CLK, OUTPUT);
    digitalWrite(CLK, LOW);
    pinMode(DIN, OUTPUT);
    digitalWrite(DIN, LOW);
    digitalWrite(PWR, LOW);
    Serial.println("PWR disabled; no automatic retry");
  }

  void observeBusy(const void *) {
    busyObserved = true;
    delay(1);
  }

  void test(bool force) {
    if (attempted) {
      Serial.println("Already attempted; no automatic repeat");
      return;
    }
    attempted = true;
    Display &display = force ? timedDisplay : checkedDisplay;
    if (force)
      Serial.println("FORCE: BUSY feedback bypassed; using GxEPD2 fixed delays");
    Serial.println("PWR HIGH requested");
    digitalWrite(PWR, HIGH);
    delay(100);
    SPI.begin(CLK, -1, DIN, CS);
    display.epd2.selectSPI(SPI, SPISettings(2000000, MSBFIRST, SPI_MODE0));
    if (!force)
      display.epd2.setBusyCallback(observeBusy);
    Serial.println("GxEPD2 init, 2 ms reset");
    display.init(115200, true, 2, false);
    if (!force) {
      // Fail closed if the panel never reaches idle after hardware reset.
      pinMode(EPD_BUSY, INPUT_PULLUP);
      const uint32_t start = millis();
      while (digitalRead(EPD_BUSY) == HIGH && uint32_t(millis() - start) < 5000)
        delay(10);
      if (digitalRead(EPD_BUSY) == HIGH) {
        Serial.println("FAIL: BUSY still HIGH after reset; no image commands sent");
        SPI.end();
        disablePanel();
        return;
      }
      pinMode(EPD_BUSY, INPUT);
      Serial.printf("BUSY idle; drawing %s\n", IMAGE_TEXT);
    } else {
      // The physical BUSY pin is input-only and is not used to gate SPI.
      pinMode(EPD_BUSY, INPUT);
      delay(200);
      Serial.printf("FORCE: BUSY=%d; sending %s regardless\n", digitalRead(EPD_BUSY), IMAGE_TEXT);
    }
    display.setRotation(0);
    display.setFullWindow();
    display.firstPage();
    do {
      display.fillScreen(GxEPD_WHITE);
      display.drawRect(0, 0, display.width(), display.height(), GxEPD_BLACK);
      display.setTextSize(5);
      display.setTextColor(GxEPD_BLACK);
      display.setCursor(140, 100);
      display.print(IMAGE_TEXT);
    } while (display.nextPage());
    if (force) {
      Serial.printf("FORCE: timed refresh returned; BUSY=%d; pixels unverified\n", digitalRead(EPD_BUSY));
      delay(2000);
      display.hibernate();
      delay(500);
    } else {
      Serial.printf("GxEPD2 refresh returned; BUSY=%d observed=%d\n", digitalRead(EPD_BUSY), busyObserved);
      if (digitalRead(EPD_BUSY) == LOW)
        display.hibernate();
      else
        Serial.println("BUSY HIGH; skipping hibernate");
    }
    SPI.end();
    disablePanel();
    Serial.println("Inspect screen; Busy Timeout! in library output means failure");
  }

  void command(const char *cmd) {
    if (strcmp(cmd, "HELLO") == 0) {
      test(false);
      return;
    }
    if (strcmp(cmd, "FORCE") == 0) {
      test(true);
      return;
    }
    Serial.println("AVOLYN GxEPD2 5.79 bench test; HELLO or FORCE once after electrical checks");
  }
} // namespace

void setup() {
  Serial.begin(115200);
  pinMode(PWR, OUTPUT);
  digitalWrite(PWR, LOW);
  pinMode(CS, OUTPUT);
  pinMode(DC, OUTPUT);
  pinMode(RST, OUTPUT);
  pinMode(EPD_BUSY, INPUT);
  disablePanel();
  Serial.println("AVOLYN_GXEPD2_HELLO_READY; manual HELLO or FORCE");
  Serial.printf("PWR=%d CS=%d DC=%d RST=%d BUSY=%d CLK=%d DIN=%d\n", PWR, CS, DC, RST, EPD_BUSY, CLK, DIN);
}

void loop() {
  while (Serial.available()) {
    const int ch = Serial.read();
    if (ch == '\r' || ch == '\n') {
      if (!discard && length) {
        line[length] = 0;
        command(line);
      }
      length = 0;
      discard = false;
    } else if (!discard) {
      if (length + 1 < sizeof(line))
        line[length++] = static_cast<char>(ch);
      else
        discard = true;
    }
  }
  delay(5);
}
#endif
