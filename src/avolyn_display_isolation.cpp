#include <Arduino.h>
#ifdef AVOLYN_DISPLAY_ISOLATION
#include <cstring>
#include <driver/gpio.h>
#include <esp_system.h>
#include <initializer_list>

namespace {
  constexpr gpio_num_t PWR = GPIO_NUM_5, BUSY = GPIO_NUM_3, RST = GPIO_NUM_1;
  constexpr gpio_num_t CS = GPIO_NUM_2, DC = GPIO_NUM_4, CLK = GPIO_NUM_7, DIN = GPIO_NUM_9;
  constexpr gpio_num_t outputs[] = {PWR, RST, CS, DC, CLK, DIN};
  bool ready = false, used = false, discard = false;
  char line[64] = {};
  size_t length = 0;

  int level(gpio_num_t pin) { return gpio_get_level(pin); }
  void set(gpio_num_t pin, int value) { gpio_set_level(pin, value); }
  void off() {
    for (gpio_num_t pin : outputs)
      set(pin, 0);
    gpio_set_pull_mode(BUSY, GPIO_FLOATING);
  }
  void report(const char *stage) {
    Serial.printf("stage=%s ms=%lu PWR=%d RST=%d BUSY=%d\n", stage, static_cast<unsigned long>(millis()), level(PWR),
                  level(RST), level(BUSY));
  }
  bool configure() {
    bool ok = true;
    for (gpio_num_t pin : outputs) {
      ok &= gpio_set_level(pin, 0) == ESP_OK;
      ok &= gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT) == ESP_OK;
      ok &= gpio_set_pull_mode(pin, GPIO_FLOATING) == ESP_OK;
    }
    ok &= gpio_set_direction(BUSY, GPIO_MODE_INPUT) == ESP_OK;
    ok &= gpio_set_pull_mode(BUSY, GPIO_FLOATING) == ESP_OK;
    off();
    return ok && level(PWR) == 0 && level(RST) == 0;
  }
  void help() {
    Serial.println("AVOLYN_579_ISOLATION v1 -- no automatic enable, Wi-Fi, SPI, or refresh");
    Serial.println("STATUS | TEST_GPIO_DISCONNECTED | TEST_RESET_CHECKED");
    Serial.println("One active test per boot. Check for shorts before attaching module; use current-limited power.");
  }
  void busyBias() {
    bool ok = gpio_set_pull_mode(BUSY, GPIO_PULLUP_ONLY) == ESP_OK;
    delay(20);
    const int up = level(BUSY);
    ok &= gpio_set_pull_mode(BUSY, GPIO_PULLDOWN_ONLY) == ESP_OK;
    delay(20);
    const int down = level(BUSY);
    ok &= gpio_set_pull_mode(BUSY, GPIO_FLOATING) == ESP_OK;
    Serial.printf("BUSY weak bias: up=%d down=%d config_ok=%d\n", up, down, ok);
    if (!ok)
      Serial.println("BUSY bias unavailable");
    else if (up == 1 && down == 0)
      Serial.println("BUSY follows weak bias: high impedance/open wire POSSIBLE; not proof");
    else if (up == down)
      Serial.println("BUSY resists bias: driven or externally biased; not proof of panel response");
    else
      Serial.println("BUSY changed during sampling: inconclusive");
  }
  bool gpioTest() {
    // Only for a bare XIAO, with all display wires removed.
    bool ok = true;
    busyBias();
    for (gpio_num_t pin : {PWR, RST}) {
      set(pin, 1);
      Serial.printf("GPIO%d HIGH for 3 seconds; readback=%d\n", int(pin), level(pin));
      ok &= level(pin) == 1;
      delay(3000);
      set(pin, 0);
      Serial.printf("GPIO%d LOW; readback=%d\n", int(pin), level(pin));
      ok &= level(pin) == 0;
      delay(1000);
    }
    off();
    return ok;
  }
  bool resetTest() {
    // Vendor Python timing: HIGH 200 ms, LOW 1 ms, HIGH 200 ms.
    // No SPI peripheral or controller command is started.
    set(PWR, 1);
    delay(100);
    report("power_settled");
    if (level(PWR) != 1) {
      off();
      Serial.println("FAIL power readback");
      return false;
    }
    set(CS, 1);
    set(RST, 1);
    delay(200);
    const int rstHighBefore = level(RST);
    const int busyBefore = level(BUSY);
    set(RST, 0);
    const int rstLow = level(RST);
    delay(1);
    set(RST, 1);
    const int rstHighAfter = level(RST);
    const uint32_t started = millis();
    uint32_t firstLow = UINT32_MAX, transitions = 0;
    int last = level(BUSY);
    bool sawHigh = last == 1, sawLow = last == 0;
    if (sawLow) firstLow = 0;
    // Sample without serial writes during reset; include the vendor's 200 ms settle.
    while (uint32_t(millis() - started) < 5000) {
      const int now = level(BUSY);
      sawHigh |= now == 1;
      sawLow |= now == 0;
      if (now == 0 && firstLow == UINT32_MAX) firstLow = millis() - started;
      if (now != last) {
        ++transitions;
        last = now;
      }
      if (uint32_t(millis() - started) >= 200 && now == 0) break;
      delay(1);
    }
    const int busyEnd = level(BUSY);
    // Bias probe while module is still enabled; never actively drive BUSY.
    busyBias();
    const int pwrEnd = level(PWR);
    off();
    Serial.printf("RST readbacks high_before=%d low=%d high_after=%d\n", rstHighBefore, rstLow, rstHighAfter);
    Serial.printf("BUSY before=%d after=%d saw_high=%d saw_low=%d transitions=%lu first_low_ms=%ld\n", busyBefore,
                  busyEnd, sawHigh, sawLow, static_cast<unsigned long>(transitions),
                  firstLow == UINT32_MAX ? -1L : static_cast<long>(firstLow));
    report("power_disabled");
    const bool ok = rstHighBefore == 1 && rstLow == 0 && rstHighAfter == 1 && busyEnd == 0 && pwrEnd == 1 &&
                    level(PWR) == 0;
    Serial.println(ok ? "RESET reached idle (not proof of communication; inspect BUSY bias)"
                      : "FAIL reset/power/BUSY; no SPI or image refresh attempted");
    return ok;
  }
  void command(const char *cmd) {
    if (strcmp(cmd, "HELP") == 0) {
      help();
      return;
    }
    if (strcmp(cmd, "STATUS") == 0) {
      Serial.printf("ready=%d test_used=%d reset_reason=%d\n", ready, used, int(esp_reset_reason()));
      report("status");
      return;
    }
    const bool bare = strcmp(cmd, "TEST_GPIO_DISCONNECTED") == 0;
    const bool panel = strcmp(cmd, "TEST_RESET_CHECKED") == 0;
    if (!bare && !panel) {
      Serial.println("Unknown command; HELP");
      return;
    }
    if (!ready || used) {
      Serial.println("Refused: GPIO init failed or test already used this boot");
      return;
    }
    used = true;
    const bool ok = bare ? gpioTest() : resetTest();
    off();
    Serial.printf("test_result=%s PWR=%d RST=%d; no repeat until reboot\n", ok ? "PASS" : "FAIL", level(PWR),
                  level(RST));
  }
} // namespace
void setup() {
  ready = configure();
  Serial.begin(115200);
  help();
  report("boot_disabled");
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
