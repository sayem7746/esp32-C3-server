/*
 * ESP32-C3 feature test suite
 *
 * Arduino IDE:
 *   Board:            ESP32C3 Dev Module
 *   USB CDC On Boot:  Enabled
 *   Upload Speed:     921600
 *   Monitor:          115200 baud
 *
 * Close Serial Monitor before upload. Open after upload, press RST.
 *
 * PlatformIO (from test-server folder):
 *   pio run -t upload && pio device monitor
 *
 * Serial menu (type a key + Enter):
 *   a  run all tests
 *   1  system / chip info
 *   2  onboard LED (GPIO 8)
 *   3  GPIO digital I/O
 *   4  ADC analog read
 *   5  internal temperature sensor
 *   6  WiFi scan
 *   7  BLE advertise (30 s)
 *   8  I2C bus scan
 *   9  memory / uptime
 *   h  help
 */

#include <Wire.h>
#include <WiFi.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEAdvertising.h>
#include <esp_system.h>
#include <esp_mac.h>
#if ARDUINO_USB_CDC_ON_BOOT
#include <USB.h>
#endif

#if ARDUINO_USB_CDC_ON_BOOT
#define LOG Serial
#else
HardwareSerial LOG(0);
#endif

// Onboard LED on most ESP32-C3 DevKit boards (active LOW on DevKitM-1).
static const int LED_PIN = 8;

// Safe GPIOs: skip 11-17 (flash), 18-19 (USB), 20-21 (UART when not using USB CDC).
static const int GPIO_TEST_PINS[] = {0, 1, 2, 3, 4, 5, 6, 7, 9, 10};
static const int ADC_PINS[] = {0, 1, 2, 3, 4};
static const int I2C_SDA_LIST[] = {4, 5, 6, 7, 8, 10};
static const int I2C_SCL_LIST[] = {5, 4, 7, 6, 9, 8};

static const char *BLE_DEVICE_NAME = "ESP32-C3-FeatureTest";

static bool bleInitialized = false;
static bool bleRunning = false;
static uint32_t bleStopMs = 0;

static void prepareRadioForBle() {
  WiFi.scanDelete();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  delay(150);
}

static void stopBleAdvertising() {
  if (!bleInitialized || !bleRunning) {
    return;
  }
  BLEDevice::getAdvertising()->stop();
  bleRunning = false;
  LOG.println(F("[BLE] Advertising stopped."));
  LOG.flush();
}

static void startSerial() {
#if ARDUINO_USB_CDC_ON_BOOT
  LOG.begin(115200);
#else
  LOG.begin(115200, SERIAL_8N1, 21, 20);
#endif
}

static const char *resetReasonStr() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return "power-on";
    case ESP_RST_EXT:      return "external pin";
    case ESP_RST_SW:       return "software";
    case ESP_RST_PANIC:    return "panic/crash";
    case ESP_RST_INT_WDT:  return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT:      return "other watchdog";
    case ESP_RST_DEEPSLEEP:return "deep sleep wake";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_SDIO:     return "sdio";
    default:               return "unknown";
  }
}

static void printMac(const char *label, esp_mac_type_t type) {
  uint8_t mac[6];
  if (esp_read_mac(mac, type) == ESP_OK) {
    LOG.printf("  %s: %02X:%02X:%02X:%02X:%02X:%02X\n",
               label, mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  } else {
    LOG.printf("  %s: (read failed)\n", label);
  }
}

static void printHelp() {
  LOG.println();
  LOG.println(F("Commands:"));
  LOG.println(F("  a  run all tests"));
  LOG.println(F("  1  system / chip info"));
  LOG.println(F("  2  onboard LED blink"));
  LOG.println(F("  3  GPIO digital I/O"));
  LOG.println(F("  4  ADC analog read"));
  LOG.println(F("  5  internal temperature"));
  LOG.println(F("  6  WiFi scan"));
  LOG.println(F("  7  BLE advertise (30 s)"));
  LOG.println(F("  8  I2C bus scan"));
  LOG.println(F("  9  memory / uptime"));
  LOG.println(F("  h  help"));
  LOG.println();
}

static void testSystemInfo() {
  LOG.println();
  LOG.println(F("=== [1] System / chip info ==="));
  LOG.printf("  Chip model:     %s\n", ESP.getChipModel());
  LOG.printf("  Chip revision:  %d\n", ESP.getChipRevision());
  LOG.printf("  CPU cores:      %d\n", ESP.getChipCores());
  LOG.printf("  CPU frequency:  %u MHz\n", ESP.getCpuFreqMHz());
  LOG.printf("  Flash size:     %u bytes (%.1f MB)\n",
             ESP.getFlashChipSize(), ESP.getFlashChipSize() / 1048576.0f);
  LOG.printf("  SDK version:    %s\n", ESP.getSdkVersion());
  LOG.printf("  Arduino core:   %d.%d.%d\n",
             ESP_ARDUINO_VERSION_MAJOR,
             ESP_ARDUINO_VERSION_MINOR,
             ESP_ARDUINO_VERSION_PATCH);
  LOG.printf("  Reset reason:   %s\n", resetReasonStr());
  printMac("WiFi STA MAC", ESP_MAC_WIFI_STA);
  printMac("BT MAC", ESP_MAC_BT);
  LOG.printf("  USB CDC boot:   %s\n",
#if ARDUINO_USB_CDC_ON_BOOT
             "enabled");
#else
             "disabled (UART on GPIO20/21)");
#endif
  LOG.println(F("  PASS"));
}

static void ledOn(bool on) {
  // DevKitM-1 LED is active LOW.
  digitalWrite(LED_PIN, on ? LOW : HIGH);
}

static void testLed() {
  LOG.println();
  LOG.println(F("=== [2] Onboard LED (GPIO 8) ==="));
  pinMode(LED_PIN, OUTPUT);
  LOG.println(F("  Blinking 5 times — watch the onboard LED."));
  for (int i = 0; i < 5; i++) {
    ledOn(true);
    delay(200);
    ledOn(false);
    delay(200);
  }
  LOG.println(F("  PASS"));
}

static void testGpio() {
  LOG.println();
  LOG.println(F("=== [3] GPIO digital I/O ==="));
  LOG.println(F("  Configuring safe pins as INPUT_PULLUP and reading state:"));

  for (size_t i = 0; i < sizeof(GPIO_TEST_PINS) / sizeof(GPIO_TEST_PINS[0]); i++) {
    const int pin = GPIO_TEST_PINS[i];
    pinMode(pin, INPUT_PULLUP);
    LOG.printf("  GPIO %2d = %d\n", pin, digitalRead(pin));
  }

  LOG.println(F("  Toggling GPIO 10 as output (connect LED/resistor here to verify):"));
  pinMode(10, OUTPUT);
  for (int i = 0; i < 4; i++) {
    digitalWrite(10, i & 1);
    delay(150);
  }
  pinMode(10, INPUT);
  LOG.println(F("  PASS"));
}

static void testAdc() {
  LOG.println();
  LOG.println(F("=== [4] ADC analog read ==="));
  LOG.println(F("  Reading GPIO 0-4 (float pin or connect potentiometer):"));

  for (size_t i = 0; i < sizeof(ADC_PINS) / sizeof(ADC_PINS[0]); i++) {
    const int pin = ADC_PINS[i];
    const int raw = analogRead(pin);
    const float volts = (raw / 4095.0f) * 3.3f;
    LOG.printf("  GPIO %d: raw=%4d  ~%.2f V\n", pin, raw, volts);
  }
  LOG.println(F("  PASS"));
}

static void testTemperature() {
  LOG.println();
  LOG.println(F("=== [5] Internal temperature sensor ==="));
  LOG.println(F("  Taking 5 samples (chip die temperature, not ambient):"));

  for (int i = 0; i < 5; i++) {
    const float c = temperatureRead();
    LOG.printf("  sample %d: %.1f C\n", i + 1, c);
    delay(200);
  }
  LOG.println(F("  PASS"));
}

static void testWifiScan() {
  LOG.println();
  LOG.println(F("=== [6] WiFi scan ==="));

  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true);
  delay(100);

  LOG.println(F("  Scanning... (may take a few seconds)"));
  const int count = WiFi.scanNetworks(false, true);
  if (count < 0) {
    LOG.printf("  FAIL: scan error %d\n", count);
    return;
  }

  LOG.printf("  Found %d network(s):\n", count);
  for (int i = 0; i < count; i++) {
    LOG.printf("  %2d) %-32s  RSSI %4d dBm  ch %2d  %s\n",
               i + 1,
               WiFi.SSID(i).c_str(),
               WiFi.RSSI(i),
               WiFi.channel(i),
               WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "open" : "secured");
  }
  WiFi.scanDelete();
  LOG.println(F("  PASS"));
}

static void testBleAdvertise() {
  LOG.println();
  LOG.println(F("=== [7] BLE advertise (30 s) ==="));
  LOG.flush();

  prepareRadioForBle();

  if (bleRunning) {
    stopBleAdvertising();
    delay(100);
  }

  if (!bleInitialized) {
    LOG.println(F("  Initializing BLE stack..."));
    LOG.flush();
    BLEDevice::init(BLE_DEVICE_NAME);
    BLEServer *server = BLEDevice::createServer();
    (void)server;
    bleInitialized = true;
    delay(100);
  }

  BLEAdvertisementData advData;
  advData.setFlags(0x06);  // general discoverable, BLE only
  advData.setName(BLE_DEVICE_NAME);
  advData.setCompleteServices(BLEUUID("12345678-1234-1234-1234-123456789abc"));

  BLEAdvertisementData scanData;
  scanData.setName(BLE_DEVICE_NAME);

  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->setAdvertisementData(advData);
  adv->setScanResponseData(scanData);
  adv->setScanResponse(true);
  adv->setMinPreferred(0x06);
  adv->setMaxPreferred(0x12);
  adv->start();

  bleRunning = true;
  bleStopMs = millis() + 30000;

  LOG.printf("  Advertising as \"%s\"\n", BLE_DEVICE_NAME);
  LOG.println(F("  Scan now with LightBlue — visible for 30 s."));
  LOG.println(F("  Press 7 again anytime to advertise for another 30 s."));
  LOG.println(F("  PASS (advertising started)"));
  LOG.flush();
}

static void stopBleIfExpired() {
  if (!bleRunning || millis() < bleStopMs) {
    return;
  }
  stopBleAdvertising();
}

static void scanI2CPair(int sda, int scl) {
  Wire.end();
  delay(5);

  if (!Wire.begin(sda, scl)) {
    LOG.println("  Wire.begin failed");
    return;
  }
  Wire.setClock(100000);
  Wire.setTimeOut(50);

  bool found = false;
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      LOG.printf("  device at 0x%02X\n", addr);
      found = true;
    }
    if ((addr & 0x0F) == 0) {
      yield();
    }
  }
  if (!found) {
    LOG.println("  (no devices)");
  }
  Wire.end();
}

static void testI2c() {
  LOG.println();
  LOG.println(F("=== [8] I2C bus scan ==="));
  LOG.println(F("  Trying common SDA/SCL pin pairs (connect display/sensor if present):"));

  const size_t count = sizeof(I2C_SDA_LIST) / sizeof(I2C_SDA_LIST[0]);
  for (size_t i = 0; i < count; i++) {
    LOG.printf("  SDA=%d SCL=%d ->\n", I2C_SDA_LIST[i], I2C_SCL_LIST[i]);
    scanI2CPair(I2C_SDA_LIST[i], I2C_SCL_LIST[i]);
  }
  LOG.println(F("  PASS"));
}

static void testMemory() {
  LOG.println();
  LOG.println(F("=== [9] Memory / uptime ==="));
  LOG.printf("  Uptime:         %lu ms (%.1f s)\n", millis(), millis() / 1000.0f);
  LOG.printf("  Free heap:      %u bytes\n", ESP.getFreeHeap());
  LOG.printf("  Min free heap:  %u bytes\n", ESP.getMinFreeHeap());
  LOG.printf("  Heap size:      %u bytes\n", ESP.getHeapSize());
  LOG.printf("  PSRAM:          %s\n", psramFound() ? "found" : "not present (normal on C3)");
  LOG.println(F("  PASS"));
}

static void runAllTests() {
  LOG.println();
  LOG.println(F("########################################"));
  LOG.println(F("#  ESP32-C3 full feature test run       #"));
  LOG.println(F("########################################"));

  testSystemInfo();
  testLed();
  testGpio();
  testAdc();
  testTemperature();
  testWifiScan();
  testBleAdvertise();
  testI2c();
  testMemory();

  LOG.println();
  LOG.println(F("=== All tests complete ==="));
  printHelp();
}

static void handleCommand(char cmd) {
  if (cmd == '\r' || cmd == '\n' || cmd == '\0') {
    return;
  }

  switch (cmd) {
    case 'a':
    case 'A':
      runAllTests();
      break;
    case '1': testSystemInfo(); break;
    case '2': testLed(); break;
    case '3': testGpio(); break;
    case '4': testAdc(); break;
    case '5': testTemperature(); break;
    case '6': testWifiScan(); break;
    case '7': testBleAdvertise(); break;
    case '8': testI2c(); break;
    case '9': testMemory(); break;
    case 'h':
    case 'H':
    case '?':
      printHelp();
      break;
    default:
      LOG.printf("Unknown command '%c'. Press h for help.\n", cmd);
      break;
  }
}

void setup() {
  startSerial();
  delay(1500);

  LOG.println();
  LOG.println(F("ESP32-C3 Feature Test"));
  LOG.printf("Chip: %s | Reset: %s\n", ESP.getChipModel(), resetReasonStr());
  LOG.println(F("Type 'a' + Enter to run all tests, or 'h' for menu."));
  LOG.println();

  runAllTests();
}

void loop() {
  stopBleIfExpired();

  while (LOG.available()) {
    const char cmd = static_cast<char>(LOG.read());
    if (cmd == '\r' || cmd == '\n') {
      continue;
    }
    while (LOG.available()) {
      const char extra = static_cast<char>(LOG.read());
      if (extra != '\r' && extra != '\n') {
        // ignore extra chars on same line
      }
    }
    handleCommand(cmd);
    break;
  }

  delay(10);
}
