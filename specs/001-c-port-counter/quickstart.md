# Quickstart: Doorway People Counter — C Port

**Feature**: 001-c-port-counter
**Date**: 2026-04-27

---

## Prerequisites

- CMake 3.20+
- OpenCV 4.x with DNN module (`sudo apt install libopencv-dev` on Debian/Ubuntu)
- SQLite3 (`sudo apt install libsqlite3-dev`)
- C11/C++17 compiler (GCC 9+ or Clang 10+)
- Internet access for first build (fetches cJSON via CMake FetchContent)
- A USB or built-in camera
- Python + Ultralytics (one-time, to export the ONNX model)

---

## Step 1: Export the ONNX model (once)

```bash
cd "C:/Users/User/Desktop/UTA/vs code/Claude practice"
python -c "
from ultralytics import YOLO; import shutil
YOLO('yolov8n.pt').export(format='onnx', opset=12, simplify=True)
shutil.copy('yolov8n.onnx', '../Doorway counter in C/models/yolov8n.onnx')
print('Done')
"
```

Expected: `models/yolov8n.onnx` (~6 MB) created in the project root.

---

## Step 2: Copy web assets (once)

```bash
cp -r "C:/Users/User/Desktop/UTA/vs code/Claude practice/frontend/." \
      "C:/Users/User/Desktop/UTA/vs code/Doorway counter in C/web/"
```

---

## Step 3: Build

```bash
cd "C:/Users/User/Desktop/UTA/vs code/Doorway counter in C"
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
```

Expected: `build/doorway-counter` binary created.

---

## Step 4: Run unit tests

```bash
ctest --test-dir build --output-on-failure
```

Expected: All tests pass (`counter`, `tracker`, `db`, `calibration_math`).

---

## Step 5: Start the server

```bash
./build/doorway-counter
```

Expected output:
```
Doorway counter running at http://localhost:8000
```

---

## Step 6: Use the web UI

Open `http://localhost:8000` in a browser on the same machine.

1. Click **"New Profile"** to begin calibration.
2. Allow camera access when the browser prompts.
3. Complete the 8-step calibration wizard.
4. Start a session — the live counting view opens.
5. Walk through the camera frame — the counter updates in real time.

---

## Environment Variables

| Variable | Default | Description |
|---|---|---|
| `PORT` | `8000` | HTTP server port |
| `CAMERA_INDEX` | `0` | Camera device index |
| `MODEL_PATH` | `models/yolov8n.onnx` | Path to ONNX weights |
| `DB_PATH` | `data/counts.db` | SQLite database path |
| `WEB_DIR` | `web` | Static files directory |
| `PROFILES_DIR` | `profiles` | Profile JSON storage directory |

Example:
```bash
PORT=9000 CAMERA_INDEX=1 ./build/doorway-counter
```

---

## Raspberry Pi 4 Build (cross-compile)

On a Linux host with `arm-linux-gnueabihf` toolchain installed:

```bash
# Install cross-compiler (Ubuntu/Debian)
sudo apt install gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf

cmake -B build-rpi \
  -DCMAKE_TOOLCHAIN_FILE=scripts/toolchain-rpi4.cmake \
  -DCMAKE_BUILD_TYPE=Release

cmake --build build-rpi -j4
# Copy build-rpi/doorway-counter + models/ + web/ to the Pi
```

---

## Validation Checklist

After building, verify:

- [ ] `ctest --test-dir build` — all 4 tests pass
- [ ] `curl http://localhost:8000/api/health` → `{"status":"ok","model_loaded":true,"camera_available":true}`
- [ ] Opening `http://localhost:8000` renders the profile list page
- [ ] Completing calibration creates a file in `profiles/`
- [ ] Walking through the camera frame increments the counter in the browser
- [ ] Binary RSS memory ≤ 15 MB during a live session (check with `ps aux`)
