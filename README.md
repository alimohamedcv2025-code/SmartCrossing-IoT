# SmartCrossing IoT — Smart Railway Crossing System

An educational Internet of Things (IoT) prototype that simulates an automated railway level crossing using an ESP32, multiple sensors, two road barriers, a local LCD and alarm, and a real-time web dashboard.

**Live dashboard:** [SmartCrossing Control Center](https://smartcrossing.vercel.app/)

> This is a tabletop university prototype, not a certified railway safety system. Do not use it to operate a real crossing or protect road users.

## 1. Project objective

The system detects an approaching object, distinguishes a train using a magnetic sensor or track-entry event, controls the barriers on both road lanes, and keeps them closed while a confirmed train occupies the crossing. The ESP32 performs the physical control locally. Through the Internet, an operator can monitor sensor readings, view the current operating phase, receive diagnostic alerts, and request permitted manual actions.

The design combines embedded systems, electronics, wireless networking, MQTT messaging, cloud hosting, web development, and optional database archiving.

## 2. Hardware components

| Component | Quantity | Function |
|---|---:|---|
| ESP32 DevKit V1 | 1 | Central embedded controller, Wi-Fi and local logic |
| HC-SR04 ultrasonic sensor | 3 | Train approach, road lane A and road lane B |
| Hall-effect sensor | 1 | Magnetic confirmation of the model train |
| IR obstacle sensors | 2 | Track entry and exit detection |
| SG90 servo motor | 2 | Independently control the two road barriers |
| I2C LCD (16 × 2) | 1 | Local system status, distance, gate status and faults |
| Passive buzzer | 1 | Audible approach and crossing warnings |
| Push button | 1 | Local manual-close/release request |
| Magnet | 1 or more | Mounted on the model train to trigger the Hall sensor |
| Regulated power supply, resistors, breadboard and jumper wires | As needed | Distribute power, ground and compatible signal levels |

The model has a railway track, a road crossing with two lanes, entry/exit sensors around the track, and a separate ultrasonic sensor facing each road lane.

## 3. ESP32 wiring

GPIO numbers refer to the classic ESP32 DevKit V1, as defined in the current firmware.

| Device | Signal | ESP32 GPIO |
|---|---|---:|
| Ultrasonic 1 — train approach | TRIG | 5 |
| Ultrasonic 1 — train approach | ECHO | 4 |
| Ultrasonic 2 — road lane A | TRIG | 19 |
| Ultrasonic 2 — road lane A | ECHO | 18 |
| Ultrasonic 3 — road lane B | TRIG | 13 |
| Ultrasonic 3 — road lane B | ECHO | 12 |
| Hall-effect sensor | OUT | 25 |
| IR entry | OUT | 15 |
| IR exit | OUT | 2 |
| Servo A | PWM signal | 23 |
| Servo B | PWM signal | 26 |
| LCD I2C | SDA | 21 |
| LCD I2C | SCL | 22 |
| Passive buzzer | Control | 32 |
| Push button | Input | 27 |

### Power and electrical integration

- The sensors, LCD and servos require a suitable regulated supply for their specific modules. Use a properly rated external supply for the servos rather than drawing their operating current from an ESP32 GPIO.
- Connect the grounds of the ESP32, sensor modules and external logic/servo supply together.
- The classic ESP32 uses 3.3 V logic. A 5 V HC-SR04 Echo output must be reduced to a compatible input level using suitable level shifting. Check the other modules' signal voltage and the LCD I2C pull-ups as well.
- The Hall, IR and button inputs are configured with pull-ups and are interpreted as active LOW. Verify the actual sensor outputs and module variants before connecting them.
- GPIO2, GPIO12 and GPIO15 are ESP32 boot-strapping pins. Ensure connected modules do not interfere with boot or upload.
- Calibrate both servos with their arms unloaded before fitting the barriers; the physical arms must move freely. The firmware uses mirrored pulse limits.

## 4. Overall system architecture

```mermaid
flowchart LR
    U["3 Ultrasonic sensors"] --> ESP["ESP32 local controller"]
    H["Hall effect sensor"] --> ESP
    IR["IR entry and exit"] --> ESP
    BTN["Push button"] --> ESP
    ESP --> G["Servo A and B"]
    ESP --> LCD["16x2 I2C LCD"]
    ESP --> B["Passive buzzer"]
    ESP <-->|"Wi-Fi / MQTT over TLS"| MQTT["EMQX Cloud MQTT broker"]
    MQTT <-->|"MQTT over secure WebSocket"| WEB["Vercel web dashboard"]
    MQTT --> LOG["Optional laptop Python logger"]
    LOG --> DB["Local SQLite database"]
    LOG --> ARC["JSONL archives"]
    LOG --> CLOUD["Optional Supabase archive"]
```

The local crossing logic does not rely on the browser or cloud server. The MQTT broker transports messages between independent clients. Vercel serves the dashboard frontend; it does not directly control GPIO or act as the MQTT broker.

## 5. Firmware and operating logic

The firmware uses an event-driven state machine rather than a single blocking delay. Ultrasonic measurements are scheduled across the three modules, digital inputs are filtered, and a separate FreeRTOS task handles Wi-Fi and MQTT. The main control loop continues to update the model even when cloud communication is unavailable.

| Phase | Description | Barrier behavior |
|---|---|---|
| Idle | No accepted train approach | Both barriers normally open unless manually held closed |
| Waiting | Ultrasonic 1 detects an approach | Normally closed; each lane may temporarily open independently for a detected car when track inputs remain clear |
| Confirmed | Hall sensor confirms a train during the confirmation window | Both barriers closed; wait for IR entry |
| Crossing | Train is detected at track entry or a confirmed train reaches exit | Both barriers stay closed until an exit event is seen and the track inputs clear |

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Waiting : Valid approach detection
    Waiting --> Confirmed : Hall rising event
    Waiting --> Crossing : IR entry event without Hall
    Waiting --> Idle : 15 s timeout and clear track inputs
    Confirmed --> Crossing : IR entry
    Confirmed --> Crossing : Exit event with missed entry
    Crossing --> Idle : Exit seen and track clear for 800 ms
```

### Operating scenarios

1. **Normal traffic:** in Idle, both barriers normally remain open for road traffic.
2. **Approach detected:** Ultrasonic 1 starts a 15-second confirmation window. The buzzer gives a warning and the logic temporarily restricts road access.
3. **Vehicle passage before train confirmation:** in Waiting, Ultrasonic 2 and 3 allow their corresponding barrier to open independently for a detected vehicle when the track is clear. Once the vehicle clears and the configured grace interval ends, that barrier closes again. Multiple vehicle detections can repeat this cycle.
4. **Confirmed train:** a new Hall activation inside the confirmation window immediately changes the state to Confirmed. Both road barriers close and normal vehicle-passage logic is suspended.
5. **Missed Hall signal:** a new IR entry event inside the confirmation window confirms a crossing even without Hall; the system reports a Hall warning.
6. **False approach:** if the confirmation window expires without a train event and the Hall/entry/exit inputs are clear, the system returns to Idle. Unexpected active track signals prevent this automatic release.
7. **Train departure:** after a confirmed train has entered, IR exit must be detected, followed by clear raw and filtered Hall, IR entry and IR exit inputs for 800 ms. Only then does the state return to Idle.
8. **Missed entry/exit or long-active input:** diagnostic timeout or stuck-input flags are raised, and the occupied crossing is not automatically released based solely on elapsed time.

### Selected timing and calibration values

| Setting | Value |
|---|---:|
| Approach / lane detection threshold | 12 cm |
| Distance hysteresis | 2 cm |
| Ultrasonic ping slot | 50 ms |
| Train confirmation window | 15 s |
| Vehicle-clear grace interval | 600 ms |
| Track-clear interval after exit | 800 ms |
| Confirmed-entry warning timeout | 20 s |
| Crossing-exit warning timeout | 30 s |
| Digital input filter | 15 ms |
| Button debounce | 40 ms |
| Initial boot settling time | 400 ms |
| Telemetry publication interval | Approx. 1 s |
| Maximum accepted command age | 3 s |

These are firmware configuration values for the tabletop model, not real-world railway timing requirements.

## 6. Sensor diagnostics and fault detection

The ultrasonic software distinguishes a valid echo, a clear/no-target condition, no signal, an Echo line stuck HIGH, an out-of-range reading and unstable readings. It uses consecutive failure and recovery observations and recent measurement history to classify the sensor health as Normal, Warning or Suspected fault.

The Hall and IR inputs are monitored for unusually long active signals, missed entry/exit events and evidence of inconsistent detection. An active digital signal lasting 60 seconds triggers a suspected fault. Diagnostic status is reported through the LCD and MQTT telemetry.

| Dashboard label | Meaning |
|---|---|
| Normal | No currently raised sensor-health warning; not proof that wiring is functional |
| Warning | The firmware detected an abnormal or inconsistent observation |
| Suspected fault | Repeated failure or a suspicious condition was detected |
| Unavailable | No valid numeric distance is currently available |
| Stuck HIGH | The Echo signal did not return LOW within the expected interval |

A suspected fault is a software inference. A disconnected digital sensor, for example, can look identical to an inactive sensor. The project does not directly measure sensor supply voltage or every possible physical failure.

## 7. Internet connection

The ESP32 connects to a Wi-Fi network in station mode. A mobile hotspot with mobile data and a 2.4 GHz Wi-Fi network can be used for the prototype. The laptop can join the same hotspot, but the dashboard does not require the laptop and ESP32 to remain on the same local network.

1. Configure the Wi-Fi SSID and password locally.
2. The ESP32 connects to Wi-Fi and obtains network access.
3. NTP synchronizes the device clock for TLS certificate validation.
4. The ESP32 creates an encrypted MQTT connection to the EMQX endpoint.
5. If the connection drops, it attempts reconnection while the local model logic continues.

No port forwarding or fixed local IP address is needed for this outbound cloud connection.

## 8. MQTT and cloud communication

**EMQX Cloud** is the message broker. The ESP32 publishes its current state and subscribes to remote commands. The web dashboard and optional logger subscribe to the same state topic, using their own credentials.

| Client | Transport | Port / path |
|---|---|---|
| ESP32 | MQTT over TLS | 8883 |
| Dashboard browser | MQTT over secure WebSocket (WSS) | 8084, /mqtt |
| Optional Python logger | MQTT over TLS | 8883 |

The firmware validates the broker certificate using a CA certificate and authenticates with a broker username and password.

| Topic | Direction | Purpose |
|---|---|---|
| `crossing/demo01/state` | ESP32 → broker → dashboard/logger | Live state and sensor telemetry |
| `crossing/demo01/command` | Dashboard → broker → ESP32 | Manual control requests |

Recommended broker authorization: the device publishes state and subscribes to commands; the operator subscribes to state and publishes commands; viewer and logger accounts subscribe to state only. Use separate credentials and deny unneeded access.

### Published JSON data

| Fields | Meaning |
|---|---|
| `phase`, `gate1`, `gate2`, `buzzer` | Operating phase and requested outputs |
| `hall`, `irEnter`, `irExit` | Filtered digital detections |
| `approachNear`, `lane1Near`, `lane2Near` | Ultrasonic proximity flags |
| `distanceMm` | Three distance readings in millimeters; -1 means unavailable |
| `sensorHealth` | Six health codes in order: sonar 1–3, Hall, IR entry, IR exit |
| `echoReason` | Three ultrasonic diagnostic reason codes |
| `entryWithoutHall`, `waitingForExit`, `entryTimeout`, `exitTimeout` | Transition and diagnostic flags |
| `manualCloseA`, `manualCloseB` | Manual-close flags |
| `session`, `stamp`, `commandStamp`, `commandResult` | Session token, device uptime timestamps and command acknowledgement |

State is published approximately once per second. The dashboard converts the millimeter distances to centimeters.

## 9. Live dashboard and manual control

The frontend is built with HTML, CSS and JavaScript and is hosted on Vercel:

**[Open SmartCrossing Dashboard](https://smartcrossing.vercel.app/)**

The dashboard connects directly to EMQX through a secure WebSocket. The operator enters the broker host, port, topic prefix and authorized credentials in Settings.

The latest dashboard V2.1 includes:

- Overview of the system phase, both barriers, alarms and connection status.
- Live sensor cards with distance, detection state, GPIO mapping and diagnostic explanations.
- A visual crossing model showing train-related phases and barrier commands.
- Manual operator controls and ESP32 acknowledgements.
- Event history and observational analytics.
- Active alerts, connection diagnostics and delayed/stale telemetry indications.
- Browser history export/import and a local archive-import workflow.

| Control | Firmware behavior |
|---|---|
| Close A / Close B | Manually hold the selected barrier closed |
| Open A / Open B | Release the manual close only when Idle and relevant inputs are clear |
| Auto A / Auto B | Return the selected barrier to its automatic logic |
| Test buzzer | Request a two-second buzzer test if the crossing is Idle and clear |

Commands include the current session and device timestamp. Stale, malformed, duplicate or wrong-session commands are rejected, and unsafe Open/Test actions are blocked by the ESP32. The dashboard also requires fresh telemetry and authorized operator mode. It does not automatically retry commands.

The dashboard labels telemetry Live within 3.5 seconds, Delayed from 3.5 to 15 seconds, and Device telemetry offline after 15 seconds without a valid packet. Control requests are disabled once data is older than 2 seconds. A live broker connection alone does not prove the ESP32 is sending fresh data.

The screen represents detected phases and requested servo positions, not measured geographic train position or verified barrier angle; the model has no independent position feedback.

## 10. Logging, storage and cloud archive

A separate optional Python logger was implemented to collect telemetry when the web dashboard is closed. It subscribes to the MQTT state topic and persists received readings to SQLite on the laptop. The latest logger supports V3 telemetry at roughly one-second samples while retaining compatibility with earlier data formats.

- **SQLite:** local persistent records.
- **JSONL:** archives completed six-hour UTC periods for export/import.
- **Supabase:** optional upload of completed prior UTC days to the `crossing_samples` table, using private connection settings and a database schema.
- **Browser event history:** stores observed events locally and supports exporting/importing them. The dashboard does not yet provide authenticated live queries against Supabase.

The logger must be running and connected to receive data. Messages missed while it is offline cannot be reconstructed. Supabase upload is optional and must be configured separately; continuous cloud collection is not claimed.

## 11. Technology stack

| Layer | Technology |
|---|---|
| Microcontroller | ESP32 DevKit V1 |
| Development | Arduino IDE, C++ / Arduino-ESP32 |
| Sensors and outputs | GPIO, PWM, I2C |
| Firmware libraries | PubSubClient 2.8, hd44780 by Bill Perry, WiFi, WiFiClientSecure, FreeRTOS |
| Networking | Wi-Fi, NTP, TLS, MQTT 3.1.1 |
| Message broker | EMQX Cloud |
| Dashboard | HTML, CSS, JavaScript, MQTT over WSS |
| Web hosting | Vercel |
| Optional data logging | Python, SQLite, JSONL |
| Optional cloud data storage | Supabase / PostgreSQL |
| Version control | Git and GitHub |

## 12. Firmware repository and how to run

This repository contains the latest model firmware, its connection-settings reference, this documentation, and Dashboard V2.1 source and tests in [dashboard/](dashboard/). The optional Python logger is maintained separately. The live dashboard link is above.

| File | Purpose |
|---|---|
| `SmartCrossingCloudfinal.ino` | ESP32 firmware |
| `Settings.example.h` | Connection-setting reference |
| `README.md` | Architecture, wiring and operation |
| `dashboard/src/` | Dashboard V2.1 web source (HTML, CSS and JavaScript) |
| `dashboard/tests/` | Dashboard core and integration tests |
| `dashboard/README.md` | Dashboard setup, operation and diagnostics |

1. Install Arduino IDE and the ESP32 board package. Choose the board configuration appropriate for your ESP32 DevKit.
2. Install **PubSubClient** and **hd44780** from the Library Manager.
3. Keep the sketch inside a folder named `SmartCrossingCloudfinal`.
4. The current committed sketch declares connection settings inline; `Settings.example.h` is a reference and is not included by the sketch as committed. Configure the Wi-Fi and MQTT values in a private local copy before uploading to the board. If refactoring to an external configuration header, remove the duplicate definitions and include that header instead.
5. Connect the ESP32 by USB, choose its serial port, compile and upload.
6. Open the Serial Monitor at 115200 baud. Confirm that `Cloud MQTT connected` appears when Wi-Fi, time synchronization and broker authentication succeed.
7. Open the dashboard and connect to the same MQTT topic prefix. Wait for fresh telemetry, then test sensors and operator controls on the tabletop model.

### Connection settings (no passwords)

| Parameter | Description |
|---|---|
| `WIFI_SSID` | Name of the local Wi-Fi or hotspot |
| `WIFI_PASSWORD` | Private Wi-Fi password |
| `MQTT_HOST` | EMQX broker hostname |
| `MQTT_USER` | Device MQTT account |
| `MQTT_PASSWORD` | Private MQTT account password |
| `MQTT_CA` | CA certificate matching the broker |
| `CROSSING_ROOT` | `crossing/demo01` by default |

Never publish real Wi-Fi passwords, MQTT credentials, Supabase keys or other secrets. Use placeholders in example files. If credentials have been committed publicly, rotate them and remove the exposed values from tracked files and repository history.

## 13. Testing and troubleshooting

| Test | Expected observation |
|---|---|
| Normal Idle | Both barriers normally open; no crossing alarm |
| Object at approach sensor | Waiting phase and warning buzzer |
| Vehicle at lane A/B during valid Waiting phase | Only the applicable barrier temporarily opens when track conditions permit |
| Hall event during confirmation window | Confirmed; both barriers closed |
| IR entry without Hall during the window | Crossing with Hall warning |
| IR exit followed by clear track | Both barriers return to automatic Idle behavior after 800 ms |
| Manual Close while live | Selected barrier requested closed |
| Manual Open during confirmed crossing | Rejected/blocked |
| Ultrasonic Echo stuck HIGH | Sensor health warning or suspected fault appears after confirmation |
| Internet loss | Dashboard becomes stale/offline; local logic continues |
| Reconnection | A new valid state packet restores live monitoring |

Development-time verification of the V3 logic and ultrasonic echo classifier passed in mock C++ tests. Seven JavaScript core/integration tests for Dashboard V2.1 also passed. These tests are simulations, not an independent hardware certification or proof that the deployed device has no faults.

If the dashboard shows Unavailable, test with a flat object within detection range, inspect the sensor wiring and supply, and check the Echo diagnostic reason. If the dashboard repeatedly switches between Live and Waiting, compare the broker connection, subscription status, last valid telemetry packet and ESP32 Serial Monitor to identify where the interruption occurs.

## 14. Project limitations and future improvements

- Add independently verified barrier position feedback and redundant safety-rated sensing.
- Improve physical fault detection with monitored sensor power and wiring.
- Introduce authenticated cloud-history access and an always-on logger if continuous archiving is required.
- Improve hardware calibration, enclosure and cable management.
- Continue testing sensor edge cases and recovery after network interruption.

This project demonstrates the complete educational IoT pipeline: physical sensing → embedded decisions → actuators and LCD → Internet connection → cloud MQTT messaging → real-time visualization and optional historical storage.
