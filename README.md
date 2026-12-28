# ESP32 Hand Rehabilitation Glove

**Five finger sensors · assessment and timed bench motion**

Educational assistive-technology prototype that distinguishes movement assessment from a timed servo-motion sequence. Designed as a bench research system, not a therapy or clinical device.

[**Open the interactive browser preview →**](https://boodybo.github.io/esp32-hand-rehab-glove/) · [Preview source](docs/index.html)

> **Browser preview only.** It does not communicate with physical hardware.

## What this project demonstrates

- Five sensor inputs for per-finger bend state and motion counts.
- Assessment start/stop, session summary and history.
- Separate timed servo target/motion sequence.
- ESP32 local web interface exposes modes, status and session detail.

## Firmware overview

```text
Bend inputs → updateSensors() → assessment counters → session history
                                       ↓
                                 local dashboard
                           timed motion → servo output
```

- [`Hand_Rehab_ESP32/Hand_Rehab_ESP32.ino`](Hand_Rehab_ESP32/Hand_Rehab_ESP32.ino)

## Scope and hardware requirements

A research/educational prototype that samples five finger bend sensors, counts repeated finger movement in assessment mode, and drives a timed servo sequence in therapy mode. The ESP32 serves a local web interface with mode switching and session history.

## Firmware
Open Hand_Rehab_ESP32/Hand_Rehab_ESP32.ino in Arduino IDE with the ESP32 Arduino board package and ESP32Servo library. WiFi and WebServer are included with the ESP32 board package. The servo signal uses GPIO18; refer to the sensorPins array for the exact five inputs. Supply the servo from an appropriately rated source with common ground. The access point uses intentionally generic placeholder credentials; change them before use.

## Safety and limitations
This is a non-certified prototype, not a medical device or treatment recommendation. Do not use it on a person without independent safety verification and professional supervision. Test sensors and actuator motion on a bench fixture first, with mechanical movement limited and an independent means to remove power. No personal test/session data or patient media are included.

This code is based on the newer local sketch dated 4 December 2026, with access-point credentials replaced. Compiled successfully with Arduino CLI for the classic ESP32 Dev Module (Arduino-ESP32 core 3.3.8). Not hardware-tested or flashed in this preparation pass.

## Browser demonstration

Open docs/index.html in a modern browser for a standalone demonstration with fabricated sample readings. The demo replaces device API calls with a local mock and blocks network connections via browser Content Security Policy. Controls change simulation state only and cannot operate hardware; no session data is collected or transmitted. JavaScript parsing and simulated routes were tested using Node.js. The demo is also available on GitHub Pages.
