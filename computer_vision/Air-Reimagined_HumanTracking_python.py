
import cv2
import time
import requests
import torch
from ultralytics import YOLO

# =====================================
# CONFIGURATION
# =====================================

CAMERA_INDEX = 0

ESP32_URL = "http://192.168.1.100"

MODEL_PATH = "yolov8n.pt"

CONFIDENCE = 0.50
IMAGE_SIZE = 320

MIN_ANGLE = 45
MAX_ANGLE = 135
CENTER_ANGLE = 90

REVERSE_SERVO = True

# Increased servo turning sensitivity
TILT_GAIN = 2.2

# Smooth and responsive tracking
SMOOTHING = 0.50
DEAD_ZONE = 2
SEND_INTERVAL = 0.15

DEVICE = 0 if torch.cuda.is_available() else "cpu"

# =====================================
# INITIALIZATION
# =====================================

print("=" * 45)
print(" ATOM - AI HUMAN TRACKING FAN")
print("=" * 45)

print("Processing Device:", DEVICE)
print("ESP32 IP:", ESP32_URL)
print("Tilt Sensitivity:", TILT_GAIN)

model = YOLO(MODEL_PATH)
session = requests.Session()

# =====================================
# TRACKING VARIABLES
# =====================================

command_angle = 90
smoothed_angle = 90.0
raw_angle = 90.0

last_send = 0.0
esp_connected = False
previous_person = False

# =====================================
# CHECK ESP32 CONNECTION
# =====================================

try:

    response = session.get(
        ESP32_URL + "/status",
        timeout=3
    )

    response.raise_for_status()

    print("ESP32 CONNECTED")
    print(response.text)

    data = response.json()

    command_angle = int(
        data.get("servo_angle", 90)
    )

    command_angle = max(
        MIN_ANGLE,
        min(MAX_ANGLE, command_angle)
    )

    smoothed_angle = float(command_angle)

    esp_connected = True

except (requests.RequestException, ValueError, TypeError):

    print("WARNING: ESP32 status unavailable")

# =====================================
# OPEN IRUCAM CAMERA
# =====================================

cap = cv2.VideoCapture(
    CAMERA_INDEX,
    cv2.CAP_DSHOW
)

cap.set(cv2.CAP_PROP_FRAME_WIDTH, 640)
cap.set(cv2.CAP_PROP_FRAME_HEIGHT, 480)
cap.set(cv2.CAP_PROP_BUFFERSIZE, 1)

if not cap.isOpened():

    print("CAMERA ERROR!")
    print("Try CAMERA_INDEX = 1 or 2")

    cap.release()
    session.close()

    raise SystemExit

print("CAMERA CONNECTED")

# =====================================
# ESP32 COMMUNICATION
# =====================================

def send_command(person, angle=90):

    try:

        response = session.get(
            ESP32_URL + "/track",
            params={
                "person": int(person),
                "angle": int(angle)
            },
            timeout=0.5
        )

        return response.status_code == 200

    except requests.RequestException:

        return False

# =====================================
# ENHANCED SERVO ANGLE CALCULATION
# =====================================

def calculate_angle(center_x, width):

    position = center_x / width

    # Normalize position
    offset = (position - 0.5) * 2

    # Increase left-right turning
    offset = offset * TILT_GAIN

    # Correct reversed movement
    if REVERSE_SERVO:

        offset = -offset

    # Limit rotation
    offset = max(-1.0, min(1.0, offset))

    if offset >= 0:

        angle = CENTER_ANGLE + offset * (
            MAX_ANGLE - CENTER_ANGLE
        )

    else:

        angle = CENTER_ANGLE + offset * (
            CENTER_ANGLE - MIN_ANGLE
        )

    return max(
        MIN_ANGLE,
        min(MAX_ANGLE, angle)
    )

# =====================================
# MAIN LOOP
# =====================================

try:

    while True:

        success, frame = cap.read()

        if not success:

            print("CAMERA DISCONNECTED")
            break

        height, width = frame.shape[:2]

        # =================================
        # YOLO HUMAN DETECTION
        # =================================

        results = model.predict(
            frame,
            imgsz=IMAGE_SIZE,
            conf=CONFIDENCE,
            classes=[0],
            device=DEVICE,
            verbose=False
        )

        persons = []

        for box in results[0].boxes:

            x1, y1, x2, y2 = map(
                int,
                box.xyxy[0].tolist()
            )

            confidence = float(
                box.conf[0].item()
            )

            area = (x2 - x1) * (y2 - y1)

            persons.append(
                (area, x1, y1, x2, y2, confidence)
            )

        person_found = len(persons) > 0

        direction = "NO PERSON"

        # =================================
        # HUMAN TRACKING
        # =================================

        if person_found:

            # Select largest detected human

            person = max(
                persons,
                key=lambda p: p[0]
            )

            _, x1, y1, x2, y2, confidence = person

            center_x = (x1 + x2) // 2
            center_y = (y1 + y2) // 2

            # Calculate enhanced turning angle

            raw_angle = calculate_angle(
                center_x,
                width
            )

            if not previous_person:

                smoothed_angle = float(
                    command_angle
                )

            # Smooth servo movement

            smoothed_angle = (
                SMOOTHING * raw_angle
                + (1 - SMOOTHING) * smoothed_angle
            )

            new_angle = round(smoothed_angle)

            # Prevent unnecessary small movements

            if abs(new_angle - command_angle) >= DEAD_ZONE:

                command_angle = new_angle

            command_angle = max(
                MIN_ANGLE,
                min(MAX_ANGLE, command_angle)
            )

            # =================================
            # HUMAN DIRECTION
            # =================================

            if center_x < width * 0.40:

                direction = "LEFT"

            elif center_x > width * 0.60:

                direction = "RIGHT"

            else:

                direction = "CENTRE"

            # =================================
            # HUMAN DETECTION BOX
            # =================================

            cv2.rectangle(
                frame,
                (x1, y1),
                (x2, y2),
                (0, 255, 0),
                2
            )

            cv2.circle(
                frame,
                (center_x, center_y),
                6,
                (0, 0, 255),
                -1
            )

            cv2.putText(
                frame,
                f"PERSON {confidence:.2f}",
                (x1, max(20, y1 - 10)),
                cv2.FONT_HERSHEY_SIMPLEX,
                0.6,
                (0, 255, 0),
                2
            )

            # Tracking direction line

            cv2.line(
                frame,
                (width // 2, height),
                (center_x, center_y),
                (0, 255, 0),
                2
            )

        else:

            # No person - hold last position

            raw_angle = float(command_angle)
            smoothed_angle = float(command_angle)

        previous_person = person_found

        # =================================
        # SEND ANGLE TO ESP32
        # =================================

        now = time.monotonic()

        if now - last_send >= SEND_INTERVAL:

            esp_connected = send_command(
                person_found,
                command_angle
            )

            last_send = time.monotonic()

            print(
                f"Human: {person_found} | "
                f"Direction: {direction} | "
                f"Target: {raw_angle:.1f} | "
                f"Servo: {command_angle} | "
                f"ESP32: {'OK' if esp_connected else 'ERROR'}"
            )

        # =================================
        # CAMERA DIRECTION ZONES
        # =================================

        for position in [0.40, 0.60]:

            x = int(width * position)

            cv2.line(
                frame,
                (x, 0),
                (x, height),
                (0, 255, 255),
                1
            )

        cv2.line(
            frame,
            (width // 2, 0),
            (width // 2, height),
            (255, 255, 255),
            1
        )

        # =================================
        # STATUS PANEL
        # =================================

        cv2.rectangle(
            frame,
            (0, 0),
            (width, 180),
            (20, 20, 20),
            -1
        )

        cv2.putText(
            frame,
            "ATOM - AI SMART FAN",
            (10, 25),
            cv2.FONT_HERSHEY_SIMPLEX,
            0.7,
            (0, 255, 255),
            2
        )

        lines = [

            f"Human: {'DETECTED' if person_found else 'NOT DETECTED'}",

            f"Direction: {direction}",

            f"Target Angle: {raw_angle:.1f} deg",

            f"Servo Command: {command_angle} deg",

            f"Tilt Sensitivity: {TILT_GAIN}x",

            f"ESP32: {'CONNECTED' if esp_connected else 'ERROR'}"

        ]

        for i, text in enumerate(lines):

            color = (
                (0, 255, 0)
                if person_found
                else (200, 200, 200)
            )

            if i == 5 and not esp_connected:

                color = (0, 0, 255)

            cv2.putText(
                frame,
                text,
                (10, 50 + i * 23),
                cv2.FONT_HERSHEY_SIMPLEX,
                0.55,
                color,
                2
            )

        # =================================
        # CAMERA DISPLAY
        # =================================

        cv2.imshow(
            "ATOM - AI Human Tracking",
            frame
        )

        # Press Q to stop

        if cv2.waitKey(1) & 0xFF == ord("q"):

            break

except KeyboardInterrupt:

    print("STOPPED BY USER")

finally:

    send_command(False, command_angle)

    cap.release()
    cv2.destroyAllWindows()
    session.close()

    print("TRACKING STOPPED")
