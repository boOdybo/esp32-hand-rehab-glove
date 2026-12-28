/*
  Hand Assessment & Demonstration Therapy System
  Board: ESP32-WROOM-32 (classic ESP32)
  Sensors: 5 binary flex sensors on ADC1 pins
  Servo: SG90 on GPIO18

  Dependencies:
    - ESP32 board package by Espressif
    - ESP32Servo library

  Wi-Fi AP:
    SSID: Hand-Rehab-ESP32
    Password: 12345678
    URL: http://192.168.4.1

  Sensor logic:
    ADC reading >= SENSOR_BEND_THRESHOLD means BENT.
    Each finger's bend counter increments only on an EXTENDED -> BENT
    transition after the debounce interval.
*/

#include <WiFi.h>
#include <WebServer.h>
#include <ESP32Servo.h>


extern const char INDEX_HTML[] PROGMEM;
// ------------------------- Wi-Fi AP -------------------------

const char* AP_SSID = "Hand-Rehab-Demo";
const char* AP_PASSWORD = "CHANGE-THIS-DEMO-PASS";  // At least 8 characters

WebServer server(80);

// ------------------------- Hardware -------------------------

static const uint8_t FINGER_COUNT = 5;

const uint8_t sensorPins[FINGER_COUNT] = {
  32,  // Thumb
  33,  // Index
  34,  // Middle
  35,  // Ring
  36   // Little finger (VP)
};

const char* fingerNames[FINGER_COUNT] = {
  "thumb", "index", "middle", "ring", "little"
};

const uint8_t SERVO_PIN = 18;

Servo therapyServo;

// ------------------------- Sensor configuration -------------------------

// User reported readings close to 0 and 4095.
// Adjust this threshold if the measured values differ.
const int SENSOR_BEND_THRESHOLD = 2048;

// A state change must remain stable for this duration.
const uint32_t SENSOR_DEBOUNCE_MS = 30;

// Sample all sensors at this interval.
const uint32_t SENSOR_SAMPLE_MS = 10;

// Set true if your sensor's electrical polarity is reversed.
const bool BENT_WHEN_ADC_HIGH = true;

// ------------------------- Session storage -------------------------

const uint8_t MAX_SESSIONS = 10;

struct FingerLiveData {
  bool stableBent;
  bool candidateBent;
  uint32_t candidateSince;
  uint16_t bendCount;
};

struct FingerResult {
  uint16_t bends;
  bool finalBent;
};

struct AssessmentSession {
  uint32_t sessionId;
  uint32_t durationSeconds;
  uint32_t elapsedSeconds;
  uint8_t activeFingerCount;
  FingerResult fingers[FINGER_COUNT];
};

AssessmentSession sessions[MAX_SESSIONS];
uint8_t sessionCount = 0;
uint8_t nextSessionIndex = 0;
uint32_t nextSessionId = 1;

FingerLiveData fingerLive[FINGER_COUNT];

// ------------------------- System mode -------------------------

enum SystemMode : uint8_t {
  MODE_IDLE,
  MODE_ASSESSMENT,
  MODE_THERAPY
};

SystemMode currentMode = MODE_IDLE;

// ------------------------- Assessment state -------------------------

bool assessmentActive = false;
uint32_t assessmentStartMs = 0;
uint32_t assessmentDurationMs = 60000;
uint32_t lastSensorSampleMs = 0;

// ------------------------- Therapy state -------------------------

enum TherapyPhase : uint8_t {
  THERAPY_STOPPED,
  THERAPY_OPEN_HOLD,
  THERAPY_MOVING_TO_CLOSED,
  THERAPY_CLOSED_HOLD,
  THERAPY_MOVING_TO_OPEN
};

TherapyPhase therapyPhase = THERAPY_STOPPED;
bool therapyActive = false;

uint32_t therapyStartMs = 0;
uint32_t therapyDurationMs = 60000;

int therapyOpenAngle = 0;
int therapyClosedAngle = 90;

uint32_t therapyMoveDurationMs = 500;
uint32_t therapyHoldDurationMs = 1000;

int servoCurrentAngle = 0;
int servoTargetAngle = 0;
uint32_t servoLastStepMs = 0;
uint32_t servoStepIntervalMs = 15;
uint32_t therapyPhaseStartMs = 0;
uint32_t therapyCycles = 0;

// ------------------------- Utility functions -------------------------

bool readBentState(int rawValue) {
  bool highMeansBent = rawValue >= SENSOR_BEND_THRESHOLD;
  return BENT_WHEN_ADC_HIGH ? highMeansBent : !highMeansBent;
}

const char* modeName(SystemMode mode) {
  switch (mode) {
    case MODE_ASSESSMENT: return "assessment";
    case MODE_THERAPY:    return "therapy";
    default:              return "idle";
  }
}

void resetLiveFingerData() {
  uint32_t now = millis();

  for (uint8_t i = 0; i < FINGER_COUNT; i++) {
    int raw = analogRead(sensorPins[i]);
    bool currentBent = readBentState(raw);

    fingerLive[i].stableBent = currentBent;
    fingerLive[i].candidateBent = currentBent;
    fingerLive[i].candidateSince = now;
    fingerLive[i].bendCount = 0;
  }
}

uint8_t countActiveFingers() {
  uint8_t count = 0;

  for (uint8_t i = 0; i < FINGER_COUNT; i++) {
    if (fingerLive[i].bendCount > 0) {
      count++;
    }
  }

  return count;
}

// ------------------------- Assessment management -------------------------

void saveAssessmentSession() {
  if (!assessmentActive) return;

  uint32_t now = millis();
  uint32_t elapsedMs = now - assessmentStartMs;

  AssessmentSession session;
  session.sessionId = nextSessionId++;
  session.durationSeconds = assessmentDurationMs / 1000UL;
  session.elapsedSeconds = elapsedMs / 1000UL;
  session.activeFingerCount = countActiveFingers();

  for (uint8_t i = 0; i < FINGER_COUNT; i++) {
    session.fingers[i].bends = fingerLive[i].bendCount;
    session.fingers[i].finalBent = fingerLive[i].stableBent;
  }

  sessions[nextSessionIndex] = session;
  nextSessionIndex = (nextSessionIndex + 1) % MAX_SESSIONS;

  if (sessionCount < MAX_SESSIONS) {
    sessionCount++;
  }

  assessmentActive = false;
  currentMode = MODE_IDLE;

  Serial.printf(
    "Assessment session %lu saved. Active fingers: %u\n",
    (unsigned long)session.sessionId,
    session.activeFingerCount
  );
}

void startAssessment(uint32_t durationSeconds) {
  if (durationSeconds < 1) durationSeconds = 1;
  if (durationSeconds > 3600) durationSeconds = 3600;

  // Ensure the other mode is stopped first.
  if (therapyActive) {
    therapyActive = false;
    therapyPhase = THERAPY_STOPPED;
    therapyServo.detach();
  }

  assessmentDurationMs = durationSeconds * 1000UL;
  resetLiveFingerData();

  assessmentStartMs = millis();
  lastSensorSampleMs = assessmentStartMs;
  assessmentActive = true;
  currentMode = MODE_ASSESSMENT;

  Serial.printf("Assessment started for %lu seconds\n",
                (unsigned long)durationSeconds);
}

void stopAssessment() {
  if (assessmentActive) {
    saveAssessmentSession();
  }
}

void updateSensors() {
  if (!assessmentActive) return;

  uint32_t now = millis();
  if (now - lastSensorSampleMs < SENSOR_SAMPLE_MS) return;

  lastSensorSampleMs = now;

  for (uint8_t i = 0; i < FINGER_COUNT; i++) {
    int raw = analogRead(sensorPins[i]);
    bool measuredBent = readBentState(raw);

    if (measuredBent != fingerLive[i].candidateBent) {
      fingerLive[i].candidateBent = measuredBent;
      fingerLive[i].candidateSince = now;
    }

    if (fingerLive[i].candidateBent != fingerLive[i].stableBent) {
      if (now - fingerLive[i].candidateSince >= SENSOR_DEBOUNCE_MS) {
        bool previousState = fingerLive[i].stableBent;
        fingerLive[i].stableBent = fingerLive[i].candidateBent;

        // Count only a confirmed transition from extended to bent.
        if (!previousState && fingerLive[i].stableBent) {
          if (fingerLive[i].bendCount < 65535) {
            fingerLive[i].bendCount++;
          }
        }
      }
    }
  }

  if (now - assessmentStartMs >= assessmentDurationMs) {
    saveAssessmentSession();
  }
}

// ------------------------- Therapy management -------------------------

void setServoTarget(int angle, uint32_t now) {
  servoTargetAngle = constrain(angle, 0, 180);

  int distance = abs(servoTargetAngle - servoCurrentAngle);
  if (distance == 0) {
    servoStepIntervalMs = 15;
  } else {
    // Spread the movement across the configured movement duration.
    servoStepIntervalMs = therapyMoveDurationMs / (uint32_t)distance;
    if (servoStepIntervalMs < 1) servoStepIntervalMs = 1;
  }

  servoLastStepMs = now;
}

void startTherapy(
  uint32_t durationSeconds,
  int openAngle,
  int closedAngle,
  uint32_t moveMs,
  uint32_t holdMs
) {
  if (durationSeconds < 1) durationSeconds = 1;
  if (durationSeconds > 3600) durationSeconds = 3600;

  if (moveMs < 100) moveMs = 100;
  if (moveMs > 10000) moveMs = 10000;

  if (holdMs > 30000) holdMs = 30000;

  // Stop and save an assessment if one is running.
  if (assessmentActive) {
    saveAssessmentSession();
  }

  therapyDurationMs = durationSeconds * 1000UL;
  therapyOpenAngle = constrain(openAngle, 0, 180);
  therapyClosedAngle = constrain(closedAngle, 0, 180);
  therapyMoveDurationMs = moveMs;
  therapyHoldDurationMs = holdMs;

  therapyServo.setPeriodHertz(50);
  therapyServo.attach(SERVO_PIN, 500, 2400);

  servoCurrentAngle = therapyOpenAngle;
  servoTargetAngle = therapyOpenAngle;
  therapyServo.write(therapyOpenAngle);

  uint32_t now = millis();
  therapyStartMs = now;
  therapyPhaseStartMs = now;
  servoLastStepMs = now;
  therapyCycles = 0;

  therapyPhase = THERAPY_OPEN_HOLD;
  therapyActive = true;
  currentMode = MODE_THERAPY;

  Serial.println("Therapy demonstration started");
}

void stopTherapy() {
  if (!therapyActive) return;

  therapyActive = false;
  therapyPhase = THERAPY_STOPPED;
  currentMode = MODE_IDLE;

  // Detach to stop holding torque. The mechanism must be unloaded.
  therapyServo.detach();

  Serial.println("Therapy demonstration stopped");
}

void updateTherapy() {
  if (!therapyActive) return;

  uint32_t now = millis();

  if (now - therapyStartMs >= therapyDurationMs) {
    stopTherapy();
    return;
  }

  // Non-blocking servo movement: one degree per 15 ms.
  if (therapyPhase == THERAPY_MOVING_TO_CLOSED ||
      therapyPhase == THERAPY_MOVING_TO_OPEN) {

    if (now - servoLastStepMs >= servoStepIntervalMs) {
      servoLastStepMs = now;

      if (servoCurrentAngle < servoTargetAngle) {
        servoCurrentAngle++;
        therapyServo.write(servoCurrentAngle);
      } else if (servoCurrentAngle > servoTargetAngle) {
        servoCurrentAngle--;
        therapyServo.write(servoCurrentAngle);
      }

      if (servoCurrentAngle == servoTargetAngle) {
        if (therapyPhase == THERAPY_MOVING_TO_CLOSED) {
          therapyPhase = THERAPY_CLOSED_HOLD;
        } else {
          therapyPhase = THERAPY_OPEN_HOLD;
          therapyCycles++;
        }

        therapyPhaseStartMs = now;
      }
    }

    return;
  }

  if (therapyPhase == THERAPY_OPEN_HOLD) {
    if (now - therapyPhaseStartMs >= therapyHoldDurationMs) {
      therapyPhase = THERAPY_MOVING_TO_CLOSED;
      setServoTarget(therapyClosedAngle, now);
    }
  } else if (therapyPhase == THERAPY_CLOSED_HOLD) {
    if (now - therapyPhaseStartMs >= therapyHoldDurationMs) {
      therapyPhase = THERAPY_MOVING_TO_OPEN;
      setServoTarget(therapyOpenAngle, now);
    }
  }
}

// ------------------------- JSON helpers -------------------------

String boolJson(bool value) {
  return value ? "true" : "false";
}

String sessionToJson(const AssessmentSession& s) {
  String json;
  json.reserve(512);

  json += "{";
  json += "\"sessionId\":" + String(s.sessionId) + ",";
  json += "\"durationSeconds\":" + String(s.durationSeconds) + ",";
  json += "\"elapsedSeconds\":" + String(s.elapsedSeconds) + ",";
  json += "\"activeFingerCount\":" + String(s.activeFingerCount) + ",";
  json += "\"fingers\":{";

  for (uint8_t i = 0; i < FINGER_COUNT; i++) {
    json += "\"";
    json += fingerNames[i];
    json += "\":{";
    json += "\"bends\":" + String(s.fingers[i].bends) + ",";
    json += "\"finalBent\":" + boolJson(s.fingers[i].finalBent);
    json += "}";

    if (i < FINGER_COUNT - 1) json += ",";
  }

  json += "}}";
  return json;
}

int chronologicalSessionIndex(uint8_t position) {
  // position 0 means oldest session.
  if (sessionCount < MAX_SESSIONS) {
    return position;
  }

  return (nextSessionIndex + position) % MAX_SESSIONS;
}

String historyToJson() {
  String json;
  json.reserve(6000);

  json = "{\"count\":";
  json += String(sessionCount);
  json += ",\"sessions\":[";

  for (uint8_t i = 0; i < sessionCount; i++) {
    int index = chronologicalSessionIndex(i);
    json += sessionToJson(sessions[index]);

    if (i < sessionCount - 1) json += ",";
  }

  json += "]}";
  return json;
}

String statusToJson() {
  String json;
  json.reserve(1200);

  uint32_t now = millis();

  json = "{";
  json += "\"mode\":\"";
  json += modeName(currentMode);
  json += "\",";

  json += "\"assessmentActive\":";
  json += boolJson(assessmentActive);
  json += ",";

  json += "\"therapyActive\":";
  json += boolJson(therapyActive);
  json += ",";

  json += "\"sessionCount\":";
  json += String(sessionCount);
  json += ",";

  json += "\"fingers\":{";

  for (uint8_t i = 0; i < FINGER_COUNT; i++) {
    int raw = analogRead(sensorPins[i]);
    bool bent = readBentState(raw);

    json += "\"";
    json += fingerNames[i];
    json += "\":{";
    json += "\"raw\":" + String(raw) + ",";
    json += "\"bent\":" + boolJson(bent) + ",";
    json += "\"bendCount\":" + String(fingerLive[i].bendCount);
    json += "}";

    if (i < FINGER_COUNT - 1) json += ",";
  }

  json += "},";

  if (assessmentActive) {
    uint32_t elapsed = now - assessmentStartMs;
    uint32_t remaining = elapsed >= assessmentDurationMs
      ? 0
      : (assessmentDurationMs - elapsed) / 1000UL;

    json += "\"assessmentRemainingSeconds\":";
    json += String(remaining);
    json += ",";
  } else {
    json += "\"assessmentRemainingSeconds\":0,";
  }

  if (therapyActive) {
    uint32_t elapsed = now - therapyStartMs;
    uint32_t remaining = elapsed >= therapyDurationMs
      ? 0
      : (therapyDurationMs - elapsed) / 1000UL;

    json += "\"therapyRemainingSeconds\":";
    json += String(remaining);
    json += ",";
  } else {
    json += "\"therapyRemainingSeconds\":0,";
  }

  json += "\"therapyCycles\":";
  json += String(therapyCycles);
  json += ",";
  json += "\"therapyPhase\":";
  json += String((int)therapyPhase);
  json += "}";

  return json;
}

// ------------------------- HTTP handlers -------------------------

void sendJson(const String& json, int statusCode = 200) {
  server.sendHeader("Cache-Control", "no-store");
  server.send(statusCode, "application/json; charset=utf-8", json);
}

void handleRoot() {
  server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
}

void handleStatus() {
  sendJson(statusToJson());
}

void handleHistory() {
  sendJson(historyToJson());
}

void handleSessionDetail() {
  if (!server.hasArg("id")) {
    sendJson("{\"error\":\"missing_id\"}", 400);
    return;
  }

  uint32_t requestedId = (uint32_t)server.arg("id").toInt();

  for (uint8_t i = 0; i < sessionCount; i++) {
    int index = chronologicalSessionIndex(i);

    if (sessions[index].sessionId == requestedId) {
      sendJson(sessionToJson(sessions[index]));
      return;
    }
  }

  sendJson("{\"error\":\"session_not_found\"}", 404);
}

void handleSetMode() {
  if (!server.hasArg("value")) {
    sendJson("{\"error\":\"missing_mode\"}", 400);
    return;
  }

  String requestedMode = server.arg("value");
  requestedMode.toLowerCase();

  if (requestedMode == "assessment") {
    if (therapyActive) stopTherapy();
    currentMode = MODE_ASSESSMENT;
    sendJson("{\"ok\":true,\"mode\":\"assessment_ready\"}");
    return;
  }

  if (requestedMode == "therapy") {
    if (assessmentActive) stopAssessment();
    currentMode = MODE_THERAPY;
    sendJson("{\"ok\":true,\"mode\":\"therapy_ready\"}");
    return;
  }

  if (requestedMode == "idle") {
    if (assessmentActive) stopAssessment();
    if (therapyActive) stopTherapy();
    currentMode = MODE_IDLE;
    sendJson("{\"ok\":true,\"mode\":\"idle\"}");
    return;
  }

  sendJson("{\"error\":\"invalid_mode\"}", 400);
}

void handleAssessmentStart() {
  if (therapyActive) {
    sendJson("{\"error\":\"therapy_running\"}", 409);
    return;
  }

  uint32_t duration = server.hasArg("duration")
    ? (uint32_t)server.arg("duration").toInt()
    : 60;

  startAssessment(duration);
  sendJson("{\"ok\":true,\"message\":\"assessment_started\"}");
}

void handleAssessmentStop() {
  if (assessmentActive) {
    stopAssessment();
  }

  sendJson("{\"ok\":true,\"message\":\"assessment_stopped\"}");
}

void handleTherapyStart() {
  if (assessmentActive) {
    sendJson("{\"error\":\"assessment_running\"}", 409);
    return;
  }

  uint32_t duration = server.hasArg("duration")
    ? (uint32_t)server.arg("duration").toInt()
    : 60;

  int openAngle = server.hasArg("open")
    ? server.arg("open").toInt()
    : 0;

  int closedAngle = server.hasArg("closed")
    ? server.arg("closed").toInt()
    : 90;

  uint32_t moveMs = server.hasArg("moveMs")
    ? (uint32_t)server.arg("moveMs").toInt()
    : 500;

  uint32_t holdMs = server.hasArg("holdMs")
    ? (uint32_t)server.arg("holdMs").toInt()
    : 1000;

  startTherapy(duration, openAngle, closedAngle, moveMs, holdMs);
  sendJson("{\"ok\":true,\"message\":\"therapy_started\"}");
}

void handleTherapyStop() {
  stopTherapy();
  sendJson("{\"ok\":true,\"message\":\"therapy_stopped\"}");
}

void handleNotFound() {
  sendJson("{\"error\":\"not_found\"}", 404);
}

// ------------------------- Web page -------------------------

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Hand Motion System</title>
<style>
:root {
  --bg:#f4f6f8; --card:#fff; --text:#17212b; --muted:#687582;
  --line:#e3e8ed; --green:#168653; --red:#c43d3d; --blue:#2463a6;
  --soft:#eef3f7;
}
* { box-sizing:border-box; }
body {
  margin:0; background:var(--bg); color:var(--text);
  font-family:Arial,Helvetica,sans-serif;
}
header {
  background:#fff; border-bottom:1px solid var(--line);
  padding:18px max(16px,calc((100% - 1100px)/2));
}
header h1 { margin:0 0 5px; font-size:21px; }
header p { margin:0; color:var(--muted); font-size:13px; }
main { max-width:1100px; margin:22px auto; padding:0 14px 35px; }
.card {
  background:var(--card); border:1px solid var(--line);
  border-radius:13px; padding:17px; margin-bottom:15px;
}
h2 { margin:0 0 14px; font-size:17px; }
h3 { margin:0 0 10px; font-size:14px; }
.modebar { display:flex; gap:9px; flex-wrap:wrap; }
button {
  border:0; border-radius:8px; padding:11px 15px;
  font-weight:600; cursor:pointer; background:var(--soft); color:var(--text);
}
button.primary { background:var(--blue); color:#fff; }
button.green { background:var(--green); color:#fff; }
button.danger { background:var(--red); color:#fff; }
button:disabled { opacity:.45; cursor:not-allowed; }
.statusline { display:flex; gap:9px; align-items:center; flex-wrap:wrap; }
.dot { width:9px; height:9px; border-radius:50%; display:inline-block; background:#9aa5af; }
.dot.on { background:var(--green); }
.muted { color:var(--muted); font-size:13px; }
.grid { display:grid; grid-template-columns:repeat(auto-fit,minmax(155px,1fr)); gap:10px; }
.finger {
  border:1px solid var(--line); border-radius:10px; padding:13px;
}
.finger .name { font-weight:700; margin-bottom:8px; }
.state { font-size:13px; font-weight:700; }
.bent { color:#b36a12; }
.extended { color:var(--green); }
.raw { color:var(--muted); font-size:12px; margin-top:5px; }
.count { font-size:23px; font-weight:700; margin-top:8px; }
.controls {
  display:grid; grid-template-columns:repeat(auto-fit,minmax(145px,1fr));
  gap:12px; margin:12px 0;
}
label { display:block; color:var(--muted); font-size:12px; margin-bottom:5px; }
input {
  width:100%; border:1px solid var(--line); border-radius:7px;
  padding:10px; font-size:14px; background:#fff; color:var(--text);
}
.actions { display:flex; gap:8px; flex-wrap:wrap; margin-top:12px; }
.metric { background:var(--soft); padding:12px; border-radius:9px; }
.metric strong { display:block; font-size:22px; margin-top:4px; }
.tablewrap { overflow-x:auto; }
table { width:100%; border-collapse:collapse; min-width:690px; font-size:13px; }
th,td { text-align:left; padding:11px 9px; border-bottom:1px solid var(--line); white-space:nowrap; }
th { color:var(--muted); font-weight:600; background:#fafbfc; }
tr[data-id] { cursor:pointer; }
tr[data-id]:hover { background:#f7f9fb; }
.hidden { display:none; }
.notice { font-size:13px; color:var(--muted); line-height:1.5; }
.pill { display:inline-block; padding:4px 8px; border-radius:20px; background:var(--soft); font-size:12px; }
@media(max-width:600px) {
  header h1 { font-size:18px; }
  main { margin-top:13px; }
  .card { padding:14px; }
}
</style>
</head>
<body>
<header>
  <h1>Hand Motion Monitoring System</h1>
  <p>ESP32 local control panel · Assessment and demonstration therapy</p>
</header>

<main>
  <section class="card">
    <div class="statusline" style="justify-content:space-between">
      <h2 style="margin:0">System Control</h2>
      <span class="pill" id="connection">Connecting...</span>
    </div>
    <p class="muted">Select one operating mode. Assessment and therapy cannot run simultaneously.</p>
    <div class="modebar">
      <button id="modeAssessment" class="primary" onclick="selectMode('assessment')">Assessment Mode</button>
      <button id="modeTherapy" onclick="selectMode('therapy')">Therapy Mode</button>
      <button onclick="selectMode('idle')">Idle / Stop</button>
    </div>
    <p class="notice" id="modeText">Current mode: Idle</p>
  </section>

  <section class="card">
    <h2>Finger Sensors</h2>
    <div class="grid" id="fingerGrid"></div>
    <p class="notice">Each finger is evaluated independently. A bend is counted only after a stable extended-to-bent transition. Returning to extended is required before the next bend can be counted.</p>
  </section>

  <section class="card" id="assessmentPanel">
    <h2>Assessment Session</h2>
    <div class="controls">
      <div>
        <label for="assessmentDuration">Test duration (seconds)</label>
        <input id="assessmentDuration" type="number" min="1" max="3600" value="60">
      </div>
      <div class="metric">
        <span class="muted">Time remaining</span>
        <strong id="assessmentRemaining">--</strong>
      </div>
      <div class="metric">
        <span class="muted">Fingers bent at least once</span>
        <strong id="activeFingerCount">0 / 5</strong>
      </div>
    </div>
    <div class="actions">
      <button class="green" id="startAssessment" onclick="startAssessment()">Start Test</button>
      <button class="danger" id="stopAssessment" onclick="stopAssessment()" disabled>Stop & Save</button>
    </div>
    <p class="notice">When the test ends or Stop & Save is pressed, the five independent finger counters are stored as one session in ESP32 RAM.</p>
  </section>

  <section class="card hidden" id="therapyPanel">
    <h2>Therapy Demonstration</h2>
    <div class="controls">
      <div><label for="therapyDuration">Session duration (seconds)</label><input id="therapyDuration" type="number" min="1" max="3600" value="60"></div>
      <div><label for="openAngle">Open angle (degrees)</label><input id="openAngle" type="number" min="0" max="180" value="0"></div>
      <div><label for="closedAngle">Closed angle (degrees)</label><input id="closedAngle" type="number" min="0" max="180" value="90"></div>
      <div><label for="moveMs">Movement time (ms)</label><input id="moveMs" type="number" min="100" max="10000" value="500"></div>
      <div><label for="holdMs">Hold at each position (ms)</label><input id="holdMs" type="number" min="0" max="30000" value="1000"></div>
      <div class="metric"><span class="muted">Completed cycles</span><strong id="therapyCycles">0</strong></div>
      <div class="metric"><span class="muted">Time remaining</span><strong id="therapyRemaining">--</strong></div>
    </div>
    <div class="actions">
      <button class="green" id="startTherapy" onclick="startTherapy()">Start Demonstration</button>
      <button class="danger" id="stopTherapy" onclick="stopTherapy()" disabled>Stop</button>
    </div>
    <p class="notice">This servo movement is a demonstration only. Do not connect the servo to a user's hand or apply force to fingers.</p>
  </section>

  <section class="card">
    <div class="statusline" style="justify-content:space-between">
      <h2 style="margin:0">Assessment History</h2>
      <button onclick="loadHistory()">Refresh</button>
    </div>
    <p class="muted">The latest 10 completed or manually stopped assessment sessions are kept in RAM. They are cleared after ESP32 restart.</p>
    <div class="tablewrap">
      <table>
        <thead>
          <tr>
            <th>Session</th><th>Duration</th><th>Active fingers</th>
            <th>Thumb</th><th>Index</th><th>Middle</th><th>Ring</th><th>Little</th>
          </tr>
        </thead>
        <tbody id="historyBody">
          <tr><td colspan="8">No sessions yet.</td></tr>
        </tbody>
      </table>
    </div>
    <div id="sessionDetail" class="hidden" style="margin-top:16px">
      <h3 id="detailTitle">Session details</h3>
      <div class="tablewrap">
        <table>
          <thead><tr><th>Finger</th><th>Bend count</th><th>Final state</th></tr></thead>
          <tbody id="detailBody"></tbody>
        </table>
      </div>
    </div>
  </section>
</main>

<script>
const fingerOrder = ['thumb','index','middle','ring','little'];
const fingerLabels = {
  thumb:'Thumb', index:'Index', middle:'Middle', ring:'Ring', little:'Little'
};

let selectedMode = 'idle';
let currentStatus = null;

function el(id) { return document.getElementById(id); }

async function api(path) {
  const response = await fetch(path, {cache:'no-store'});
  const data = await response.json();
  if (!response.ok) throw new Error(data.error || 'Request failed');
  return data;
}

async function command(path) {
  try {
    const result = await api(path);
    await refreshAll();
    return result;
  } catch (error) {
    alert(error.message);
    throw error;
  }
}

function setModeUI(mode) {
  selectedMode = mode;
  el('modeAssessment').className = mode === 'assessment' ? 'primary' : '';
  el('modeTherapy').className = mode === 'therapy' ? 'primary' : '';
  el('assessmentPanel').classList.toggle('hidden', mode === 'therapy');
  el('therapyPanel').classList.toggle('hidden', mode !== 'therapy');
}

async function selectMode(mode) {
  try {
    await api('/api/mode?value=' + encodeURIComponent(mode));
    setModeUI(mode);
    await refreshAll();
  } catch (error) {
    alert(error.message);
  }
}

async function startAssessment() {
  const duration = Math.max(1, Math.min(3600, Number(el('assessmentDuration').value) || 60));
  try {
    await api('/api/assessment/start?duration=' + duration);
    setModeUI('assessment');
    await refreshAll();
  } catch (error) { alert(error.message); }
}

async function stopAssessment() {
  await command('/api/assessment/stop');
}

async function startTherapy() {
  const q = new URLSearchParams({
    duration: el('therapyDuration').value || 60,
    open: el('openAngle').value || 0,
    closed: el('closedAngle').value || 90,
    moveMs: el('moveMs').value || 500,
    holdMs: el('holdMs').value || 1000
  });
  try {
    await api('/api/therapy/start?' + q.toString());
    setModeUI('therapy');
    await refreshAll();
  } catch (error) { alert(error.message); }
}

async function stopTherapy() {
  await command('/api/therapy/stop');
}

function renderFingers(fingers) {
  el('fingerGrid').innerHTML = fingerOrder.map(name => {
    const f = fingers[name];
    const bent = f.bent;
    return `<div class="finger">
      <div class="name">${fingerLabels[name]}</div>
      <div class="state ${bent ? 'bent':'extended'}">${bent ? 'BENT':'EXTENDED'}</div>
      <div class="raw">ADC: ${f.raw}</div>
      <div class="count">${f.bendCount}</div>
      <div class="muted">Bend count this session</div>
    </div>`;
  }).join('');
}

function renderStatus(s) {
  currentStatus = s;
  el('connection').textContent = 'Connected';
  el('connection').innerHTML = '<span class="dot on"></span> Connected';
  el('modeText').textContent = 'Current mode: ' + s.mode.toUpperCase();

  if (s.mode === 'assessment' || s.assessmentActive) setModeUI('assessment');
  else if (s.mode === 'therapy' || s.therapyActive) setModeUI('therapy');
  else setModeUI(selectedMode === 'therapy' ? 'therapy' : 'assessment');

  renderFingers(s.fingers);
  el('assessmentRemaining').textContent = s.assessmentRemainingSeconds + ' s';
  el('therapyRemaining').textContent = s.therapyRemainingSeconds + ' s';
  el('therapyCycles').textContent = s.therapyCycles;
  el('activeFingerCount').textContent =
    fingerOrder.filter(n => s.fingers[n].bendCount > 0).length + ' / 5';

  el('startAssessment').disabled = s.assessmentActive || s.therapyActive;
  el('stopAssessment').disabled = !s.assessmentActive;
  el('startTherapy').disabled = s.therapyActive || s.assessmentActive;
  el('stopTherapy').disabled = !s.therapyActive;
}

async function loadStatus() {
  try {
    const s = await api('/api/status');
    renderStatus(s);
  } catch (error) {
    el('connection').textContent = 'Disconnected';
    el('connection').innerHTML = '<span class="dot"></span> Disconnected';
  }
}

async function loadHistory() {
  try {
    const data = await api('/api/history');
    const body = el('historyBody');

    if (!data.sessions.length) {
      body.innerHTML = '<tr><td colspan="8">No sessions yet.</td></tr>';
      return;
    }

    body.innerHTML = data.sessions.slice().reverse().map(s => `
      <tr data-id="${s.sessionId}" onclick="showSession(${s.sessionId})">
        <td>#${s.sessionId}</td>
        <td>${s.elapsedSeconds} s</td>
        <td>${s.activeFingerCount} / 5</td>
        ${fingerOrder.map(n => `<td>${s.fingers[n].bends}</td>`).join('')}
      </tr>
    `).join('');
  } catch (error) {
    console.error(error);
  }
}

async function showSession(id) {
  try {
    const s = await api('/api/session?id=' + id);
    el('detailTitle').textContent = 'Session #' + s.sessionId +
      ' · ' + s.elapsedSeconds + ' seconds · ' + s.activeFingerCount + ' active fingers';

    el('detailBody').innerHTML = fingerOrder.map(n => {
      const f = s.fingers[n];
      return `<tr><td>${fingerLabels[n]}</td><td>${f.bends}</td>
        <td>${f.finalBent ? 'Bent':'Extended'}</td></tr>`;
    }).join('');

    el('sessionDetail').classList.remove('hidden');
  } catch (error) { alert(error.message); }
}

async function refreshAll() {
  await loadStatus();
  await loadHistory();
}

refreshAll();
setInterval(loadStatus, 500);
setInterval(loadHistory, 5000);
</script>
</body>
</html>
)rawliteral";

// ------------------------- Setup -------------------------

void setup() {
  Serial.begin(115200);
  delay(200);

  analogReadResolution(12);

  for (uint8_t i = 0; i < FINGER_COUNT; i++) {
    pinMode(sensorPins[i], INPUT);
    analogSetPinAttenuation(sensorPins[i], ADC_11db);
  }

  resetLiveFingerData();

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASSWORD);

  IPAddress apIP = WiFi.softAPIP();

  Serial.println();
  Serial.println("==================================");
  Serial.println("Hand Motion System");
  Serial.print("AP SSID: ");
  Serial.println(AP_SSID);
  Serial.print("AP Password: ");
  Serial.println(AP_PASSWORD);
  Serial.print("Open: http://");
  Serial.println(apIP);
  Serial.println("==================================");

  server.on("/", HTTP_GET, handleRoot);

  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/history", HTTP_GET, handleHistory);
  server.on("/api/session", HTTP_GET, handleSessionDetail);

  server.on("/api/mode", HTTP_GET, handleSetMode);

  server.on("/api/assessment/start", HTTP_GET, handleAssessmentStart);
  server.on("/api/assessment/stop", HTTP_GET, handleAssessmentStop);

  server.on("/api/therapy/start", HTTP_GET, handleTherapyStart);
  server.on("/api/therapy/stop", HTTP_GET, handleTherapyStop);

  server.onNotFound(handleNotFound);
  server.begin();

  Serial.println("HTTP server started");
}

// ------------------------- Main loop -------------------------

void loop() {
  server.handleClient();

  updateSensors();
  updateTherapy();

  // Keep the loop non-blocking. No long delay() calls here.
}
