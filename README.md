![Air, Reimagined — AtomQuest smart fan](assets/images/air.svg)

A fan that starts when someone enters, turns toward a person and adjusts its speed to the room. One ESP32 controls the hardware. A Windows laptop processes a phone camera feed and sends the controller just two values over Wi-Fi — presence and angle.

**[Watch the prototype demo](https://kshitijsane3011-ship-it.github.io/Air-Reimagined/)** · [Firmware](firmware/Air-Reimagined_ESP32/Air-Reimagined_ESP32.ino) · [Vision client](computer_vision/Air-Reimagined_HumanTracking_python.py) · [Dashboard](dashboard/Air-Reimagined_Dashboard.html)

## How the fan responds

Three functions work together. The ESP32 can still detect motion and regulate fan speed when the laptop is offline.

**Presence and ventilation**  
The PIR sensor warms up for 30 seconds. Motion or a current camera detection starts the fan at full duty for three seconds. A positive tracking update expires after two seconds without a refresh. When both presence signals have been absent for 30 seconds, the motor stops.

**Human tracking**  
Iriun Webcam makes the phone camera available to OpenCV on the laptop. YOLOv8n detects people at a confidence threshold of 0.50 and inference size 320. When several people appear, the largest bounding box determines the target. Its horizontal centre maps to a servo angle from 45° to 135°.

The client reverses the direction for this mounting, applies 2.2× gain and blends the new angle equally with the last smoothed value. It ignores changes below 2° and sends commands at least 150 ms apart. The ESP32 moves by 1° per 25 ms while the error exceeds 2°. Losing the target holds the last position.

**Climate control**  
The ESP32 reads a DHT22 every 2.5 seconds. After startup boost, it applies the first matching rule below while the fan runs. Percentages represent commanded PWM duty, not measured RPM.

- At least 30 °C → **100%**
- Otherwise, humidity at least 75% → **80%**
- Otherwise, humidity at least 60% → **65%**
- Lower readings or sensor error → **45%**

## System architecture

```mermaid
flowchart TD
    P["Phone camera"] -->|Iriun Webcam| L["Windows laptop · OpenCV and YOLOv8n"]
    L -->|HTTP GET /track| E["ESP32"]
    M["PIR motion"] --> E
    T["DHT22"] --> E
    E -->|Servo angle| S["MG995 servo"]
    E -->|PWM| D["Motor driver"]
    D --> F["DC fan"]
    E -->|Dashboard and /status| B["Browser"]
```

## ESP32 signal connections

- **GPIO 19** — MG995 servo signal, 50 Hz, 1000–2000 µs pulse range.
- **GPIO 27** — PIR digital output.
- **GPIO 23** — DHT22 data.
- **GPIO 25** — Motor driver IN1, 100 Hz software PWM in 5% steps.
- **GPIO 26** — Motor driver IN2, held low.

This list covers the signals defined by the sketch. Confirm power, driver ratings and grounding against your own modules before connecting hardware.

## Run the prototype

### 1. Configure the ESP32

Install ESP32 board support in Arduino IDE, plus ESP32Servo, the DHT sensor library and its dependencies. From the repository root, run this once in PowerShell.

```powershell
Copy-Item .\firmware\Air-Reimagined_ESP32\secrets.example.h .\firmware\Air-Reimagined_ESP32\secrets.h
```

Enter your Wi-Fi details in the local `secrets.h`. Git ignores that file. Keep the example header free of credentials. Upload the sketch and read the controller IP in Serial Monitor at **115200 baud**. Check for the motor PWM ready message.

### 2. Check the live dashboard

Open `http://<esp32-ip>/` on the same network. The browser reads `/status` for sensor readings, fan duty, servo angles and the shutdown countdown. The dashboard supports charts and log exports. The ESP32 serves an embedded copy of the HTML. If you edit the standalone file, update the sketch's DASHBOARD string too.

### 3. Start human tracking on Windows

Connect the phone through Iriun Webcam. Set `ESP32_URL` in the Python script to the controller address, including http:// and no trailing slash. The supplied address is an example. Choose `CAMERA_INDEX` for the virtual webcam, starting with 0, 1 or 2. This client uses DirectShow.

```powershell
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
.\.venv\Scripts\python.exe .\computer_vision\Air-Reimagined_HumanTracking_python.py
```

Allow the first run to download yolov8n.pt or put the weights in the working directory. The script uses CUDA device 0 when available and falls back to CPU. Press **Q** in the camera window to stop tracking.

### 4. Verify behaviour

1. After PIR warm-up, move near the sensor with the vision client closed. Check for the startup boost and subsequent climate setting.
2. With the client running, cross the camera view. Compare the target and current angles on the dashboard. If movement is mirrored, adjust `REVERSE_SERVO`.
3. Leave the frame and clear the PIR area. The servo should hold position and the fan should stop after the presence timeout.

## Local interface

- `GET /` serves the dashboard.
- `GET /status` returns JSON telemetry.
- `GET /track?person=1&angle=90` reports a person and sets the target. The controller clamps valid numerical input to 45–135°.
- `GET /track?person=0` clears camera presence. PIR motion can still keep the fan running.

Use a trusted local network. The control interface has no authentication. Tracking picks the largest visible person on each frame and can switch targets. The controller reports commanded angles and duty without physical position or RPM feedback.

## Demo playback

The static player in [index.html](index.html) expects `assets/videos/Air-Reimagined_Video.mp4`. For local playback, open the page after copying the video. The public demo link uses GitHub Pages from the main branch root. This page plays the recording independently of the live ESP32 dashboard.
