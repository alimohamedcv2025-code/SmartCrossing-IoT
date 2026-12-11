// Tabletop railway model. Classic ESP32 DevKit, Arduino-ESP32 cores 2.x and 3.x.
// Library Manager: PubSubClient (2.8) and hd44780 by Bill Perry.
// Serial Monitor: 115200 baud.

#include <Arduino.h>
#include <esp_arduino_version.h>
#include <Wire.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <esp_system.h>
#include <time.h>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <hd44780.h>
#include <hd44780ioClass/hd44780_I2Cexp.h>

// Edit these three values.
constexpr char WIFI_SSID[] = "Ali";
constexpr char WIFI_PASSWORD[] = "142007000";
constexpr char MQTT_PASSWORD[] = "142007";

constexpr char MQTT_HOST[] = "mc36a120.aka.eu-central-1.emqxsl.com";
constexpr char MQTT_USER[] = "crossing-device";
#define CROSSING_ROOT "crossing/demo01"

constexpr char MQTT_CA[] = R"PEM(
-----BEGIN CERTIFICATE-----
MIIDjjCCAnagAwIBAgIQAzrx5qcRqaC7KGSxHQn65TANBgkqhkiG9w0BAQsFADBh
MQswCQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3
d3cuZGlnaWNlcnQuY29tMSAwHgYDVQQDExdEaWdpQ2VydCBHbG9iYWwgUm9vdCBH
MjAeFw0xMzA4MDExMjAwMDBaFw0zODAxMTUxMjAwMDBaMGExCzAJBgNVBAYTAlVT
MRUwEwYDVQQKEwxEaWdpQ2VydCBJbmMxGTAXBgNVBAsTEHd3dy5kaWdpY2VydC5j
b20xIDAeBgNVBAMTF0RpZ2lDZXJ0IEdsb2JhbCBSb290IEcyMIIBIjANBgkqhkiG
9w0BAQEFAAOCAQ8AMIIBCgKCAQEAuzfNNNx7a8myaJCtSnX/RrohCgiN9RlUyfuI
2/Ou8jqJkTx65qsGGmvPrC3oXgkkRLpimn7Wo6h+4FR1IAWsULecYxpsMNzaHxmx
1x7e/dfgy5SDN67sH0NO3Xss0r0upS/kqbitOtSZpLYl6ZtrAGCSYP9PIUkY92eQ
q2EGnI/yuum06ZIya7XzV+hdG82MHauVBJVJ8zUtluNJbd134/tJS7SsVQepj5Wz
tCO7TG1F8PapspUwtP1MVYwnSlcUfIKdzXOS0xZKBgyMUNGPHgm+F6HmIcr9g+UQ
vIOlCsRnKPZzFBQ9RnbDhxSJITRNrw9FDKZJobq7nMWxM4MphQIDAQABo0IwQDAP
BgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIBhjAdBgNVHQ4EFgQUTiJUIBiV
5uNu5g/6+rkS7QYXjzkwDQYJKoZIhvcNAQELBQADggEBAGBnKJRvDkhj6zHd6mcY
1Yl9PMWLSn/pvtsrF9+wX3N3KjITOYFnQoQj8kVnNeyIv/iPsGEMNKSuIEyExtv4
NeF22d+mQrvHRAiGfzZ0JFrabA0UWTW98kndth/Jsw1HKj2ZL7tcu7XUIOGZX1NG
Fdtom/DzMNU+MeKNhJ7jitralj41E6Vf8PlwUHBHQRFXGU7Aj64GxJUTFy8bJZ91
8rGOmaFvE7FBcf6IKshPECBV1/MUReXgRPTqh5Uykw7+U0b6LJ3/iyK5S9kJRaTe
pLiaWN0bfVKfjllDiIGknibVb63dDcY3fe0Dkhvld1927jyNxF1WW6LZZm6zNTfl
MrY=
-----END CERTIFICATE-----
)PEM";

constexpr int IR_ENTER = 15, IR_EXIT = 2, HALL = 25, BUTTON = 27;
constexpr int TRIG[] = {5, 19, 13}, ECHO[] = {4, 18, 12};
constexpr int SERVO_1 = 23, SERVO_2 = 26, BUZZER = 32;
constexpr uint8_t BUZZER_CHANNEL = 2;
constexpr uint8_t PWM_PINS[] = {SERVO_1, SERVO_2, BUZZER};
constexpr int SDA_PIN = 21, SCL_PIN = 22;

constexpr float APPROACH_CM = 12, CAR_CM = 12, HYSTERESIS_CM = 2;
constexpr uint32_t CONFIRM_WINDOW_MS = 15000, CAR_CLEAR_MS = 600;
constexpr uint32_t PING_SLOT_MS = 50, EXIT_CLEAR_MS = 800;
constexpr uint32_t ENTRY_TIMEOUT_MS = 20000, EXIT_TIMEOUT_MS = 30000;
constexpr uint32_t DIGITAL_FILTER_MS = 15, BUTTON_FILTER_MS = 40;
// Ultrasound diagnostics: healthy no-target pulse differs from no signal.
constexpr uint32_t ECHO_RISE_US = 3000, ECHO_MEASURE_US = 12000, ECHO_MAX_US = 45000;
constexpr bool NO_RISE_IS_FAULT = true; // Disable only for modules that give no pulse in open space.
constexpr uint8_t FAIL_CONFIRM = 5, RECOVER_CONFIRM = 5, BAD_WINDOW_LIMIT = 7;
constexpr uint8_t JUMP_LIMIT = 6;
constexpr float JUMP_CM = 100.0f;
// Passive buzzer timing, same 2 kHz PWM carrier.
constexpr uint32_t WARNING_ON_MS = 200, WARNING_OFF_MS = 800;
constexpr uint32_t CLOSED_ON_MS = 250, CLOSED_OFF_MS = 150;
constexpr uint32_t BOOT_SETTLE_MS = 400, STUCK_ACTIVE_MS = 60000;
// Calibrate unloaded; target ~90 degrees, mirrored arms.
constexpr int OPEN_1_US = 1500, CLOSED_1_US = 600;
constexpr int OPEN_2_US = 1500, CLOSED_2_US = 2400;

enum class Phase { Idle, Waiting, Confirmed, Crossing };
enum class Health : uint8_t { Normal, Warning, Suspect };
enum class EchoResult : uint8_t { Valid, Clear, NoSignal, StuckHigh, Range, Unstable };
enum class BuzzerMode : uint8_t { Off, Warning, Closed, Test };
enum class Action { CloseA, OpenA, AutoA, CloseB, OpenB, AutoB, TestBuzzer };
struct Command { Action action; uint32_t stamp; };
struct InputFilter {
  bool raw = false, stable = false, rose = false;
  uint32_t changedAt = 0;
  void sample(bool value, uint32_t now, uint32_t filterMs) {
    rose = false;
    if (value != raw) { raw = value; changedAt = now; }
    if (raw != stable && now - changedAt >= filterMs) {
      stable = raw;
      rose = stable;
    }
  }
};
struct Sonar {
  float cm = -1;
  bool near = false;
  uint8_t hits = 0, clears = 0, misses = 0, good = 0;
  uint16_t badHistory = 0, jumpHistory = 0;
  float prevCm = -1;
  bool hasPrev = false;
  Health health = Health::Normal;
  EchoResult reason = EchoResult::Valid;
};
struct CrossingSnapshot {
  Phase phase;
  bool gate1Open, gate2Open, hall, entry, exitActive;
  bool near[3], entryWithoutHall, waitingForExit;
  bool buzzer, manualCloseA, manualCloseB;
  uint32_t stamp, commandStamp;
  const char *commandResult;
  int distanceMm[3];
  uint8_t health[6], echoReason[3];
  bool entryTimeout, exitTimeout;
};

Phase phase = Phase::Idle;
InputFilter hallInput, entryInput, exitInput, buttonInput;
Sonar sonar[3];
Health digitalHealth[3] = {Health::Normal, Health::Normal, Health::Normal}; // Hall, entry, exit
bool sonarNear[3] = {}, manualClose[2] = {}, carRecentlySeen[2] = {};
bool approachArmed = true, exitSeen = false, entryWithoutHall = false, waitingForExit = false;
bool entryTimeout = false, exitTimeout = false, clearTiming = false;
bool testingBuzzer = false, bootReady = false;
uint32_t bootAt = 0, phaseAt = 0, clearAt = 0, lastCarAt[2] = {};
uint32_t buzzerStartedAt = 0, commandStamp = 0;
const char *commandResult = "none";
hd44780_I2Cexp lcd;
bool lcdReady = false;
QueueHandle_t telemetryQueue = nullptr, commandQueue = nullptr;
constexpr char STATE_TOPIC[] = CROSSING_ROOT "/state";
constexpr char COMMAND_TOPIC[] = CROSSING_ROOT "/command";
constexpr uint32_t COMMAND_MAX_AGE_MS = 3000;

const char *jsonBool(bool value) { return value ? "true" : "false"; }
void mqttTask(void *) {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  configTime(0, 0, "pool.ntp.org", "time.google.com");

  WiFiClientSecure transport;
  transport.setCACert(MQTT_CA);
  transport.setHandshakeTimeout(5);

  PubSubClient mqtt(transport);
  mqtt.setServer(MQTT_HOST, 8883);
  mqtt.setSocketTimeout(3);

  if (!mqtt.setBufferSize(1024)) {
    Serial.println("MQTT buffer allocation failed");
    for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
  }

  char session[17] = {};
  uint32_t lastAcceptedStamp = 0;
  bool hasAcceptedCommand = false;

  mqtt.setCallback([&](char *topic, uint8_t *payload, unsigned int length) {
    if (strcmp(topic, COMMAND_TOPIC) || length >= 64) return;

    char message[64];
    memcpy(message, payload, length);
    if (memchr(message, 0, length)) return;
    message[length] = 0;

    unsigned long stamp;
    char token[17], action[16], extra;
    if (sscanf(message, "%16[0-9a-f]:%lu:%15[a-z_]%c",
               token, &stamp, action, &extra) != 3 ||
        strcmp(token, session) ||
        millis() - uint32_t(stamp) > COMMAND_MAX_AGE_MS ||
        (hasAcceptedCommand && int32_t(uint32_t(stamp) - lastAcceptedStamp) <= 0)) {
      return;
    }

    const char *actions[] = {
      "close_a", "open_a", "auto_a", "close_b", "open_b", "auto_b", "test_buzzer"
    };

    for (unsigned int i = 0; i < sizeof(actions) / sizeof(actions[0]); ++i) {
      if (strcmp(action, actions[i]) != 0) continue;
      Command command = {static_cast<Action>(i), uint32_t(stamp)};
      if (xQueueSend(commandQueue, &command, 0) == pdTRUE) {
        lastAcceptedStamp = command.stamp;
        hasAcceptedCommand = true;
      }
      break;
    }
  });

  uint32_t lastConnect = millis() - 5000, lastPublish = 0;
  const char *phaseNames[] = {"idle", "waiting", "confirmed", "crossing"};

  for (;;) {
    const uint32_t now = millis();

    if (WiFi.status() != WL_CONNECTED) {
      transport.stop();
    } else if (!mqtt.connected()) {
      if (time(nullptr) > 1700000000L && now - lastConnect >= 5000) {
        lastConnect = now;
        char clientId[24];
        snprintf(clientId, sizeof(clientId), "cross-%08lx%04lx",
                 (unsigned long)(ESP.getEfuseMac() >> 16),
                 (unsigned long)(ESP.getEfuseMac() & 0xffff));

        if (mqtt.connect(clientId, MQTT_USER, MQTT_PASSWORD)) {
          snprintf(session, sizeof(session), "%08lx%08lx",
                   (unsigned long)esp_random(), (unsigned long)esp_random());
          hasAcceptedCommand = false;
          if (mqtt.subscribe(COMMAND_TOPIC, 1)) {
            Serial.println("Cloud MQTT connected");
          } else {
            mqtt.disconnect();
          }
        } else {
          Serial.printf("Cloud MQTT connection failed (%d)\n", mqtt.state());
        }
      }
    } else if (mqtt.loop() && now - lastPublish >= 1000) {
      CrossingSnapshot state;
      if (xQueuePeek(telemetryQueue, &state, 0) == pdTRUE) {
        lastPublish = now;
        char payload[900];

        int len = snprintf(payload, sizeof(payload),
                 "{\"phase\":\"%s\",\"gate1\":\"%s\",\"gate2\":\"%s\","
                 "\"buzzer\":%s,\"hall\":%s,\"irEnter\":%s,\"irExit\":%s,"
                 "\"approachNear\":%s,\"lane1Near\":%s,\"lane2Near\":%s,"
                 "\"entryWithoutHall\":%s,\"waitingForExit\":%s,"
                 "\"manualCloseA\":%s,\"manualCloseB\":%s,"
                 "\"session\":\"%s\",\"stamp\":%lu,\"commandStamp\":%lu,"
                 "\"commandResult\":\"%s\","
                 "\"distanceMm\":[%d,%d,%d],\"sensorHealth\":[%u,%u,%u,%u,%u,%u],"
                 "\"echoReason\":[%u,%u,%u],\"entryTimeout\":%s,\"exitTimeout\":%s}",
                 phaseNames[static_cast<int>(state.phase)],
                 state.gate1Open ? "open" : "closed",
                 state.gate2Open ? "open" : "closed",
                 jsonBool(state.buzzer), jsonBool(state.hall),
                 jsonBool(state.entry), jsonBool(state.exitActive),
                 jsonBool(state.near[0]), jsonBool(state.near[1]),
                 jsonBool(state.near[2]), jsonBool(state.entryWithoutHall),
                 jsonBool(state.waitingForExit), jsonBool(state.manualCloseA),
                 jsonBool(state.manualCloseB), session,
                 (unsigned long)state.stamp,
                 (unsigned long)state.commandStamp,
                 state.commandResult,
                 state.distanceMm[0], state.distanceMm[1], state.distanceMm[2],
                 (unsigned)state.health[0], (unsigned)state.health[1], (unsigned)state.health[2],
                 (unsigned)state.health[3], (unsigned)state.health[4], (unsigned)state.health[5],
                 (unsigned)state.echoReason[0], (unsigned)state.echoReason[1], (unsigned)state.echoReason[2],
                 jsonBool(state.entryTimeout), jsonBool(state.exitTimeout));

        if (len > 0 && len < (int)sizeof(payload)) mqtt.publish(STATE_TOPIC, payload, false);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// Software diagnostic: classifies the response, not the actual VCC.
const char *echoReasonText(EchoResult r) {
  switch (r) {
    case EchoResult::NoSignal: return "No signal";
    case EchoResult::StuckHigh: return "Stuck HIGH";
    case EchoResult::Range: return "Bad range";
    case EchoResult::Unstable: return "Unstable";
    case EchoResult::Clear: return "Clear";
    default: return "OK";
  }
}

bool processSonar(uint8_t i, EchoResult r, float cm, uint32_t now) {
  Sonar &s = sonar[i];
  if (r == EchoResult::Valid) {
    bool jump = s.hasPrev && (cm - s.prevCm > JUMP_CM || s.prevCm - cm > JUMP_CM);
    s.prevCm = cm; s.hasPrev = true;
    s.jumpHistory = ((s.jumpHistory << 1) | (jump ? 1 : 0)) & 0x03FF;
    if (__builtin_popcount((unsigned)s.jumpHistory) >= JUMP_LIMIT) r = EchoResult::Unstable;
  } else {
    s.hasPrev = false;
    s.jumpHistory = (s.jumpHistory << 1) & 0x03FF;
  }
  bool bad = r != EchoResult::Valid && r != EchoResult::Clear;
  s.cm = r == EchoResult::Valid ? cm : -1;
  s.badHistory = ((s.badHistory << 1) | (bad ? 1 : 0)) & 0x03FF;
  Health old = s.health;
  if (bad) {
    s.reason = r; s.good = 0; s.hits = s.clears = 0;
    if (s.misses < 255) ++s.misses;
    if (s.misses >= FAIL_CONFIRM || __builtin_popcount((unsigned)s.badHistory) >= BAD_WINDOW_LIMIT) {
      s.health = Health::Suspect;
      s.near = false; sonarNear[i] = false;
      if (i != 0) carRecentlySeen[i - 1] = false;
    } else if (s.misses >= 2 && s.health == Health::Normal) s.health = Health::Warning;
  } else {
    s.misses = 0;
    if (s.good < RECOVER_CONFIRM) ++s.good;
    if (s.good >= RECOVER_CONFIRM) {
      s.health = Health::Normal; s.reason = EchoResult::Valid;
      s.badHistory = 0;
      if (old != Health::Normal) { s.jumpHistory = 0; s.hasPrev = false; }
    }
  }
  if (old != s.health) {
    Serial.printf("US%d %s: %s\n", i + 1,
                  s.health == Health::Normal ? "recovered" : (s.health == Health::Suspect ? "fault suspected" : "warning"),
                  echoReasonText(s.reason));
  }
  if (bad || s.health == Health::Suspect) return false;

  float threshold = i == 0 ? APPROACH_CM : CAR_CM;
  bool near = r == EchoResult::Valid && cm <= threshold + (s.near ? HYSTERESIS_CM : 0);
  if (near) {
    s.clears = 0;
    if (s.hits < 2) ++s.hits;
    if (s.hits >= 2) s.near = true;
  } else {
    s.hits = 0;
    if (s.clears < 3) ++s.clears;
    if (s.clears >= 3) s.near = false;
  }
  sonarNear[i] = s.near;
  if (i != 0) {
    if (s.near && near) { carRecentlySeen[i - 1] = true; lastCarAt[i - 1] = now; }
    return false;
  }
  if (!s.near && s.clears >= 3) approachArmed = true;
  if (s.near && approachArmed) { approachArmed = false; return true; }
  return false;
}

// Distinguish no rising edge, normal long pulse (no target), and stuck HIGH.
// Short pulses measured synchronously; long pulse ended/timeout checked on later loop passes.
bool readSonarEvent(uint32_t now) {
  static uint8_t next = 0, pendingIndex = 0;
  static uint32_t lastPing = 0, riseAt = 0;
  static bool pendingLong = false;
  if (pendingLong) {
    if (digitalRead(ECHO[pendingIndex]) == LOW) {
      pendingLong = false;
      return processSonar(pendingIndex, EchoResult::Clear, -1, now);
    }
    if (micros() - riseAt >= ECHO_MAX_US) {
      pendingLong = false;
      lastPing = now;
      return processSonar(pendingIndex, EchoResult::StuckHigh, -1, now);
    }
    return false;
  }
  if (now - lastPing < PING_SLOT_MS) return false;
  lastPing = now;
  uint8_t i = next; next = (next + 1) % 3;

  // HIGH before the trigger is a malformed or stuck signal.
  if (digitalRead(ECHO[i]) == HIGH)
    return processSonar(i, EchoResult::StuckHigh, -1, now);

  digitalWrite(TRIG[i], LOW); delayMicroseconds(2);
  digitalWrite(TRIG[i], HIGH); delayMicroseconds(10);
  digitalWrite(TRIG[i], LOW);

  uint32_t start = micros();
  while (digitalRead(ECHO[i]) == LOW) {
    if (micros() - start >= ECHO_RISE_US)
      return processSonar(i, NO_RISE_IS_FAULT ? EchoResult::NoSignal : EchoResult::Clear, -1, millis());
  }

  riseAt = micros();
  while (digitalRead(ECHO[i]) == HIGH) {
    if (micros() - riseAt >= ECHO_MEASURE_US) {
      pendingIndex = i; pendingLong = true;
      return false;
    }
  }

  float cm = (micros() - riseAt) / 58.0f;
  if (cm < 2.0f) return processSonar(i, EchoResult::Range, -1, millis());
  if (cm > 200.0f) return processSonar(i, EchoResult::Clear, -1, millis());
  return processSonar(i, EchoResult::Valid, cm, millis());
}

void resetCycle(uint32_t now) {
  phase = Phase::Idle; phaseAt = now;
  exitSeen = entryWithoutHall = waitingForExit = false;
  entryTimeout = exitTimeout = clearTiming = false;
  carRecentlySeen[0] = carRecentlySeen[1] = false;
  lastCarAt[0] = lastCarAt[1] = now;
  // Keep filtered sensor history, latched warnings and manual-close requests.
  approachArmed = !sonarNear[0] && sonar[0].clears >= 3;
  testingBuzzer = false;
}

void updateCrossing(uint32_t now, bool approach) {
  for (int i = 0; i < 2; ++i)
    if (now - lastCarAt[i] >= CAR_CLEAR_MS) carRecentlySeen[i] = false;
  if (hallInput.rose) digitalHealth[0] = Health::Normal;
  if (entryInput.rose) digitalHealth[1] = Health::Normal;
  if (exitInput.rose) digitalHealth[2] = Health::Normal;
  if (hallInput.stable && now - hallInput.changedAt >= STUCK_ACTIVE_MS) digitalHealth[0] = Health::Suspect;
  if (entryInput.stable && now - entryInput.changedAt >= STUCK_ACTIVE_MS) digitalHealth[1] = Health::Suspect;
  if (exitInput.stable && now - exitInput.changedAt >= STUCK_ACTIVE_MS) digitalHealth[2] = Health::Suspect;
  if (phase == Phase::Idle && approach) {
    phase = Phase::Waiting; phaseAt = now;
    exitSeen = entryWithoutHall = waitingForExit = false;
    entryTimeout = exitTimeout = clearTiming = false;
  }
  if (phase == Phase::Waiting) {
    if (now - phaseAt < CONFIRM_WINDOW_MS && hallInput.rose) {
      phase = Phase::Confirmed; phaseAt = now;
    } else if (now - phaseAt < CONFIRM_WINDOW_MS && entryInput.rose) {
      phase = Phase::Crossing; phaseAt = now;
      entryWithoutHall = true;
      digitalHealth[0] = Health::Warning;
    } else if (now - phaseAt >= CONFIRM_WINDOW_MS) {
      if (!entryInput.stable && !exitInput.stable && !hallInput.stable &&
          !entryInput.raw && !exitInput.raw && !hallInput.raw) resetCycle(now);
      else { waitingForExit = true; } // Unexpected occupied sensor: hold closed.
    }
  }
  if (phase == Phase::Confirmed) {
    if (entryInput.rose) {
      phase = Phase::Crossing; phaseAt = now;
    } else if (exitInput.rose) {
      // Confirmed train reached exit even if entry event was missed.
      entryTimeout = true; digitalHealth[1] = Health::Suspect;
      phase = Phase::Crossing; phaseAt = now; exitSeen = true;
    } else if (now - phaseAt >= ENTRY_TIMEOUT_MS) {
      entryTimeout = true; digitalHealth[1] = Health::Suspect;
    }
  }
  if (phase == Phase::Crossing) {
    if (exitInput.rose) exitSeen = true;
    waitingForExit = !exitSeen && !entryInput.stable;
    if (now - phaseAt >= EXIT_TIMEOUT_MS) {
      if (!exitSeen || exitInput.stable) {
        exitTimeout = true; digitalHealth[2] = Health::Suspect;
      }
      if (entryInput.stable) digitalHealth[1] = Health::Suspect;
      if (hallInput.stable) digitalHealth[0] = Health::Suspect;
    }
    if (exitTimeout) waitingForExit = true;
    bool clear = exitSeen && !exitInput.stable && !entryInput.stable &&
                 !hallInput.stable && !exitInput.raw && !entryInput.raw && !hallInput.raw;
    if (clear) {
      if (!clearTiming) { clearTiming = true; clearAt = now; }
      if (now - clearAt >= EXIT_CLEAR_MS) resetCycle(now);
    } else clearTiming = false;
  }
}

bool gateOpen(int lane) {
  if (!bootReady || manualClose[lane]) return false;
  // Default operation ignores standalone IR/Hall signals.
  if (phase == Phase::Idle) return true;
  return phase == Phase::Waiting && !waitingForExit && carRecentlySeen[lane] &&
         !entryInput.stable && !exitInput.stable && !hallInput.stable &&
         !entryInput.raw && !exitInput.raw && !hallInput.raw;
}
bool canOpen() {
  return bootReady && phase == Phase::Idle && !hallInput.raw && !entryInput.raw &&
         !exitInput.raw && !hallInput.stable && !entryInput.stable && !exitInput.stable &&
         !sonarNear[0];
}
void updateButton() {
  if (!buttonInput.rose || !bootReady) return;
  if (!manualClose[0] || !manualClose[1]) manualClose[0] = manualClose[1] = true;
  else if (canOpen()) manualClose[0] = manualClose[1] = false;
}
void applyCommand(uint32_t now) {
  Command command;
  if (!commandQueue || xQueueReceive(commandQueue, &command, 0) != pdTRUE) return;
  commandStamp = command.stamp;
  if (now - command.stamp > COMMAND_MAX_AGE_MS) { commandResult = "expired"; return; }
  commandResult = "applied";
  switch (command.action) {
    case Action::CloseA: manualClose[0] = true; break;
    case Action::CloseB: manualClose[1] = true; break;
    case Action::AutoA: manualClose[0] = false; break;
    case Action::AutoB: manualClose[1] = false; break;
    case Action::OpenA:
    case Action::OpenB:
      if (canOpen()) manualClose[command.action == Action::OpenA ? 0 : 1] = false;
      else commandResult = "blocked";
      break;
    case Action::TestBuzzer:
      if (canOpen()) { buzzerStartedAt = now; testingBuzzer = true; }
      else commandResult = "blocked";
      break;
  }
}

BuzzerMode buzzerMode() {
  if (phase == Phase::Confirmed || phase == Phase::Crossing) return BuzzerMode::Closed;
  if (phase == Phase::Waiting) return BuzzerMode::Warning;
  if (testingBuzzer) return BuzzerMode::Test;
  return BuzzerMode::Off;
}
bool alarmRequested() { return buzzerMode() != BuzzerMode::Off; }
bool buzzerTone(BuzzerMode mode, uint32_t elapsed) {
  if (mode == BuzzerMode::Off) return false;
  uint32_t on = mode == BuzzerMode::Closed ? CLOSED_ON_MS : WARNING_ON_MS;
  uint32_t off = mode == BuzzerMode::Closed ? CLOSED_OFF_MS : WARNING_OFF_MS;
  return elapsed % (on + off) < on;
}

bool attachPwm(uint8_t channel, uint32_t frequency, uint8_t bits) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  return ledcAttach(PWM_PINS[channel], frequency, bits);
#else
  if (ledcSetup(channel, frequency, bits) == 0) return false;
  ledcAttachPin(PWM_PINS[channel], channel);
  return true;
#endif
}
void writePwm(uint8_t channel, uint32_t duty) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(PWM_PINS[channel], duty);
#else
  ledcWrite(channel, duty);
#endif
}
void writeServo(uint8_t lane, int pulseUs) {
  writePwm(lane, (pulseUs * 65536UL + 10000UL) / 20000UL);
}
void updateOutputs(uint32_t now) {
  static int previousOpen[2] = {-1, -1};
  static BuzzerMode previousMode = BuzzerMode::Off;
  static bool previousTone = false;
  static uint32_t beepStarted = 0;
  const int openUs[] = {OPEN_1_US, OPEN_2_US};
  const int closedUs[] = {CLOSED_1_US, CLOSED_2_US};
  for (int lane = 0; lane < 2; ++lane) {
    bool open = gateOpen(lane);
    if (previousOpen[lane] != open) {
      writeServo(lane, open ? openUs[lane] : closedUs[lane]);
      previousOpen[lane] = open;
    }
  }
  BuzzerMode mode = buzzerMode();
  if (mode != previousMode) beepStarted = now;
  bool toneOn = buzzerTone(mode, now - beepStarted);
  if (toneOn != previousTone) { writePwm(BUZZER_CHANNEL, toneOn ? 128 : 0); previousTone = toneOn; }
  previousMode = mode;
}

void showStatus(uint32_t now) {
  static uint32_t previousUpdate = 0;
  static char old1[17] = {}, old2[17] = {};
  if (now - previousUpdate < 200) return;
  previousUpdate = now;
  const char *status = "Road open";
  if (!bootReady) status = "Starting...";
  else if (phase == Phase::Waiting) status = waitingForExit ? "Check track" : "Object detected";
  else if (phase == Phase::Confirmed) status = entryTimeout ? "Check IR Enter" : "Train detected";
  else if (phase == Phase::Crossing) status = exitTimeout ? "Check IR Exit" : "Train crossing";
  else if (!gateOpen(0) || !gateOpen(1)) status = "Road restricted";
  char row1[17], row2[17];
  snprintf(row1, sizeof(row1), "%-16.16s", status);
  if (sonar[0].cm >= 0 && sonarNear[0]) snprintf(row2, sizeof(row2), "Dist: %5.1f cm", sonar[0].cm);
  else if (phase != Phase::Idle && (now / 2000) % 2 == 0) snprintf(row2, sizeof(row2), "Dist: -- cm");
  else snprintf(row2, sizeof(row2), "A:%s B:%s", gateOpen(0) ? "Open" : "Shut", gateOpen(1) ? "Open" : "Shut");
  // Alternate warnings instead of hiding train status continuously.
  const char *names[] = {"US1", "US2", "US3", "Hall", "IR Enter", "IR Exit"};
  Health states[] = {sonar[0].health, sonar[1].health, sonar[2].health,
                     digitalHealth[0], digitalHealth[1], digitalHealth[2]};
  int active[6], count = 0;
  for (int i = 0; i < 6; ++i) if (states[i] != Health::Normal) active[count++] = i;
  if (count && (now / 2000) % 2 == 1) {
    int i = active[(now / 4000) % count];
    snprintf(row1, sizeof(row1), "%-16s", states[i] == Health::Suspect ? "SUSPECTED FAULT" : "SENSOR WARNING");
    snprintf(row2, sizeof(row2), "%s %s", names[i], i < 3 ? echoReasonText(sonar[i].reason) : "check");
  }
  char padded[17];
  snprintf(padded, sizeof(padded), "%-16.16s", row2);
  if (strcmp(row1, old1) || strcmp(padded, old2)) {
    Serial.printf("%s | %s\n", row1, padded);
    if (lcdReady) {
      lcd.setCursor(0, 0); lcd.print(row1);
      lcd.setCursor(0, 1); lcd.print(padded);
    }
    memcpy(old1, row1, 17); memcpy(old2, padded, 17);
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(IR_ENTER, INPUT_PULLUP); pinMode(IR_EXIT, INPUT_PULLUP);
  pinMode(HALL, INPUT_PULLUP); pinMode(BUTTON, INPUT_PULLUP);
  for (int i = 0; i < 3; ++i) {
    pinMode(TRIG[i], OUTPUT); digitalWrite(TRIG[i], LOW);
    pinMode(ECHO[i], INPUT_PULLDOWN);
  }
  if (!attachPwm(0, 50, 16) || !attachPwm(1, 50, 16) ||
      !attachPwm(BUZZER_CHANNEL, 2000, 8)) {
    Serial.println("PWM setup failed");
    while (true) delay(1000);
  }
  writePwm(BUZZER_CHANNEL, 0);
  bootAt = millis(); updateOutputs(bootAt);
  Wire.begin(SDA_PIN, SCL_PIN);
  lcdReady = lcd.begin(16, 2) == 0;
  if (lcdReady) lcd.backlight();
  telemetryQueue = xQueueCreate(1, sizeof(CrossingSnapshot));
  commandQueue = xQueueCreate(4, sizeof(Command));
  if (!telemetryQueue || !commandQueue ||
      xTaskCreate(mqttTask, "crossing-mqtt", 8192, nullptr, 1, nullptr) != pdPASS) {
    if (telemetryQueue) vQueueDelete(telemetryQueue);
    if (commandQueue) vQueueDelete(commandQueue);
    telemetryQueue = commandQueue = nullptr;
    Serial.println("MQTT task unavailable; local control continues.");
  }
}
void loop() {
  bool approach = readSonarEvent(millis());
  uint32_t now = millis();
  hallInput.sample(digitalRead(HALL) == LOW, now, DIGITAL_FILTER_MS);
  entryInput.sample(digitalRead(IR_ENTER) == LOW, now, DIGITAL_FILTER_MS);
  exitInput.sample(digitalRead(IR_EXIT) == LOW, now, DIGITAL_FILTER_MS);
  buttonInput.sample(digitalRead(BUTTON) == LOW, now, BUTTON_FILTER_MS);
  if (!bootReady && now - bootAt >= BOOT_SETTLE_MS) bootReady = true;
  updateCrossing(now, approach);
  updateButton();
  applyCommand(now);
  if (testingBuzzer && (!canOpen() || now - buzzerStartedAt >= 2000)) testingBuzzer = false;
  updateOutputs(now);
  showStatus(now);
  static uint32_t lastSnapshot = 0;
  if (telemetryQueue && now - lastSnapshot >= 50) {
    lastSnapshot = now;
    CrossingSnapshot state{};
    state.phase = phase; state.gate1Open = gateOpen(0); state.gate2Open = gateOpen(1);
    state.hall = hallInput.stable; state.entry = entryInput.stable; state.exitActive = exitInput.stable;
    state.entryWithoutHall = entryWithoutHall; state.waitingForExit = waitingForExit;
    state.buzzer = alarmRequested(); state.manualCloseA = manualClose[0]; state.manualCloseB = manualClose[1];
    state.stamp = now; state.commandStamp = commandStamp; state.commandResult = commandResult;
    state.entryTimeout = entryTimeout; state.exitTimeout = exitTimeout;
    for (int i = 0; i < 3; ++i) {
      state.near[i] = sonarNear[i];
      state.distanceMm[i] = sonar[i].cm < 0 ? -1 : int(sonar[i].cm * 10 + 0.5f);
      state.health[i] = static_cast<uint8_t>(sonar[i].health);
      state.health[i+3] = static_cast<uint8_t>(digitalHealth[i]);
      state.echoReason[i] = static_cast<uint8_t>(sonar[i].reason);
    }
    xQueueOverwrite(telemetryQueue, &state);
  }
}
