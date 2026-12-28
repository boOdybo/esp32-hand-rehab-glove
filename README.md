# ESP32 Hand Rehabilitation Glove Prototype

A research/educational prototype that samples five finger bend sensors, counts repeated finger movement in assessment mode, and drives a timed servo sequence in therapy mode. The ESP32 serves a local web interface with mode switching and session history.

## Firmware
Open Hand_Rehab_ESP32/Hand_Rehab_ESP32.ino in Arduino IDE with the ESP32 Arduino board package and ESP32Servo library. WiFi and WebServer are included with the ESP32 board package. The servo signal uses GPIO18; refer to the sensorPins array for the exact five inputs. Supply the servo from an appropriately rated source with common ground. The access point uses intentionally generic placeholder credentials; change them before use.

## Safety and limitations
This is a non-certified prototype, not a medical device or treatment recommendation. Do not use it on a person without independent safety verification and professional supervision. Test sensors and actuator motion on a bench fixture first, with mechanical movement limited and an independent means to remove power. No personal test/session data or patient media are included.

This code is based on the newer local sketch dated 4 December 2026, with access-point credentials replaced. Compiled successfully with Arduino CLI for the classic ESP32 Dev Module (Arduino-ESP32 core 3.3.8). Not hardware-tested or flashed in this preparation pass.

## Interactive simulation

[Open the verified GitHub Pages simulation](https://boodybo.github.io/esp32-hand-rehab-glove/)

Open docs/index.html in a modern browser for a standalone demonstration with fabricated sample readings. The demo replaces device API calls with a local mock and blocks network connections via browser Content Security Policy. Controls change simulation state only and cannot operate hardware; no session data is collected or transmitted. JavaScript parsing and simulated routes were tested using Node.js. The demo is also available on GitHub Pages.
