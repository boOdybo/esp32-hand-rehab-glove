# ESP32 Hand Rehabilitation Glove

![Technical overview: Hand Rehabilitation Glove](readme-assets/overview.svg)

**Five finger sensors · assessment and timed bench motion**

Educational assistive-technology prototype that distinguishes movement assessment from a timed servo-motion sequence. Designed as a bench research system, not a therapy or clinical device.

[**Open the interactive browser preview →**](https://boodybo.github.io/esp32-hand-rehab-glove/) · [Preview source](docs/index.html)

> [!NOTE]
> **Browser preview only.** It does not communicate with physical hardware.

## 01 · System flow

Assessment and timed motion are separate firmware paths. Session data and actuator state are exposed through the local browser interface.

```mermaid
flowchart LR
    A["Five bend sensors"]:::input
    B["updateSensors()"]:::logic
    C["Assessment session"]:::logic
    D["Per-finger counts / session history"]:::data
    E["Mode and start/stop requests"]:::input
    F["Timed motion state machine"]:::logic
    G["Servo bench output"]:::output
    H["Local status / history UI"]:::output
    A --> B
    B --> C
    C --> D
    D --> H
    E --> C
    E --> F
    F --> G
    F --> H
    classDef input fill:#123E43,stroke:#2DD4BF,color:#E6FFFB,stroke-width:2px
    classDef logic fill:#173C62,stroke:#60A5FA,color:#EFF6FF,stroke-width:2px
    classDef data fill:#553E20,stroke:#F59E0B,color:#FFF7DB,stroke-width:2px
    classDef output fill:#184A36,stroke:#4ADE80,color:#ECFDF5,stroke-width:2px
    classDef guard fill:#334155,stroke:#94A3B8,color:#F1F5F9,stroke-width:2px
```

**Color key:** Teal = input · Blue = processing · Amber = settings/storage · Green = output · Slate = constraints

## 02 · Timed motion flow

Timed bench sequence from updateTherapy(); it is not treatment guidance or a validated rehabilitation protocol.

```mermaid
flowchart TD
    A["Start timed session"]:::input
    B{"Session time expired?"}:::logic
    C["Stop motion"]:::guard
    D["Move toward closed target"]:::logic
    E["Hold closed"]:::logic
    F["Move toward open target"]:::logic
    G["Hold open / count cycle"]:::logic
    A --> B
    B -->|Yes| C
    B -->|No| D
    D --> E
    E --> F
    F --> G
    G --> B
    classDef input fill:#123E43,stroke:#2DD4BF,color:#E6FFFB,stroke-width:2px
    classDef logic fill:#173C62,stroke:#60A5FA,color:#EFF6FF,stroke-width:2px
    classDef data fill:#553E20,stroke:#F59E0B,color:#FFF7DB,stroke-width:2px
    classDef output fill:#184A36,stroke:#4ADE80,color:#ECFDF5,stroke-width:2px
    classDef guard fill:#334155,stroke:#94A3B8,color:#F1F5F9,stroke-width:2px
```

**Source files**

- [`Hand_Rehab_ESP32/Hand_Rehab_ESP32.ino`](Hand_Rehab_ESP32/Hand_Rehab_ESP32.ino)

## 03 · What this project demonstrates

- Five sensor inputs for per-finger bend state and motion counts.
- Assessment start/stop, session summary and history.
- Separate timed servo target/motion sequence.
- ESP32 local web interface exposes modes, status and session detail.

## 04 · Scope and hardware requirements

A research/educational prototype that samples five finger bend sensors, counts repeated finger movement in assessment mode, and drives a timed servo sequence in therapy mode. The ESP32 serves a local web interface with mode switching and session history.

## 05 · Firmware
Open Hand_Rehab_ESP32/Hand_Rehab_ESP32.ino in Arduino IDE with the ESP32 Arduino board package and ESP32Servo library. WiFi and WebServer are included with the ESP32 board package. The servo signal uses GPIO18; refer to the sensorPins array for the exact five inputs. Supply the servo from an appropriately rated source with common ground. The access point uses intentionally generic placeholder credentials; change them before use.

## 06 · Safety and limitations
This is a non-certified prototype, not a medical device or treatment recommendation. Do not use it on a person without independent safety verification and professional supervision. Test sensors and actuator motion on a bench fixture first, with mechanical movement limited and an independent means to remove power. No personal test/session data or patient media are included.

This code is based on the newer local sketch dated 4 December 2026, with access-point credentials replaced. Compiled successfully with Arduino CLI for the classic ESP32 Dev Module (Arduino-ESP32 core 3.3.8). Not hardware-tested or flashed in this preparation pass.

## 07 · Browser demonstration

Open docs/index.html in a modern browser for a standalone demonstration with fabricated sample readings. The demo replaces device API calls with a local mock and blocks network connections via browser Content Security Policy. Controls change simulation state only and cannot operate hardware; no session data is collected or transmitted. JavaScript parsing and simulated routes were tested using Node.js. The demo is also available on GitHub Pages.
