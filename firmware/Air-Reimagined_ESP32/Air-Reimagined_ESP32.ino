
#include <WiFi.h>
#include <WebServer.h>
#include <ESP32Servo.h>
#include <DHT.h>
#include <esp_timer.h>

// ==========================================
// WIFI SETTINGS
// ==========================================

#include "secrets.h"  // Copy secrets.example.h locally and set Wi-Fi details.

// ==========================================
// HARDWARE PINS
// ==========================================

#define SERVO_PIN 19
#define PIR_PIN   27
#define DHT_PIN   23
#define DHT_TYPE  DHT22

#define IN1 25
#define IN2 26

Servo fanServo;
DHT dht(DHT_PIN, DHT_TYPE);
WebServer server(80);

// ==========================================
// SYSTEM SETTINGS
// ==========================================

const int minAngle = 45;
const int maxAngle = 135;

const float tempThreshold = 30.0;

const unsigned long motionTimeout = 30000;
const unsigned long warmupTime = 30000;
const unsigned long trackingTimeout = 2000;
const unsigned long boostTime = 3000;
const unsigned long servoDelay = 25;

// ==========================================
// SYSTEM VARIABLES
// ==========================================

unsigned long startTime = 0;
unsigned long lastPresence = 0;
unsigned long lastTracking = 0;
unsigned long lastServo = 0;
unsigned long lastDHT = 0;
unsigned long lastSerial = 0;
unsigned long fanStart = 0;

float temperature = NAN;
float humidity = NAN;

int servoAngle = 90;
int targetAngle = 90;
int targetSpeed = 45;
int currentSpeed = 0;

bool personDetected = false;
bool trackingActive = false;
bool fanRunning = false;
bool pirMotion = false;
bool pirReady = false;
bool serverStarted = false;
bool pwmReady = false;

// ==========================================
// INDEPENDENT SOFTWARE PWM
// No motor LEDC timer conflict with servo
// ==========================================

volatile int motorDuty = 0;

esp_timer_handle_t motorTimer = nullptr;

void motorPWMCallback(void* arg) {

  static int phase = 0;

  int duty = motorDuty;

  digitalWrite(
    IN1,
    duty >= 100 || (duty > 0 && phase < duty / 5)
    ? HIGH : LOW
  );

  phase++;

  if (phase >= 20) phase = 0;
}

void setupMotorPWM() {

  esp_timer_create_args_t timerArgs = {};

  timerArgs.callback = motorPWMCallback;
  timerArgs.name = "fan_pwm";

  if (esp_timer_create(
        &timerArgs, &motorTimer
      ) == ESP_OK) {

    // 20 steps x 500 us = 100 Hz
    pwmReady = esp_timer_start_periodic(
      motorTimer, 500
    ) == ESP_OK;
  }
}

void setFanSpeed(int speed) {

  speed = constrain(speed, 0, 100);

  if (!pwmReady) speed = 0;

  currentSpeed = speed;
  motorDuty = speed;
}

// ==========================================
// TEMPERATURE + HUMIDITY CONTROL
// ==========================================

int calculateSpeed(float temp, float hum) {

  if (temp >= 30.0) return 100;

  if (hum >= 75.0) return 80;

  if (hum >= 60.0) return 65;

  return 45;
}

const char* getSpeedMode(int speed) {

  if (speed == 0) return "OFF";
  if (speed <= 45) return "SLOW";
  if (speed <= 65) return "MEDIUM";
  if (speed <= 80) return "HIGH";

  return "MAXIMUM";
}

unsigned long getRemainingTime() {

  if (!fanRunning) return 0;

  unsigned long elapsed =
    millis() - lastPresence;

  if (elapsed >= motionTimeout) return 0;

  return (motionTimeout - elapsed + 999) / 1000;
}

// ==========================================
// PROFESSIONAL WEB DASHBOARD
// ==========================================

const char DASHBOARD[] PROGMEM = R"ATOMHTML(


<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<meta name="theme-color" content="#080808">

<title>ATOM | Platinum Edition</title>

<style>

:root {
  --background: #080808;
  --panel: #141414;
  --panel-dark: #0c0c0c;
  --border: #303030;
  --silver: #c5c5c5;
  --white: #f5f5f5;
  --muted: #858585;
  --green: #8bd4a5;
  --red: #e58c8c;
}

* {
  box-sizing: border-box;
}

html {
  scroll-behavior: smooth;
}

body {
  margin: 0;
  background:
    radial-gradient(ellipse at 70% 0%, #202020 0%, transparent 40%),
    #080808;
  color: var(--white);
  font-family: "Segoe UI", Arial, sans-serif;
  font-size: 14px;
}

a {
  color: inherit;
  text-decoration: none;
}

button {
  font-family: inherit;
}

::selection {
  background: #c5c5c5;
  color: #080808;
}

::-webkit-scrollbar {
  width: 5px;
  height: 5px;
}

::-webkit-scrollbar-thumb {
  background: #484848;
  border-radius: 10px;
}

.mono {
  font-family: Consolas, monospace;
  font-variant-numeric: tabular-nums;
}

/* =====================================
   PREMIUM SIDEBAR
===================================== */

.sidebar {
  position: fixed;
  inset: 0 auto 0 0;
  width: 225px;
  background: #0b0b0b;
  border-right: 1px solid #292929;
  padding: 30px 17px;
  display: flex;
  flex-direction: column;
  z-index: 100;
}

.brand {
  display: flex;
  align-items: center;
  gap: 13px;
  padding: 0 5px 36px;
}

.brand svg {
  width: 45px;
  height: 45px;
  flex-shrink: 0;
}

.brand-name {
  font-size: 24px;
  letter-spacing: 5px;
  font-weight: 700;
  background: linear-gradient(
    135deg,#fff,#888,#fff
  );
  -webkit-background-clip: text;
  color: transparent;
}

.brand-caption {
  color: #777;
  font-size: 9px;
  letter-spacing: 2px;
  margin-top: 5px;
}

.nav-heading {
  font-size: 10px;
  letter-spacing: 2px;
  color: #666;
  padding: 14px 10px;
}

.nav-link {
  display: flex;
  align-items: center;
  gap: 12px;
  padding: 14px 12px;
  color: #929292;
  border-radius: 9px;
  margin-bottom: 6px;
  border: 1px solid transparent;
  transition: .2s;
}

.nav-link svg {
  width: 19px;
  height: 19px;
  stroke: currentColor;
  stroke-width: 1.5;
  fill: none;
}

.nav-link:hover,
.nav-link.active {
  color: #fff;
  background: linear-gradient(
    135deg,#292929,#171717
  );
  border-color: #3c3c3c;
}

.sidebar-bottom {
  margin-top: auto;
  border-top: 1px solid #292929;
  padding: 22px 8px 0;
}

.device-name {
  font-size: 12px;
  font-weight: 600;
}

.device-details {
  color: #777;
  font-size: 11px;
  line-height: 1.8;
  margin-top: 7px;
}

/* =====================================
   MAIN WORKSPACE
===================================== */

.main {
  margin-left: 225px;
  padding: 28px 30px;
  max-width: 1900px;
}

.topbar {
  display: flex;
  justify-content: space-between;
  align-items: center;
  flex-wrap: wrap;
  gap: 15px;
  border-bottom: 1px solid #292929;
  padding-bottom: 22px;
}

.breadcrumb {
  color: #777;
  font-size: 12px;
}

.breadcrumb strong {
  color: #ddd;
  font-weight: 500;
}

.top-right {
  display: flex;
  gap: 16px;
  align-items: center;
  flex-wrap: wrap;
}

.clock {
  color: #888;
  font-size: 11px;
}

.connection {
  display: inline-flex;
  align-items: center;
  gap: 8px;
  padding: 9px 13px;
  border: 1px solid #3a3a3a;
  background: #171717;
  color: #bbb;
  border-radius: 7px;
  font-size: 11px;
}

.dot {
  width: 7px;
  height: 7px;
  border-radius: 50%;
  background: currentColor;
  box-shadow: 0 0 10px currentColor;
}

.page-heading {
  margin: 35px 0 26px;
}

.eyebrow {
  color: #939393;
  letter-spacing: 3px;
  font-size: 10px;
  font-weight: 600;
}

h1 {
  font-size: clamp(28px,3.2vw,43px);
  font-weight: 600;
  letter-spacing: -1.7px;
  margin: 12px 0;
}

.subtitle {
  color: #909090;
  font-size: 13px;
  line-height: 1.7;
}

.telemetry {
  font-size: 11px;
  margin-top: 12px;
  color: #777;
}

/* =====================================
   METALLIC CARDS
===================================== */

.card {
  min-width: 0;
  position: relative;
  padding: 22px;
  overflow: hidden;
  border: 1px solid #333;
  border-radius: 16px;
  background:
    linear-gradient(
      145deg,
      #1b1b1b 0%,
      #141414 45%,
      #101010 100%
    );
  box-shadow:
    inset 0 1px #ffffff06,
    0 10px 35px #00000035;
}

.card:before {
  content: "";
  position: absolute;
  top: 0;
  left: 15%;
  right: 15%;
  height: 1px;
  background: linear-gradient(
    90deg,transparent,#777,transparent
  );
  pointer-events: none;
}

.metric-grid {
  display: grid;
  grid-template-columns: repeat(4,minmax(0,1fr));
  gap: 17px;
}

.metric-header {
  display: flex;
  justify-content: space-between;
  align-items: center;
  gap: 8px;
}

.metric-label {
  font-size: 12px;
  color: #aaa;
}

.metric-icon {
  width: 36px;
  height: 36px;
  display: grid;
  place-items: center;
  background: linear-gradient(
    145deg,#303030,#1c1c1c
  );
  border: 1px solid #444;
  border-radius: 10px;
}

.metric-icon svg {
  width: 20px;
  height: 20px;
  fill: none;
  stroke: #ccc;
  stroke-width: 1.6;
}

.metric-value {
  font-size: clamp(25px,2.8vw,38px);
  letter-spacing: -1px;
  font-weight: 600;
  margin: 18px 0 8px;
  font-variant-numeric: tabular-nums;
}

.metric-caption {
  font-size: 11px;
  color: #858585;
  line-height: 1.6;
}

.progress {
  height: 4px;
  background: #303030;
  overflow: hidden;
  border-radius: 8px;
  margin-top: 18px;
}

.progress-fill {
  height: 100%;
  width: 0;
  border-radius: 8px;
  background: linear-gradient(
    90deg,#666,#ddd
  );
  transition: width .6s;
}

/* =====================================
   MODULES
===================================== */

.section-heading {
  display: flex;
  justify-content: space-between;
  align-items: center;
  gap: 10px;
  margin: 35px 0 17px;
}

.section-heading h2 {
  font-size: 20px;
  font-weight: 550;
  margin: 0;
  letter-spacing: -.4px;
}

.section-meta {
  color: #777;
  font-size: 10px;
  letter-spacing: 1px;
}

.module-grid {
  display: grid;
  grid-template-columns: repeat(3,minmax(0,1fr));
  gap: 17px;
}

.module-index {
  color: #8b8b8b;
  letter-spacing: 1.5px;
  font-size: 10px;
  margin-bottom: 12px;
}

.card-header {
  display: flex;
  justify-content: space-between;
  align-items: center;
  gap: 10px;
}

.card-title {
  font-size: 17px;
  font-weight: 600;
}

.card-description {
  color: #888;
  font-size: 11px;
  line-height: 1.6;
  margin-top: 8px;
}

.chip {
  padding: 6px 9px;
  border: 1px solid #444;
  background: #222;
  color: #aaa;
  border-radius: 6px;
  font-size: 9px;
  font-weight: 600;
  letter-spacing: .5px;
  white-space: nowrap;
}

.chip.on {
  color: #8bd4a5;
  border-color: #365542;
  background: #17251c;
}

.chip.error {
  color: #e58c8c;
  border-color: #674141;
  background: #2b1818;
}

.info-row {
  display: flex;
  justify-content: space-between;
  align-items: center;
  gap: 12px;
  padding: 13px 0;
  border-top: 1px solid #303030;
  font-size: 12px;
}

.info-row span {
  color: #929292;
}

.info-row strong {
  font-size: 11px;
  font-weight: 600;
  text-align: right;
}

/* =====================================
   CHROME FAN
===================================== */

.fan-display {
  height: 235px;
  display: grid;
  place-items: center;
}

.fan-shell {
  position: relative;
  width: 195px;
  height: 195px;
  border-radius: 50%;
  padding: 14px;
  border: 3px solid #8c8c8c;
  background:
    radial-gradient(
      circle,#303030,#080808
    );
  box-shadow:
    inset 0 0 20px #000,
    0 0 0 5px #242424,
    0 0 0 6px #4c4c4c,
    0 15px 40px #0008;
}

.fan-shell:before {
  content: "";
  position: absolute;
  inset: 7px;
  border: 1px solid #454545;
  border-radius: 50%;
}

.fan-shell.running {
  box-shadow:
    inset 0 0 20px #000,
    0 0 0 5px #242424,
    0 0 0 6px #666,
    0 0 35px #ffffff12;
}

.fan-rotor {
  width: 100%;
  height: 100%;
  animation: spin 1s linear infinite;
  animation-play-state: paused;
}

@keyframes spin {
  to {
    transform: rotate(360deg);
  }
}

.fan-status {
  color: #ccc;
  letter-spacing: 2px;
  font-size: 11px;
  text-align: center;
  margin-bottom: 20px;
}

/* =====================================
   COUNTDOWN TIMER
===================================== */

.timer-panel {
  display: flex;
  align-items: center;
  gap: 15px;
  background: #0d0d0d;
  border: 1px solid #303030;
  padding: 13px;
  border-radius: 12px;
  margin-top: 10px;
}

.timer-ring {
  width: 68px;
  height: 68px;
  position: relative;
  flex-shrink: 0;
}

.timer-ring svg {
  width: 100%;
  transform: rotate(-90deg);
}

.timer-number {
  position: absolute;
  inset: 0;
  display: grid;
  place-items: center;
  color: #ddd;
  font-size: 20px;
  font-weight: 600;
}

.timer-title {
  font-size: 12px;
  font-weight: 600;
}

.timer-caption {
  color: #888;
  font-size: 10px;
  line-height: 1.6;
  margin-top: 5px;
}

#timerArc {
  transition: stroke-dashoffset .5s;
}

/* =====================================
   TRACKING RADAR
===================================== */

.radar {
  height: 220px;
  display: grid;
  place-items: center;
  margin-top: 14px;
}

.radar svg {
  width: 100%;
  max-width: 340px;
}

.radar-reading {
  text-align: center;
  margin-bottom: 18px;
}

.angle {
  font-size: 46px;
  font-weight: 600;
  letter-spacing: -2px;
  font-variant-numeric: tabular-nums;
}

.small-label {
  font-size: 10px;
  color: #8b8b8b;
  letter-spacing: 1px;
  margin-top: 5px;
}

/* =====================================
   SPEEDOMETER
===================================== */

.speed-gauge {
  height: 235px;
  position: relative;
  display: grid;
  place-items: center;
}

.speed-gauge svg {
  width: 100%;
  max-width: 280px;
}

.gauge-reading {
  position: absolute;
  top: 85px;
  left: 0;
  right: 0;
  text-align: center;
}

.speed-big {
  font-size: 49px;
  font-weight: 650;
  letter-spacing: -3px;
}

.speed-mode {
  text-align: center;
  color: #c5c5c5;
  font-size: 12px;
  letter-spacing: 2px;
  font-weight: 600;
  margin-bottom: 20px;
}

#speedArc {
  transition: stroke-dashoffset .5s;
}

/* =====================================
   ANALYTICS
===================================== */

.analytics-grid {
  display: grid;
  grid-template-columns: repeat(3,minmax(0,1fr));
  gap: 17px;
}

.chart-header {
  display: flex;
  justify-content: space-between;
  align-items: center;
  gap: 10px;
}

.chart-title {
  font-size: 14px;
  font-weight: 550;
}

.chart-value {
  color: #eee;
  font-size: 20px;
  font-weight: 600;
}

canvas {
  display: block;
  width: 100%;
  height: 200px;
  margin-top: 18px;
}

.chart-footer {
  display: flex;
  justify-content: space-between;
  font-size: 10px;
  color: #777;
  margin-top: 8px;
}

.legend {
  display: flex;
  gap: 20px;
  flex-wrap: wrap;
  margin-top: 18px;
  color: #aaa;
  font-size: 11px;
}

.legend label {
  display: flex;
  gap: 6px;
  align-items: center;
  cursor: pointer;
}

input[type="checkbox"] {
  accent-color: #bcbcbc;
}

.combined-card {
  margin-top: 17px;
}

/* =====================================
   TABLE AND ACTIVITY LOG
===================================== */

.bottom-grid {
  display: grid;
  grid-template-columns: 1.2fr 1fr;
  gap: 17px;
}

.table-wrapper {
  overflow-x: auto;
  margin-top: 20px;
}

table {
  width: 100%;
  min-width: 410px;
  border-collapse: collapse;
  font-size: 12px;
}

th {
  text-align: left;
  font-weight: 500;
  color: #888;
}

th,td {
  padding: 15px 10px;
  border-bottom: 1px solid #353535;
}

.rule.active {
  background: linear-gradient(
    135deg,#454545,#2a2a2a
  );
  color: #fff;
  box-shadow: inset 0 -2px #ddd;
  font-weight: 600;
}

.decision {
  background: #0d0d0d;
  border: 1px solid #303030;
  padding: 15px;
  border-radius: 10px;
  margin-top: 20px;
  font-size: 12px;
  color: #bcbcbc;
  line-height: 1.7;
}

.log-list {
  height: 270px;
  overflow-y: auto;
  margin-top: 15px;
}

.log-entry {
  display: flex;
  align-items: flex-start;
  gap: 12px;
  padding: 12px 0;
  border-bottom: 1px solid #2b2b2b;
}

.log-dot {
  width: 6px;
  height: 6px;
  border-radius: 50%;
  background: #aaa;
  margin-top: 5px;
  flex-shrink: 0;
}

.log-message {
  color: #ddd;
  font-size: 12px;
}

.log-time {
  font-size: 10px;
  color: #777;
  margin-top: 6px;
}

.action-btn {
  background: linear-gradient(
    145deg,#292929,#171717
  );
  border: 1px solid #414141;
  color: #bdbdbd;
  padding: 9px 12px;
  border-radius: 7px;
  font-size: 11px;
  cursor: pointer;
  transition: .2s;
}

.action-btn:hover {
  color: #fff;
  border-color: #888;
}

.button-row {
  display: flex;
  gap: 8px;
  flex-wrap: wrap;
}

/* =====================================
   SYSTEM ARCHITECTURE
===================================== */

.architecture {
  display: flex;
  align-items: center;
  justify-content: center;
  flex-wrap: wrap;
  gap: 12px;
  margin-top: 22px;
}

.arch-node {
  min-width: 105px;
  flex: 1;
  padding: 20px 12px;
  background: #111;
  border: 1px solid #383838;
  border-radius: 9px;
  text-align: center;
}

.arch-node strong {
  display: block;
  color: #ddd;
  font-size: 12px;
}

.arch-node small {
  color: #777;
  display: block;
  margin-top: 7px;
  font-size: 10px;
}

.arch-arrow {
  color: #777;
  font-size: 20px;
}

.hardware-strip {
  display: flex;
  flex-wrap: wrap;
  gap: 10px;
  margin-top: 25px;
}

.hardware-chip {
  padding: 9px 12px;
  background: #121212;
  border: 1px solid #303030;
  border-radius: 7px;
  color: #999;
  font-size: 11px;
}

.hardware-chip b {
  color: #ddd;
  font-weight: 550;
}

.footer {
  display: flex;
  justify-content: space-between;
  flex-wrap: wrap;
  gap: 15px;
  border-top: 1px solid #292929;
  margin-top: 30px;
  padding: 23px 0;
  color: #777;
  font-size: 11px;
}

.footer-brand {
  color: #ddd;
  letter-spacing: 3px;
}

section {
  scroll-margin-top: 20px;
}

/* =====================================
   RESPONSIVE DESIGN
===================================== */

@media(max-width:1350px) {

  .sidebar {
    width: 195px;
  }

  .main {
    margin-left: 195px;
    padding: 22px;
  }

  .card {
    padding: 17px;
  }

  .fan-shell {
    width: 170px;
    height: 170px;
  }

}

@media(max-width:1100px) {

  .sidebar {
    width: 70px;
    padding: 20px 10px;
  }

  .brand {
    justify-content: center;
    padding: 0 0 25px;
  }

  .brand-text,
  .nav-heading,
  .nav-link span,
  .sidebar-bottom {
    display: none;
  }

  .nav-link {
    justify-content: center;
  }

  .main {
    margin-left: 70px;
  }

  .metric-grid {
    grid-template-columns: repeat(2,minmax(0,1fr));
  }

  .module-grid {
    grid-template-columns: repeat(2,minmax(0,1fr));
  }

  .module-grid .card:last-child {
    grid-column: 1 / -1;
  }

  .analytics-grid,
  .bottom-grid {
    grid-template-columns: 1fr;
  }

}

@media(max-width:680px) {

  .sidebar {
    display: none;
  }

  .main {
    margin: 0;
    padding: 14px;
  }

  .metric-grid {
    gap: 10px;
  }

  .metric-value {
    font-size: 26px;
  }

  .module-grid {
    grid-template-columns: 1fr;
  }

  .module-grid .card:last-child {
    grid-column: auto;
  }

  .section-meta {
    display: none;
  }

  .clock {
    display: none;
  }

  .section-heading {
    flex-wrap: wrap;
  }

  .fan-shell {
    width: 195px;
    height: 195px;
  }

  .architecture {
    flex-direction: column;
  }

  .arch-node {
    width: 100%;
  }

  .arch-arrow {
    transform: rotate(90deg);
  }

}

@media(prefers-reduced-motion:reduce) {

  .fan-rotor {
    animation: none;
  }

  * {
    transition: none !important;
  }

  html {
    scroll-behavior: auto;
  }

}

</style>
</head>

<body>

<!-- SIDEBAR -->

<aside class="sidebar">

  <div class="brand">

    <svg viewBox="0 0 60 60">

      <defs>
        <linearGradient id="logoSilver"
          x1="0%" y1="0%" x2="100%" y2="100%">
          <stop offset="0%" stop-color="#ffffff"/>
          <stop offset="50%" stop-color="#777777"/>
          <stop offset="100%" stop-color="#dddddd"/>
        </linearGradient>
      </defs>

      <g fill="none"
         stroke="url(#logoSilver)"
         stroke-width="2">

        <ellipse cx="30" cy="30" rx="26" ry="10"/>

        <ellipse cx="30" cy="30" rx="26" ry="10"
          transform="rotate(60 30 30)"/>

        <ellipse cx="30" cy="30" rx="26" ry="10"
          transform="rotate(120 30 30)"/>

      </g>

      <circle cx="30" cy="30" r="4" fill="#ddd"/>

    </svg>

    <div class="brand-text">
      <div class="brand-name">ATOM</div>
      <div class="brand-caption">PLATINUM EDITION</div>
    </div>

  </div>

  <div class="nav-heading">WORKSPACE</div>

  <a class="nav-link active" href="#overview">

    <svg viewBox="0 0 24 24">
      <rect x="3" y="3" width="7" height="7" rx="1"/>
      <rect x="14" y="3" width="7" height="7" rx="1"/>
      <rect x="3" y="14" width="7" height="7" rx="1"/>
      <rect x="14" y="14" width="7" height="7" rx="1"/>
    </svg>

    <span>Overview</span>

  </a>

  <a class="nav-link" href="#motionModule">

    <svg viewBox="0 0 24 24">
      <circle cx="12" cy="12" r="9"/>
      <circle cx="12" cy="12" r="3"/>
      <path d="M12 3v6 M12 15v6 M3 12h6 M15 12h6"/>
    </svg>

    <span>Motion automation</span>

  </a>

  <a class="nav-link" href="#trackingModule">

    <svg viewBox="0 0 24 24">
      <circle cx="12" cy="12" r="8"/>
      <path d="M12 2v5 M12 17v5 M2 12h5 M17 12h5"/>
    </svg>

    <span>AI tracking</span>

  </a>

  <a class="nav-link" href="#speedModule">

    <svg viewBox="0 0 24 24">
      <path d="M4 18a9 9 0 1 1 16 0"/>
      <path d="M12 12l5-5"/>
      <circle cx="12" cy="12" r="2"/>
    </svg>

    <span>Climate control</span>

  </a>

  <a class="nav-link" href="#analytics">

    <svg viewBox="0 0 24 24">
      <path d="M3 3v18h18 M6 15l4-5 4 3 7-8"/>
    </svg>

    <span>Live analytics</span>

  </a>

  <a class="nav-link" href="#logs">

    <svg viewBox="0 0 24 24">
      <rect x="5" y="3" width="14" height="18" rx="2"/>
      <path d="M8 8h8 M8 12h8 M8 16h5"/>
    </svg>

    <span>System activity</span>

  </a>

  <a class="nav-link" href="#hardware">

    <svg viewBox="0 0 24 24">
      <rect x="6" y="6" width="12" height="12" rx="2"/>
      <rect x="9" y="9" width="6" height="6"/>
      <path d="M9 2v4 M15 2v4 M9 18v4 M15 18v4
               M2 9h4 M2 15h4 M18 9h4 M18 15h4"/>
    </svg>

    <span>Hardware</span>

  </a>

  <div class="sidebar-bottom">

    <div class="device-name">
      ESP32 Edge Controller
    </div>

    <div class="device-details">
      Local IoT network<br>
      <span id="sidebarIP">--</span><br>
      ATOM Platinum Interface
    </div>

  </div>

</aside>

<!-- MAIN WORKSPACE -->

<main class="main">

  <header class="topbar">

    <div class="breadcrumb">
      ATOM / <strong>Command Center</strong>
    </div>

    <div class="top-right">

      <div class="clock" id="clock">--</div>

      <div class="connection" id="connection">

        <span class="dot"></span>

        <span id="connectionText">
          CONNECTING
        </span>

      </div>

    </div>

  </header>

  <!-- OVERVIEW -->

  <section id="overview">

    <div class="page-heading">

      <div class="eyebrow">
        INTELLIGENT AIRFLOW MANAGEMENT
      </div>

      <h1>Precision. Intelligence. Comfort.</h1>

      <div class="subtitle">
        Autonomous environmental control,
        computer vision and adaptive airflow.
      </div>

      <div class="telemetry" id="lastUpdate">
        Awaiting live telemetry
      </div>

    </div>

    <div class="metric-grid">

      <!-- TEMPERATURE -->

      <div class="card">

        <div class="metric-header">

          <div class="metric-label">
            Temperature
          </div>

          <div class="metric-icon">

            <svg viewBox="0 0 24 24">
              <path d="M9 5a3 3 0 0 1 6 0v10a5 5 0 1 1-6 0z"/>
              <path d="M12 8v11"/>
            </svg>

          </div>

        </div>

        <div class="metric-value" id="temp">--</div>

        <div class="metric-caption">
          Room temperature / DHT22
        </div>

        <div class="progress">
          <div class="progress-fill" id="tempBar"></div>
        </div>

      </div>

      <!-- HUMIDITY -->

      <div class="card">

        <div class="metric-header">

          <div class="metric-label">
            Relative humidity
          </div>

          <div class="metric-icon">

            <svg viewBox="0 0 24 24">
              <path d="M12 3C9 7 5 11 5 15a7 7 0 0 0 14 0c0-4-4-8-7-12z"/>
            </svg>

          </div>

        </div>

        <div class="metric-value" id="humidity">--</div>

        <div class="metric-caption">
          Atmospheric moisture
        </div>

        <div class="progress">
          <div class="progress-fill" id="humBar"></div>
        </div>

      </div>

      <!-- MOTION -->

      <div class="card">

        <div class="metric-header">

          <div class="metric-label">
            Motion detection
          </div>

          <div class="metric-icon">

            <svg viewBox="0 0 24 24">
              <circle cx="12" cy="12" r="3"/>
              <path d="M5 5a10 10 0 0 0 0 14
                       M19 5a10 10 0 0 1 0 14"/>
            </svg>

          </div>

        </div>

        <div class="metric-value"
             id="motion"
             style="font-size:24px">
          --
        </div>

        <div class="metric-caption" id="motionCaption">
          PIR motion sensor
        </div>

        <div class="progress">
          <div class="progress-fill" id="motionBar"></div>
        </div>

      </div>

      <!-- MOTOR OUTPUT -->

      <div class="card">

        <div class="metric-header">

          <div class="metric-label">
            Motor output
          </div>

          <div class="metric-icon">

            <svg viewBox="0 0 24 24">
              <path d="M3 12h4l3-7 4 14 3-7h4"/>
            </svg>

          </div>

        </div>

        <div class="metric-value" id="motorOutput">--</div>

        <div class="metric-caption">
          Applied PWM duty cycle
        </div>

        <div class="progress">
          <div class="progress-fill" id="outputBar"></div>
        </div>

      </div>

    </div>

  </section>

  <!-- CONTROL MODULES -->

  <div class="section-heading">

    <h2>Intelligent control modules</h2>

    <div class="section-meta">
      THREE INTEGRATED TECHNOLOGIES
    </div>

  </div>

  <div class="module-grid">

    <!-- MODULE 1 -->

    <section class="card" id="motionModule">

      <div class="module-index">
        01 / MOTION AUTOMATION
      </div>

      <div class="card-header">

        <div class="card-title">
          Smart Exhaust Fan
        </div>

        <span class="chip" id="fanChip">
          --
        </span>

      </div>

      <div class="card-description">
        Autonomous presence-based airflow control
      </div>

      <div class="fan-display">

        <div class="fan-shell" id="fanShell">

          <svg class="fan-rotor"
               id="fanRotor"
               viewBox="0 0 200 200">

            <defs>

              <linearGradient id="bladeMetal"
                x1="0%" y1="0%" x2="100%" y2="100%">

                <stop offset="0%" stop-color="#ffffff"/>
                <stop offset="20%" stop-color="#bcbcbc"/>
                <stop offset="45%" stop-color="#626262"/>
                <stop offset="70%" stop-color="#dddddd"/>
                <stop offset="100%" stop-color="#777777"/>

              </linearGradient>

              <radialGradient id="hubMetal">

                <stop offset="0%" stop-color="#dedede"/>
                <stop offset="55%" stop-color="#8a8a8a"/>
                <stop offset="100%" stop-color="#333333"/>

              </radialGradient>

            </defs>

            <g fill="url(#bladeMetal)">

              <path id="blade"
                d="M100 100
                   C65 96 32 66 48 40
                   C77 10 120 46 112 76
                   C109 87 104 96 100 100Z"/>

              <use href="#blade"
                   transform="rotate(60 100 100)"/>

              <use href="#blade"
                   transform="rotate(120 100 100)"/>

              <use href="#blade"
                   transform="rotate(180 100 100)"/>

              <use href="#blade"
                   transform="rotate(240 100 100)"/>

              <use href="#blade"
                   transform="rotate(300 100 100)"/>

            </g>

            <circle cx="100" cy="100" r="21"
                    fill="url(#hubMetal)"
                    stroke="#bdbdbd"/>

            <circle cx="100" cy="100" r="9"
                    fill="#252525"
                    stroke="#888"/>

          </svg>

        </div>

      </div>

      <div class="fan-status" id="fanStatus">
        AWAITING TELEMETRY
      </div>

      <div class="info-row">
        <span>PIR motion</span>
        <strong id="motion2">--</strong>
      </div>

      <div class="info-row">
        <span>Camera presence</span>
        <strong id="presence2">--</strong>
      </div>

      <div class="info-row">
        <span>Operating mode</span>
        <strong>AUTOMATIC</strong>
      </div>

      <div class="timer-panel">

        <div class="timer-ring">

          <svg viewBox="0 0 70 70">

            <circle cx="35" cy="35" r="29"
                    stroke="#303030"
                    stroke-width="5"
                    fill="none"/>

            <circle id="timerArc"
                    cx="35" cy="35" r="29"
                    pathLength="100"
                    stroke="#dddddd"
                    stroke-width="5"
                    stroke-linecap="round"
                    stroke-dasharray="100"
                    stroke-dashoffset="100"
                    fill="none"/>

          </svg>

          <div class="timer-number" id="countdown">
            --
          </div>

        </div>

        <div>

          <div class="timer-title">
            Auto shutdown
          </div>

          <div class="timer-caption" id="timerCaption">
            Waiting for telemetry
          </div>

        </div>

      </div>

    </section>

    <!-- MODULE 2 -->

    <section class="card" id="trackingModule">

      <div class="module-index">
        02 / COMPUTER VISION
      </div>

      <div class="card-header">

        <div class="card-title">
          AI Human Tracking
        </div>

        <span class="chip" id="trackingChip">
          --
        </span>

      </div>

      <div class="card-description">
        Intelligent directional airflow
      </div>

      <div class="radar">

        <svg viewBox="0 0 330 205">

          <defs>

            <radialGradient id="radarGlow">

              <stop offset="0%" stop-color="#fff"
                    stop-opacity=".10"/>

              <stop offset="100%" stop-color="#fff"
                    stop-opacity="0"/>

            </radialGradient>

          </defs>

          <path d="M20 170 A145 145 0 0 1 310 170Z"
                fill="url(#radarGlow)"/>

          <g stroke="#404040" fill="none">

            <path d="M20 170 A145 145 0 0 1 310 170"/>

            <path d="M55 170 A110 110 0 0 1 275 170"/>

            <path d="M90 170 A75 75 0 0 1 240 170"/>

            <path d="M125 170 A40 40 0 0 1 205 170"/>

            <path d="M20 170 H310"/>

            <path d="M165 170 V25"/>

            <path d="M165 170 L62 67"/>

            <path d="M165 170 L268 67"/>

            <path d="M165 170 L31 115"/>

            <path d="M165 170 L299 115"/>

          </g>

          <g id="radarBeam" opacity=".2">

            <path d="M165 170 L140 27
                     A145 145 0 0 1 190 27Z"
                  fill="#dddddd"
                  opacity=".12"/>

          </g>

          <g id="radarTarget" opacity="0">

            <circle cx="165" cy="45" r="15"
                    fill="#ffffff"
                    fill-opacity=".07"
                    stroke="#bdbdbd"/>

            <circle cx="165" cy="45" r="5"
                    fill="#ffffff"/>

            <path d="M145 45 H185 M165 25 V65"
                  stroke="#999999"/>

          </g>

          <g id="radarNeedle">

            <path d="M165 170 V53"
                  stroke="#eaeaea"
                  stroke-width="3"
                  stroke-linecap="round"/>

          </g>

          <circle cx="165" cy="170" r="10"
                  fill="#bcbcbc"/>

          <circle cx="165" cy="170" r="4"
                  fill="#222"/>

          <g fill="#8b8b8b" font-size="10">

            <text x="20" y="195">LEFT</text>

            <text x="165" y="15"
                  text-anchor="middle">
              CENTRE
            </text>

            <text x="310" y="195"
                  text-anchor="end">
              RIGHT
            </text>

          </g>

        </svg>

      </div>

      <div class="radar-reading">

        <div class="angle" id="angle">--</div>

        <div class="small-label">
          COMMANDED SERVO POSITION
        </div>

      </div>

      <div class="info-row">
        <span>Human detection</span>
        <strong id="person">--</strong>
      </div>

      <div class="info-row">
        <span>Target direction</span>
        <strong id="direction">--</strong>
      </div>

      <div class="info-row">
        <span>Target angle</span>
        <strong id="targetAngle">--</strong>
      </div>

      <div class="info-row">
        <span>Tracking status</span>
        <strong id="tracking">--</strong>
      </div>

      <div class="info-row">
        <span>Vision engine</span>
        <strong>YOLOv8 + IruCam</strong>
      </div>

    </section>

    <!-- MODULE 3 -->

    <section class="card" id="speedModule">

      <div class="module-index">
        03 / CLIMATE INTELLIGENCE
      </div>

      <div class="card-header">

        <div class="card-title">
          Adaptive Speed
        </div>

        <span class="chip">AUTO</span>

      </div>

      <div class="card-description">
        Temperature and humidity adaptation
      </div>

      <div class="speed-gauge">

        <svg viewBox="0 0 260 215">

          <defs>

            <linearGradient id="speedMetal"
                x1="0%" y1="100%" x2="100%" y2="0%">

              <stop offset="0%" stop-color="#666"/>
              <stop offset="35%" stop-color="#aaaaaa"/>
              <stop offset="65%" stop-color="#ffffff"/>
              <stop offset="100%" stop-color="#999"/>

            </linearGradient>

          </defs>

          <path d="M59.3 180.7
                   A100 100 0 1 1 200.7 180.7"
                stroke="#303030"
                stroke-width="16"
                stroke-linecap="round"
                fill="none"/>

          <path id="speedArc"
                d="M59.3 180.7
                   A100 100 0 1 1 200.7 180.7"
                pathLength="100"
                stroke="url(#speedMetal)"
                stroke-width="16"
                stroke-dasharray="100"
                stroke-dashoffset="100"
                stroke-linecap="round"
                fill="none"/>

          <g fill="#999999" font-size="11">

            <text x="37" y="205">0%</text>

            <text x="130" y="40"
                  text-anchor="middle">
              50%
            </text>

            <text x="223" y="205"
                  text-anchor="end">
              100%
            </text>

          </g>

        </svg>

        <div class="gauge-reading">

          <div class="speed-big" id="speed">--</div>

          <div class="small-label">MOTOR PWM</div>

        </div>

      </div>

      <div class="speed-mode" id="speedMode">
        --
      </div>

      <div class="info-row">
        <span>Climate target</span>
        <strong id="targetSpeed">--</strong>
      </div>

      <div class="info-row">
        <span>Temperature threshold</span>
        <strong>30°C</strong>
      </div>

      <div class="info-row">
        <span>Humidity compensation</span>
        <strong>ENABLED</strong>
      </div>

      <div class="info-row">
        <span>Motor driver</span>
        <strong>L298N</strong>
      </div>

      <div class="info-row">
        <span>PWM controller</span>
        <strong id="pwmStatus">--</strong>
      </div>

    </section>

  </div>

  <!-- LIVE ANALYTICS -->

  <section id="analytics">

    <div class="section-heading">

      <h2>Environmental analytics</h2>

      <div class="button-row">

        <button class="action-btn"
                onclick="clearCharts()">
          Reset charts
        </button>

        <button class="action-btn"
                onclick="exportCSV()">
          Export CSV
        </button>

      </div>

    </div>

    <div class="analytics-grid">

      <div class="card">

        <div class="chart-header">
          <div class="chart-title">Temperature</div>
          <div class="chart-value" id="chartTemp">--</div>
        </div>

        <div class="card-description">
          Room temperature in °C
        </div>

        <canvas id="tempChart"></canvas>

        <div class="chart-footer">
          <span>History</span>
          <span>LIVE</span>
        </div>

      </div>

      <div class="card">

        <div class="chart-header">
          <div class="chart-title">Humidity</div>
          <div class="chart-value" id="chartHum">--</div>
        </div>

        <div class="card-description">
          Relative humidity in %
        </div>

        <canvas id="humChart"></canvas>

        <div class="chart-footer">
          <span>History</span>
          <span>LIVE</span>
        </div>

      </div>

      <div class="card">

        <div class="chart-header">
          <div class="chart-title">Motor output</div>
          <div class="chart-value" id="chartSpeed">--</div>
        </div>

        <div class="card-description">
          Applied PWM duty cycle
        </div>

        <canvas id="speedChart"></canvas>

        <div class="chart-footer">
          <span>History</span>
          <span>LIVE</span>
        </div>

      </div>

    </div>

    <!-- COMBINED GRAPH -->

    <div class="card combined-card">

      <div class="card-header">

        <div>

          <div class="card-title">
            Climate response correlation
          </div>

          <div class="card-description">
            Environmental conditions versus motor output
          </div>

        </div>

        <span class="chip" id="sampleCount">
          0 SAMPLES
        </span>

      </div>

      <div class="legend">

        <label>
          <input type="checkbox" id="showTemp" checked
                 onchange="renderCharts()">
          Temperature (°C)
        </label>

        <label>
          <input type="checkbox" id="showHum" checked
                 onchange="renderCharts()">
          Humidity (%)
        </label>

        <label>
          <input type="checkbox" id="showSpeed" checked
                 onchange="renderCharts()">
          Motor PWM (%)
        </label>

        <label>
          <input type="checkbox" id="showTarget"
                 onchange="renderCharts()">
          Target PWM (%)
        </label>

      </div>

      <canvas id="combinedChart"
              style="height:280px"></canvas>

      <div class="chart-footer">
        <span>Latest 120 recorded samples</span>
        <span id="graphReading">
          Hover over chart for values
        </span>
      </div>

    </div>

  </section>

  <!-- DECISION MATRIX AND LOGS -->

  <div class="section-heading">

    <h2>System intelligence</h2>

    <div class="section-meta">
      AUTOMATION DECISION ENGINE
    </div>

  </div>

  <div class="bottom-grid">

    <section class="card" id="climate">

      <div class="card-title">
        Climate control matrix
      </div>

      <div class="card-description">
        Selected operating rule is highlighted
      </div>

      <div class="table-wrapper">

        <table>

          <thead>

            <tr>
              <th>Temperature</th>
              <th>RH &lt;60%</th>
              <th>RH 60–&lt;75%</th>
              <th>RH ≥75%</th>
            </tr>

          </thead>

          <tbody>

            <tr>

              <td>Below 30°C</td>

              <td class="rule" id="rule45">
                45%
              </td>

              <td class="rule" id="rule65">
                65%
              </td>

              <td class="rule" id="rule80">
                80%
              </td>

            </tr>

            <tr>

              <td>30°C and above</td>

              <td class="rule"
                  id="rule100"
                  colspan="3"
                  style="text-align:center">
                100% MAXIMUM
              </td>

            </tr>

          </tbody>

        </table>

      </div>

      <div class="decision" id="decision">
        Waiting for environmental readings.
      </div>

      <div class="card-description">
        Motor control is enabled by PIR motion or
        camera-detected human presence. Automatic
        shutdown occurs after 30 seconds of absence.
      </div>

    </section>

    <section class="card" id="logs">

      <div class="card-header">

        <div class="card-title">
          System activity
        </div>

        <div class="button-row">

          <button class="action-btn"
                  onclick="clearLogs()">
            Clear
          </button>

          <button class="action-btn"
                  onclick="exportLogs()">
            Export
          </button>

        </div>

      </div>

      <div class="card-description">
        Timestamped automation events
      </div>

      <div class="log-list" id="eventLog"></div>

    </section>

  </div>

  <!-- HARDWARE ARCHITECTURE -->

  <section id="hardware">

    <div class="section-heading">

      <h2>System architecture</h2>

      <span class="section-meta">
        AI + IOT + EMBEDDED SYSTEMS
      </span>

    </div>

    <div class="card">

      <div class="card-title">
        Computer vision pipeline
      </div>

      <div class="architecture">

        <div class="arch-node">
          <strong>iPhone</strong>
          <small>IruCam video</small>
        </div>

        <div class="arch-arrow">→</div>

        <div class="arch-node">
          <strong>Python + YOLO</strong>
          <small>Human detection</small>
        </div>

        <div class="arch-arrow">→</div>

        <div class="arch-node">
          <strong>ESP32</strong>
          <small>Wi-Fi HTTP control</small>
        </div>

        <div class="arch-arrow">→</div>

        <div class="arch-node">
          <strong>MG995</strong>
          <small>Directional rotation</small>
        </div>

      </div>

      <div class="card-title" style="margin-top:30px">
        Embedded automation pipeline
      </div>

      <div class="architecture">

        <div class="arch-node">
          <strong>PIR + DHT22</strong>
          <small>Environmental sensing</small>
        </div>

        <div class="arch-arrow">→</div>

        <div class="arch-node">
          <strong>ESP32</strong>
          <small>Decision engine</small>
        </div>

        <div class="arch-arrow">→</div>

        <div class="arch-node">
          <strong>L298N</strong>
          <small>PWM motor driver</small>
        </div>

        <div class="arch-arrow">→</div>

        <div class="arch-node">
          <strong>DC Fan</strong>
          <small>Adaptive airflow</small>
        </div>

      </div>

      <div class="hardware-strip">

        <div class="hardware-chip">MCU <b>ESP32</b></div>

        <div class="hardware-chip">SENSOR <b>DHT22</b></div>

        <div class="hardware-chip">MOTION <b>PIR</b></div>

        <div class="hardware-chip">SERVO <b>MG995</b></div>

        <div class="hardware-chip">DRIVER <b>L298N</b></div>

        <div class="hardware-chip">VISION <b>YOLOv8</b></div>

        <div class="hardware-chip">
          NETWORK <b id="deviceIP">--</b>
        </div>

      </div>

    </div>

  </section>

  <footer class="footer">

    <span>
      <span class="footer-brand">ATOM</span>
      &nbsp; / &nbsp; Platinum Edition
    </span>

    <span>
      Intelligent Airflow Management System
    </span>

  </footer>

</main>

<script>

/* =====================================
   DASHBOARD CONFIGURATION
===================================== */

const $ = id => document.getElementById(id);

const MAX_SAMPLES = 120;

const REVERSE_SERVO = true;

const MIN_ANGLE = 45;
const MAX_ANGLE = 135;

const samples = [];
const logs = [];

let previous = null;
let connected = false;

const GREEN = '#8bd4a5';
const RED = '#e58c8c';
const SILVER = '#dddddd';
const MUTED = '#888888';

function clamp(v, min, max) {
  return Math.max(min, Math.min(max, v));
}

function valid(v) {
  return typeof v === 'number' &&
         Number.isFinite(v);
}

function format(v, unit) {
  return valid(v)
    ? v.toFixed(1) + unit
    : '--';
}

function text(id, value) {
  $(id).textContent = value;
}

function color(id, value) {
  $(id).style.color = value;
}

function bar(id, value) {
  $(id).style.width =
    clamp(value, 0, 100) + '%';
}

function chip(id, value, active, error = false) {

  const el = $(id);

  el.textContent = value;

  el.className = 'chip';

  if (active) el.classList.add('on');

  if (error) el.classList.add('error');
}

/* =====================================
   SYSTEM EVENT LOG
===================================== */

function addLog(message, c = SILVER) {

  const time = new Date();

  logs.push({
    time: time.toISOString(),
    message: message
  });

  if (logs.length > 100) logs.shift();

  const entry = document.createElement('div');
  entry.className = 'log-entry';

  const dot = document.createElement('span');
  dot.className = 'log-dot';
  dot.style.background = c;

  const content = document.createElement('div');

  const msg = document.createElement('div');
  msg.className = 'log-message';
  msg.textContent = message;

  const stamp = document.createElement('div');
  stamp.className = 'log-time';
  stamp.textContent = time.toLocaleTimeString();

  content.appendChild(msg);
  content.appendChild(stamp);

  entry.appendChild(dot);
  entry.appendChild(content);

  $('eventLog').prepend(entry);

  while ($('eventLog').children.length > 50) {
    $('eventLog').lastChild.remove();
  }
}

function clearLogs() {

  logs.length = 0;

  $('eventLog').innerHTML = '';

  addLog('System activity log cleared');
}

/* =====================================
   DATA EXPORT
===================================== */

function downloadFile(name, content, mime) {

  const blob = new Blob(
    [content],
    {type: mime}
  );

  const url = URL.createObjectURL(blob);

  const a = document.createElement('a');

  a.href = url;
  a.download = name;

  document.body.appendChild(a);

  a.click();

  a.remove();

  setTimeout(() => {
    URL.revokeObjectURL(url);
  }, 1000);
}

function exportCSV() {

  let csv =
    'Timestamp,Temperature_C,Humidity_Percent,' +
    'Applied_PWM,Target_PWM,Servo_Angle\n';

  samples.forEach(s => {

    csv += [
      s.time,
      s.temp ?? '',
      s.hum ?? '',
      s.speed ?? '',
      s.target ?? '',
      s.angle ?? ''
    ].join(',') + '\n';

  });

  downloadFile(
    'ATOM_Telemetry.csv',
    csv,
    'text/csv'
  );

  addLog('Telemetry exported to CSV');
}

function exportLogs() {

  const content = logs.map(l =>
    l.time + ' | ' + l.message
  ).join('\n');

  downloadFile(
    'ATOM_System_Log.txt',
    content,
    'text/plain'
  );
}

function clearCharts() {

  samples.length = 0;

  text('sampleCount', '0 SAMPLES');

  renderCharts();

  addLog('Analytics history reset');
}

/* =====================================
   NATIVE CANVAS CHART ENGINE
===================================== */

function drawChart(id, series, minY, maxY, dual = false) {

  const canvas = $(id);

  const rect = canvas.getBoundingClientRect();

  const w = Math.max(100, rect.width);
  const h = Math.max(100, rect.height);

  const ratio = Math.min(
    window.devicePixelRatio || 1,
    2
  );

  canvas.width = Math.round(w * ratio);
  canvas.height = Math.round(h * ratio);

  const ctx = canvas.getContext('2d');

  ctx.scale(ratio, ratio);

  const left = 35;
  const right = w - (dual ? 35 : 12);
  const top = 12;
  const bottom = h - 27;

  const gw = right - left;
  const gh = bottom - top;

  ctx.font = '10px Segoe UI';

  // Horizontal grid

  for (let i = 0; i <= 4; i++) {

    const y = top + gh * i / 4;

    ctx.strokeStyle = '#303030';

    ctx.lineWidth = 1;

    ctx.setLineDash([3,5]);

    ctx.beginPath();

    ctx.moveTo(left,y);
    ctx.lineTo(right,y);

    ctx.stroke();

    ctx.setLineDash([]);

    ctx.fillStyle = '#888888';
    ctx.textAlign = 'right';

    ctx.fillText(
      Math.round(
        maxY - (maxY-minY)*i/4
      ),
      left - 7,
      y + 4
    );

    if (dual) {

      ctx.textAlign = 'left';

      ctx.fillText(
        Math.round(80 - 120*i/4),
        right + 7,
        y + 4
      );
    }
  }

  // Vertical grid

  for (let i = 0; i <= 5; i++) {

    const x = left + gw * i / 5;

    ctx.strokeStyle = '#222222';

    ctx.beginPath();

    ctx.moveTo(x,top);
    ctx.lineTo(x,bottom);

    ctx.stroke();
  }

  ctx.save();

  ctx.beginPath();

  ctx.rect(left,top,gw,gh);

  ctx.clip();

  series.forEach(s => {

    const data = samples.map(v => v[s.key]);

    const lo = s.min ?? minY;
    const hi = s.max ?? maxY;

    const segments = [];
    let points = [];

    data.forEach((v,i) => {

      if (!valid(v)) {

        if (points.length) {
          segments.push(points);
        }

        points = [];

      } else {

        points.push({

          x: left + gw *
             (MAX_SAMPLES - data.length + i) /
             (MAX_SAMPLES - 1),

          y: bottom - gh *
             (v-lo)/(hi-lo)

        });

      }

    });

    if (points.length) {
      segments.push(points);
    }

    segments.forEach(segment => {

      if (s.fill && segment.length > 1) {

        const grad = ctx.createLinearGradient(
          0,top,0,bottom
        );

        grad.addColorStop(0,s.color+'28');
        grad.addColorStop(1,s.color+'00');

        ctx.beginPath();

        ctx.moveTo(segment[0].x,bottom);

        segment.forEach(p => {
          ctx.lineTo(p.x,p.y);
        });

        ctx.lineTo(
          segment[segment.length-1].x,
          bottom
        );

        ctx.closePath();

        ctx.fillStyle = grad;

        ctx.fill();
      }

      ctx.beginPath();

      segment.forEach((p,i) => {

        if (i === 0) {
          ctx.moveTo(p.x,p.y);
        } else {
          ctx.lineTo(p.x,p.y);
        }

      });

      ctx.strokeStyle = s.color;

      ctx.lineWidth = s.width || 2;

      ctx.setLineDash(s.dash || []);

      ctx.lineCap = 'round';
      ctx.lineJoin = 'round';

      ctx.stroke();

      ctx.setLineDash([]);

      const last = segment[segment.length-1];

      ctx.beginPath();

      ctx.arc(last.x,last.y,3,0,Math.PI*2);

      ctx.fillStyle = s.color;

      ctx.fill();

    });

  });

  ctx.restore();

  ctx.fillStyle = '#888888';

  ctx.textAlign = 'left';

  ctx.fillText('HISTORY',left,h-5);

  ctx.textAlign = 'right';

  ctx.fillText('LATEST',right,h-5);
}

function renderCharts() {

  const temps = samples.map(s => s.temp)
                       .filter(valid);

  drawChart(
    'tempChart',
    [{
      key:'temp',
      color:'#d8d8d8',
      fill:true
    }],
    Math.min(0,...temps),
    Math.max(50,...temps)
  );

  drawChart(
    'humChart',
    [{
      key:'hum',
      color:'#c0c0c0',
      fill:true
    }],
    0,100
  );

  drawChart(
    'speedChart',
    [{
      key:'speed',
      color:'#ffffff',
      fill:true
    }],
    0,100
  );

  const combined = [];

  if ($('showTemp').checked) {

    combined.push({
      key:'temp',
      color:'#888888',
      min:-40,
      max:80,
      width:2
    });
  }

  if ($('showHum').checked) {

    combined.push({
      key:'hum',
      color:'#bcbcbc',
      dash:[6,4]
    });
  }

  if ($('showSpeed').checked) {

    combined.push({
      key:'speed',
      color:'#ffffff',
      width:2.8,
      fill:true
    });
  }

  if ($('showTarget').checked) {

    combined.push({
      key:'target',
      color:'#737373',
      dash:[2,5]
    });
  }

  drawChart(
    'combinedChart',
    combined,
    0,100,true
  );
}

/* CHART HOVER VALUES */

$('combinedChart').addEventListener(
  'pointermove',
  event => {

    if (!samples.length) return;

    const rect =
      $('combinedChart').getBoundingClientRect();

    const fraction = clamp(
      (event.clientX-rect.left-35) /
      Math.max(1,rect.width-70),
      0,1
    );

    const index =
      Math.round(fraction*(MAX_SAMPLES-1))
      - (MAX_SAMPLES-samples.length);

    if (index < 0 || index >= samples.length) {

      text(
        'graphReading',
        'No sample at this position'
      );

      return;
    }

    const s = samples[index];

    text(
      'graphReading',

      new Date(s.time).toLocaleTimeString()
      + ' | '
      + format(s.temp,'°C')
      + ' | '
      + format(s.hum,'% RH')
      + ' | PWM '
      + (s.speed ?? '--')
      + '%'
    );

  }
);

$('combinedChart').addEventListener(
  'pointerleave',
  () => text(
    'graphReading',
    'Hover over chart for values'
  )
);

/* =====================================
   SMOOTH RADAR ANIMATION
===================================== */

let visualAngle = 90;
let visualTarget = 90;

let requestedAngle = 90;
let requestedTarget = 90;

function angleRotation(a) {

  const sign = REVERSE_SERVO ? -1 : 1;

  const range = a >= 90
    ? MAX_ANGLE - 90
    : 90 - MIN_ANGLE;

  return clamp(
    (a-90) / range * 90 * sign,
    -90,90
  );
}

const reducedMotion = window.matchMedia(
  '(prefers-reduced-motion: reduce)'
).matches;

function animateRadar() {

  const smooth = reducedMotion ? 1 : 0.12;

  visualAngle +=
    (requestedAngle-visualAngle)*smooth;

  visualTarget +=
    (requestedTarget-visualTarget)*smooth;

  const rotation = angleRotation(visualAngle);
  const target = angleRotation(visualTarget);

  $('radarNeedle').setAttribute(
    'transform',
    'rotate('+rotation+' 165 170)'
  );

  $('radarBeam').setAttribute(
    'transform',
    'rotate('+rotation+' 165 170)'
  );

  $('radarTarget').setAttribute(
    'transform',
    'rotate('+target+' 165 170)'
  );

  requestAnimationFrame(animateRadar);
}

/* =====================================
   CONNECTION MANAGEMENT
===================================== */

function connectionState(online) {

  color(
    'connection',
    online ? GREEN : RED
  );

  text(
    'connectionText',
    online ? 'SYSTEM ONLINE' : 'CONNECTION LOST'
  );
}

/* =====================================
   MAIN TELEMETRY UPDATE
===================================== */

function applyData(d) {

  const speed = clamp(
    Number(d.speed) || 0,0,100
  );

  const fanOn = Boolean(d.fan_on) && speed > 0;

  const motion = Boolean(d.motion);
  const person = Boolean(d.person);
  const tracking = Boolean(d.tracking);

  const angle = valid(d.servo_angle)
    ? d.servo_angle : null;

  const targetAngle = valid(d.target_angle)
    ? d.target_angle : null;

  const remaining = clamp(
    Number(d.remaining) || 0,0,30
  );

  /* LIVE ENVIRONMENT */

  text('temp',format(d.temperature,'°C'));

  text('humidity',format(d.humidity,'%'));

  bar(
    'tempBar',
    valid(d.temperature)
      ? d.temperature*2 : 0
  );

  bar(
    'humBar',
    valid(d.humidity)
      ? d.humidity : 0
  );

  text(
    'motion',

    !d.pir_ready
      ? 'WARMING UP'
      : motion
        ? 'DETECTED'
        : 'NO MOTION'
  );

  color(
    'motion',
    motion ? GREEN : SILVER
  );

  text(
    'motionCaption',

    !d.pir_ready
      ? 'Sensor stabilization'
      : motion
        ? 'Movement detected'
        : 'Monitoring environment'
  );

  bar('motionBar',motion ? 100 : 0);

  text('motorOutput',speed+'%');

  bar('outputBar',speed);

  /* MOTION AUTOMATION */

  chip(
    'fanChip',
    fanOn ? 'RUNNING' : 'STANDBY',
    fanOn
  );

  text(
    'fanStatus',
    fanOn ? 'AIRFLOW ACTIVE' : 'SYSTEM STANDBY'
  );

  $('fanShell').classList.toggle(
    'running',
    fanOn
  );

  $('fanRotor').style.animationPlayState =
    fanOn ? 'running' : 'paused';

  $('fanRotor').style.animationDuration =
    Math.max(0.2,1.9-speed*0.017)+'s';

  text(
    'motion2',
    motion ? 'DETECTED' : 'NO MOTION'
  );

  color(
    'motion2',
    motion ? GREEN : MUTED
  );

  text(
    'presence2',
    person ? 'DETECTED' : 'NOT DETECTED'
  );

  color(
    'presence2',
    person ? GREEN : MUTED
  );

  /* COUNTDOWN */

  text(
    'countdown',
    fanOn ? remaining+'s' : '--'
  );

  $('timerArc').style.strokeDashoffset =
    fanOn ? 100-remaining/30*100 : 100;

  const timerWarning =
    fanOn && !motion && !person &&
    remaining <= 5;

  $('timerArc').style.stroke =
    timerWarning ? RED : SILVER;

  color(
    'countdown',
    timerWarning ? RED : SILVER
  );

  text(
    'timerCaption',

    !fanOn
      ? 'Waiting for human presence'
      : motion || person
        ? 'Presence active - timer refreshed'
        : 'Automatic shutdown in progress'
  );

  /* AI TRACKING */

  chip(
    'trackingChip',
    tracking ? 'TRACKING' : 'HOLDING',
    tracking
  );

  text(
    'person',
    person ? 'DETECTED' : 'NOT DETECTED'
  );

  color(
    'person',
    person ? GREEN : MUTED
  );

  text(
    'tracking',
    tracking ? 'AI ACTIVE' : 'HOLDING'
  );

  color(
    'tracking',
    tracking ? GREEN : MUTED
  );

  text(
    'angle',
    angle === null ? '--' : angle+'°'
  );

  text(
    'targetAngle',
    targetAngle === null
      ? '--' : targetAngle+'°'
  );

  if (angle !== null) {
    requestedAngle = angle;
  }

  if (targetAngle !== null) {
    requestedTarget = targetAngle;
  }

  $('radarTarget').style.opacity =
    tracking ? '1' : '0';

  $('radarBeam').style.opacity =
    tracking ? '1' : '.2';

  let direction = '--';

  if (!tracking) {

    direction = 'HOLDING';

  } else if (targetAngle !== null) {

    const rotation = angleRotation(targetAngle);

    direction = rotation < -12
      ? 'LEFT'
      : rotation > 12
        ? 'RIGHT'
        : 'CENTRE';
  }

  text('direction',direction);

  /* ADAPTIVE SPEED */

  text('speed',speed+'%');

  text(
    'speedMode',
    d.speed_mode || 'OFF'
  );

  $('speedArc').style.strokeDashoffset =
    100-speed;

  text(
    'targetSpeed',
    valid(d.target_speed)
      ? d.target_speed+'%'
      : '--'
  );

  text(
    'pwmStatus',
    d.pwm_ready ? 'OPERATIONAL' : 'ERROR'
  );

  color(
    'pwmStatus',
    d.pwm_ready ? GREEN : RED
  );

  /* CLIMATE DECISION */

  const sensorValid =
    valid(d.temperature) &&
    valid(d.humidity);

  [45,65,80,100].forEach(v => {

    $('rule'+v).classList.toggle(
      'active',
      sensorValid &&
      d.target_speed === v
    );

  });

  let decision = '';

  if (!d.pwm_ready) {

    decision =
      'PWM controller error. Check motor control.';

  } else if (!sensorValid) {

    decision =
      'DHT22 reading unavailable. ' +
      'Firmware fallback target: ' +
      (d.target_speed ?? '--') + '%.';

  } else if (d.temperature >= 30) {

    decision =
      'Temperature is at or above 30°C. ' +
      'Maximum airflow selected.';

  } else if (d.humidity >= 75) {

    decision =
      'High relative humidity detected. ' +
      '80% target PWM selected.';

  } else if (d.humidity >= 60) {

    decision =
      'Elevated humidity detected. ' +
      '65% target PWM selected.';

  } else {

    decision =
      'Temperature and humidity below thresholds. ' +
      '45% target PWM selected.';

  }

  if (!fanOn) {

    decision += ' Motor currently off.';

  } else if (!motion && !person) {

    decision +=
      ' Shutdown in '+remaining+' seconds.';

  }

  if (fanOn &&
      speed === 100 &&
      d.target_speed < 100) {

    decision +=
      ' Applied PWM is temporarily above climate target.';
  }

  text('decision',decision);

  /* TELEMETRY HISTORY */

  samples.push({

    time: new Date().toISOString(),

    temp: valid(d.temperature)
      ? d.temperature : null,

    hum: valid(d.humidity)
      ? d.humidity : null,

    speed: speed,

    target: valid(d.target_speed)
      ? d.target_speed : null,

    angle: angle

  });

  if (samples.length > MAX_SAMPLES) {
    samples.shift();
  }

  text(
    'sampleCount',
    samples.length+' / '+MAX_SAMPLES+' SAMPLES'
  );

  text(
    'chartTemp',
    format(d.temperature,'°C')
  );

  text(
    'chartHum',
    format(d.humidity,'%')
  );

  text('chartSpeed',speed+'%');

  renderCharts();

  /* ACTIVITY LOGGING */

  if (previous === null) {

    addLog('Live telemetry established',GREEN);

  } else {

    if (previous.motion !== d.motion) {

      addLog(
        motion
          ? 'PIR motion detected'
          : 'PIR motion ended',

        motion ? GREEN : SILVER
      );
    }

    if (previous.person !== d.person) {

      addLog(
        person
          ? 'Camera detected human presence'
          : 'Camera human presence ended'
      );
    }

    if (previous.fan_on !== d.fan_on) {

      addLog(
        d.fan_on
          ? 'Fan automatically activated'
          : 'Fan automatically switched off'
      );
    }

    if (previous.tracking !== d.tracking) {

      addLog(
        tracking
          ? 'AI directional tracking activated'
          : 'AI tracking stopped - servo holding'
      );
    }

    if (previous.speed !== d.speed) {

      addLog(
        'Motor output: '+
        previous.speed+'% → '+d.speed+'%'
      );
    }

    if (previous.target_speed !== d.target_speed) {

      addLog(
        'Climate target updated to '+
        d.target_speed+'%'
      );
    }

    if (valid(previous.temperature) &&
        !valid(d.temperature)) {

      addLog(
        'DHT22 temperature reading unavailable',
        RED
      );
    }

    if (previous.pwm_ready !== d.pwm_ready) {

      addLog(
        d.pwm_ready
          ? 'PWM controller operational'
          : 'PWM controller error',

        d.pwm_ready ? GREEN : RED
      );
    }

    const previousPresence =
      previous.motion || previous.person;

    const currentPresence =
      motion || person;

    if (fanOn &&
        previousPresence &&
        !currentPresence) {

      addLog('30-second shutdown countdown started');

    }

    if (fanOn &&
        !previousPresence &&
        currentPresence) {

      addLog('Presence restored - timer reset');

    }

  }

  previous = d;

  text(
    'lastUpdate',
    'Last telemetry received: '+
    new Date().toLocaleTimeString()
  );
}

/* =====================================
   ESP32 API
===================================== */

async function updateDashboard() {

  const controller = new AbortController();

  const timeout = setTimeout(
    () => controller.abort(),
    2500
  );

  try {

    const response = await fetch(
      '/status',
      {
        cache:'no-store',
        signal:controller.signal
      }
    );

    if (!response.ok) {
      throw new Error('ESP32 unavailable');
    }

    const data = await response.json();

    if (
      typeof data.fan_on !== 'boolean' ||
      !valid(data.speed)
    ) {
      throw new Error('Invalid telemetry');
    }

    applyData(data);

    if (!connected) {

      addLog(
        'ESP32 connection established',
        GREEN
      );
    }

    connected = true;

    connectionState(true);

  } catch(error) {

    if (connected) {

      addLog(
        'Telemetry connection interrupted',
        RED
      );

      samples.push({

        time:new Date().toISOString(),
        temp:null,
        hum:null,
        speed:null,
        target:null,
        angle:null

      });

      if (samples.length > MAX_SAMPLES) {
        samples.shift();
      }

      renderCharts();
    }

    connected = false;

    connectionState(false);

    $('fanRotor').style.animationPlayState =
      'paused';

    chip('fanChip','UNKNOWN',false);

    chip(
      'trackingChip',
      'OFFLINE',
      false,true
    );

    text(
      'fanStatus',
      'TELEMETRY UNAVAILABLE'
    );

    text(
      'timerCaption',
      'Connection lost - last known readings'
    );

    text(
      'lastUpdate',
      'OFFLINE — displayed readings may be stale'
    );

    $('radarTarget').style.opacity = '0';

  } finally {

    clearTimeout(timeout);

    setTimeout(updateDashboard,1000);
  }
}

/* =====================================
   INITIALIZATION
===================================== */

function updateClock() {

  const now = new Date();

  text(
    'clock',
    now.toLocaleDateString('en-IN',{
      day:'numeric',
      month:'short',
      year:'numeric'
    })+
    ' | '+
    now.toLocaleTimeString('en-IN')
  );
}

document.querySelectorAll('.nav-link')
.forEach(link => {

  link.addEventListener('click',() => {

    document.querySelectorAll('.nav-link')
      .forEach(el => {
        el.classList.remove('active');
      });

    link.classList.add('active');

  });

});

window.addEventListener(
  'resize',
  renderCharts
);

text(
  'deviceIP',
  window.location.hostname || 'LOCAL'
);

text(
  'sidebarIP',
  window.location.hostname || 'LOCAL'
);

addLog('ATOM Platinum interface initialized');

updateClock();

setInterval(updateClock,1000);

renderCharts();

animateRadar();

updateDashboard();

</script>

</body>
</html>


)ATOMHTML";

// ==========================================
// HUMAN TRACKING API
// Compatible with existing Python code
// ==========================================

void handleTracking() {

  if (!server.hasArg("person")) {

    server.send(
      400, "text/plain", "Missing person"
    );

    return;
  }

  String person = server.arg("person");

  if (person != "0" && person != "1") {

    server.send(
      400, "text/plain", "Invalid person"
    );

    return;
  }

  if (person == "1") {

    if (!server.hasArg("angle")) {

      server.send(
        400, "text/plain", "Missing angle"
      );

      return;
    }

    String value = server.arg("angle");

    if (value.length() == 0 ||
        value.length() > 3) {

      server.send(
        400, "text/plain", "Invalid angle"
      );

      return;
    }

    for (unsigned int i = 0;
         i < value.length(); i++) {

      if (!isDigit(value[i])) {

        server.send(
          400, "text/plain", "Invalid angle"
        );

        return;
      }
    }

    targetAngle = constrain(
      value.toInt(),
      minAngle,
      maxAngle
    );

    personDetected = true;

  } else {

    personDetected = false;
  }

  lastTracking = millis();

  server.send(200, "text/plain", "OK");
}

// ==========================================
// LIVE DASHBOARD JSON API
// ==========================================

void handleStatus() {

  String json = "{";

  json.reserve(500);

  json += "\"temperature\":";

  if (isnan(temperature)) {
    json += "null";
  } else {
    json += String(temperature, 1);
  }

  json += ",\"humidity\":";

  if (isnan(humidity)) {
    json += "null";
  } else {
    json += String(humidity, 1);
  }

  json += ",\"motion\":";
  json += (pirMotion ? "true" : "false");

  json += ",\"pir_ready\":";
  json += (pirReady ? "true" : "false");

  json += ",\"person\":";
  json += (trackingActive ? "true" : "false");

  json += ",\"tracking\":";
  json += (trackingActive ? "true" : "false");

  json += ",\"fan_on\":";
  json += (fanRunning && pwmReady
           ? "true" : "false");

  json += ",\"pwm_ready\":";
  json += (pwmReady ? "true" : "false");

  json += ",\"speed\":";
  json += String(currentSpeed);

  json += ",\"target_speed\":";
  json += String(targetSpeed);

  json += ",\"servo_angle\":";
  json += String(servoAngle);

  json += ",\"target_angle\":";
  json += String(targetAngle);

  json += ",\"remaining\":";
  json += String(getRemainingTime());

  json += ",\"speed_mode\":\"";
  json += getSpeedMode(currentSpeed);
  json += "\"";

  json += "}";

  server.sendHeader(
    "Cache-Control", "no-store"
  );

  server.send(
    200, "application/json", json
  );
}

// ==========================================
// WEB SERVER ROUTES
// ==========================================

void setupServer() {

  server.on("/", HTTP_GET, []() {

    server.send_P(
      200, "text/html", DASHBOARD
    );

  });

  server.on(
    "/track",
    HTTP_GET,
    handleTracking
  );

  server.on(
    "/status",
    HTTP_GET,
    handleStatus
  );
}

// ==========================================
// SETUP
// ==========================================

void setup() {

  Serial.begin(115200);

  pinMode(PIR_PIN, INPUT);
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);

  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);

  // Original working MG995 configuration

  ESP32PWM::allocateTimer(0);

  fanServo.setPeriodHertz(50);
  fanServo.attach(SERVO_PIN, 1000, 2000);
  fanServo.write(90);

  // Independent motor PWM

  setupMotorPWM();
  setFanSpeed(0);

  dht.begin();

  // WiFi connection

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid, password);

  setupServer();

  startTime = millis();

  Serial.println();
  Serial.println("============================");
  Serial.println(" ATOM - AI SMART FAN SYSTEM");
  Serial.println("============================");

  Serial.print("Motor PWM: ");
  Serial.println(pwmReady ? "READY" : "ERROR");

  Serial.println("Connecting WiFi...");
  Serial.println("PIR warming up: 30 sec");
  Serial.println("Auto OFF: 30 sec");
}

// ==========================================
// MAIN LOOP
// ==========================================

void loop() {

  // ========================================
  // WIFI SERVER
  // ========================================

  if (WiFi.status() == WL_CONNECTED) {

    if (!serverStarted) {

      server.begin();
      serverStarted = true;

      Serial.println("WiFi Connected!");

      Serial.print("ESP32 IP: ");
      Serial.println(WiFi.localIP());

      Serial.print("Dashboard: http://");
      Serial.println(WiFi.localIP());
    }

    server.handleClient();

  } else {

    personDetected = false;

    if (serverStarted) {

      server.stop();
      serverStarted = false;
    }
  }

  unsigned long now = millis();

  // ========================================
  // MODULE 1: SMART EXHAUST FAN
  // ========================================

  pirReady =
    now - startTime >= warmupTime;

  pirMotion =
    pirReady &&
    digitalRead(PIR_PIN) == HIGH;

  trackingActive =
    personDetected &&
    now - lastTracking < trackingTimeout;

  bool humanPresent =
    pirMotion || trackingActive;

  if (humanPresent) {

    lastPresence = now;

    if (!fanRunning) {

      fanRunning = true;
      fanStart = now;

      setFanSpeed(100);

      Serial.println("HUMAN PRESENCE DETECTED");
      Serial.println("FAN ON");
    }
  }

  // Auto shutdown after 30 seconds

  if (fanRunning &&
      now - lastPresence >= motionTimeout) {

    fanRunning = false;

    setFanSpeed(0);

    Serial.println("NO PRESENCE FOR 30 SEC");
    Serial.println("FAN OFF");
  }

  // ========================================
  // MODULE 2: AI HUMAN TRACKING
  // ========================================

  if (fanRunning && trackingActive) {

    if (now - lastServo >= servoDelay) {

      lastServo = now;

      int error = targetAngle - servoAngle;

      if (abs(error) > 2) {

        if (error > 0) {
          servoAngle++;
        } else {
          servoAngle--;
        }

        servoAngle = constrain(
          servoAngle,
          minAngle,
          maxAngle
        );

        fanServo.write(servoAngle);
      }
    }
  }

  // No human = hold last servo position.
  // No automatic oscillation.

  // ========================================
  // MODULE 3: CLIMATE CONTROL
  // ========================================

  if (now - lastDHT >= 2500) {

    lastDHT = now;

    float t = dht.readTemperature();
    float h = dht.readHumidity();

    if (!isnan(t) && !isnan(h)) {

      temperature = t;
      humidity = h;

      targetSpeed = calculateSpeed(t, h);

    } else {

      temperature = NAN;
      humidity = NAN;

      // Fallback speed during sensor error

      targetSpeed = 45;

      Serial.println("DHT22 SENSOR ERROR");
    }
  }

  // Apply automatic motor speed

  if (fanRunning) {

    if (now - fanStart < boostTime) {

      setFanSpeed(100);

    } else {

      setFanSpeed(targetSpeed);
    }

  } else {

    setFanSpeed(0);
  }

  // ========================================
  // SERIAL MONITOR
  // ========================================

  if (now - lastSerial >= 2000) {

    lastSerial = now;

    Serial.println();
    Serial.println("============================");
    Serial.println(" ATOM LIVE SYSTEM STATUS");
    Serial.println("============================");

    Serial.print("Temperature : ");
    Serial.print(temperature, 1);
    Serial.println(" C");

    Serial.print("Humidity    : ");
    Serial.print(humidity, 1);
    Serial.println(" %");

    Serial.print("PIR Motion  : ");
    Serial.println(pirMotion ? "YES" : "NO");

    Serial.print("AI Human    : ");
    Serial.println(
      trackingActive ? "DETECTED" : "NO"
    );

    Serial.print("Fan Status  : ");
    Serial.println(
      fanRunning && pwmReady ? "ON" : "OFF"
    );

    Serial.print("Fan PWM     : ");
    Serial.print(currentSpeed);
    Serial.println(" %");

    Serial.print("Speed Mode  : ");
    Serial.println(getSpeedMode(currentSpeed));

    Serial.print("Target PWM  : ");
    Serial.print(targetSpeed);
    Serial.println(" %");

    Serial.print("Servo Angle : ");
    Serial.println(servoAngle);

    Serial.print("Target Angle: ");
    Serial.println(targetAngle);

    Serial.print("AI Tracking : ");
    Serial.println(
      trackingActive ? "ACTIVE" : "HOLDING"
    );

    Serial.print("Auto OFF In : ");
    Serial.print(getRemainingTime());
    Serial.println(" sec");

    Serial.print("WiFi Status : ");
    Serial.println(
      WiFi.status() == WL_CONNECTED
      ? "CONNECTED"
      : "DISCONNECTED"
    );

    Serial.println("============================");
  }

  delay(1);
}
