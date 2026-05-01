# Doorway People Counter — C Port

A high-performance doorway people counter written in C11/C++17. Counts people entering and exiting through a doorway using a webcam, YOLOv8n object detection, and an IoU-based tracker. Exposes a browser-based UI served directly from the binary via an embedded HTTP/WebSocket server.

This is a full C port of a Python/FastAPI reference implementation, designed to run faster, use less memory, and eventually deploy on a Raspberry Pi 4.

---

## Features

- **Real-time person detection** via YOLOv8n ONNX model running on CPU through OpenCV DNN
- **IoU-based multi-object tracker** with ROI-aware position tracking to eliminate false crossings
- **Accurate IN/OUT counting** — ROI-aware previous-centroid logic matches the Python reference algorithm
- **Smooth MJPEG stream** — capture thread re-broadcasts the last overlaid frame at ~30 fps between inference cycles
- **8-step calibration wizard** — captures 5 photos, auto-detects the doorway boundary, proposes a counting line
- **Session history** — every counting session is persisted to SQLite with per-event timestamps and CSV export
- **Profile management** — multiple door profiles, each with its own calibration, direction, and session history
- **Zero runtime dependencies** — GCC/C++ runtimes statically linked; single self-contained `.exe` on Windows
- **Web UI** — full browser interface served directly from the binary on `http://localhost:8000`

---

## Architecture

```
┌─────────────────────────────────────────────────────────┐
│  Browser  (http://localhost:8000)                       │
│  index.html · calibrate.html · count.html              │
└────────────────────┬────────────────────────────────────┘
                     │ HTTP / WebSocket / MJPEG
┌────────────────────▼────────────────────────────────────┐
│  mongoose (embedded HTTP server)                        │
│  REST API · MJPEG stream · WebSocket events             │
└────────────┬───────────────────────┬────────────────────┘
             │                       │
┌────────────▼──────────┐  ┌─────────▼─────────────────┐
│  capture_thread       │  │  inference_thread          │
│  camera_read() ~30fps │  │  detector_run() ~10fps     │
│  writes latest BGR    │  │  tracker_update()          │
│  re-broadcasts        │  │  detect_crossing()         │
│  ovl_jpeg at ~30fps   │  │  overlay_draw()            │
└───────────────────────┘  │  writes ovl_jpeg + MJPEG  │
                           └────────────────────────────┘
             │                       │
┌────────────▼───────────────────────▼────────────────────┐
│  SharedState (heap-allocated)                           │
│  latest_bgr · bgr_lock · ovl_jpeg · ovl_lock           │
│  frame (MJPEG) · frame_lock · events ring              │
└─────────────────────────────────────────────────────────┘
```

### Two-Thread Pipeline

The key design insight is decoupling capture from inference:

| Thread | Runs at | Responsibility |
|---|---|---|
| `capture_thread` | ~30 fps | Camera I/O → BGR slot; re-broadcasts last overlaid JPEG to MJPEG buffer |
| `inference_thread` | ~10 fps | YOLO detection → tracking → crossing detection → overlay → JPEG encode → MJPEG buffer |

This eliminates the "static frame" problem: the stream always shows the most recent overlaid frame at camera rate, never freezing while inference runs.

---

## Counting Algorithm

The counting algorithm matches the Python reference (`counting_service.py`):

1. **Track confirmation** (`MIN_HITS = 2`): a new track must be matched for 2 consecutive inference frames before it can trigger a crossing. Filters ghost detections.

2. **ROI-aware prev centroid**: each track stores `roi_prev_cx/cy` — the last centroid position *while inside the ROI*. This is only updated when the centroid is inside the ROI, exactly matching Python's `_prev_centroids[track_id] = centroid` inside the ROI check.

3. **Boundary crossing detection**: a crossing is checked when either the current or previous ROI position is inside the ROI. This catches fast exits where the centroid jumps from inside-ROI to outside-ROI in one inference frame.

4. **No cooldown**: unlike earlier iterations, there is no per-track crossing cooldown. The natural `prev → curr` position comparison prevents double-counting (once crossed, both sides are the same).

5. **Direction logic**: `detect_crossing()` checks which side of the counting line the centroid was on vs. where it is now, using the profile's `inside_direction` (up/down/left/right) to determine IN vs. OUT.

---

## Directory Structure

```
doorway-counter-in-C/
├── src/
│   ├── main.c              # Entry point, two-thread loop, mongoose event loop
│   ├── config.c/h          # Environment variable config
│   ├── camera.cpp/h        # OpenCV VideoCapture wrapper
│   ├── detector.cpp/h      # YOLOv8n ONNX inference via OpenCV DNN
│   ├── tracker.c/h         # IoU-based multi-object tracker
│   ├── counter.c/h         # Line-crossing detection, occupancy, event ring
│   ├── calibration.cpp/h   # Auto-ROI detection (Canny + contour scoring)
│   ├── calibration_math.c/h# Geometry helpers (quad ordering, perspective)
│   ├── quality.cpp/h       # Frame quality assessment (lighting, edges)
│   ├── overlay.cpp/h       # OpenCV drawing (ROI, line, boxes, HUD)
│   ├── profile.c/h         # cJSON profile load/save/delete
│   ├── db.c/h              # SQLite3 session and event persistence
│   └── stream.c/h          # mongoose HTTP/WS handlers, SharedState
├── web/
│   ├── index.html          # Profile list
│   ├── calibrate.html      # 8-step calibration wizard
│   ├── count.html          # Live counting view
│   ├── css/styles.css
│   └── js/
│       ├── api.js          # Fetch wrappers for all REST endpoints
│       ├── calibrate.js    # Wizard logic
│       ├── count.js        # Live counting UI
│       └── utils.js
├── models/
│   └── yolov8n.onnx        # YOLOv8n model (required, not included in repo)
├── tests/
│   ├── test_counter.c      # Unit tests: crossing logic, ROI, occupancy
│   ├── test_tracker.c      # Unit tests: IoU matching, track lifecycle, roi_prev
│   ├── test_db.c           # Unit tests: session CRUD, event insert
│   └── test_calibration_math.c
├── third_party/
│   └── mongoose.c/h        # Embedded HTTP server v7.14
├── scripts/
│   └── toolchain-rpi4.cmake # Cross-compile toolchain for Raspberry Pi 4
├── CMakeLists.txt
└── run.bat                 # Windows launcher (sets MSYS2 DLL PATH)
```

---

## Prerequisites

### Windows (MSYS2 / MinGW-w64)

1. Install [MSYS2](https://www.msys2.org/) to `C:\msys64`
2. Open **MSYS2 MinGW 64-bit** and run:
   ```bash
   pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja
   pacman -S mingw-w64-x86_64-opencv mingw-w64-x86_64-sqlite3
   ```
3. Install [Git for Windows](https://git-scm.com/download/win)

### Linux (Raspberry Pi / Ubuntu)

```bash
sudo apt install build-essential cmake ninja-build libopencv-dev libsqlite3-dev
```

### YOLOv8n ONNX model

The model file is not included in the repository. Export it once from Ultralytics:

```bash
pip install ultralytics
python -c "from ultralytics import YOLO; YOLO('yolov8n.pt').export(format='onnx')"
# Copy the generated yolov8n.onnx to the models/ directory
```

---

## Building

### Windows (from project root in PowerShell or CMD)

```powershell
# Configure (first time only)
cmake -B build-release -G Ninja `
    -DCMAKE_BUILD_TYPE=Release `
    -DCMAKE_C_COMPILER=C:/msys64/mingw64/bin/gcc.exe `
    -DCMAKE_CXX_COMPILER=C:/msys64/mingw64/bin/g++.exe

# Build
cmake --build build-release --config Release
```

Or from an MSYS2 MinGW shell:

```bash
cmake -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-release
```

### Linux

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### Cross-compile for Raspberry Pi 4 (from Linux)

```bash
cmake -B build-rpi4 -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE=scripts/toolchain-rpi4.cmake \
    -DCMAKE_BUILD_TYPE=Release
cmake --build build-rpi4
```

---

## Running

### Windows

```cmd
run.bat
```

`run.bat` adds the MSYS2 MinGW DLL directory to `PATH` automatically so the binary finds `libopencv*.dll`, `libsqlite3-0.dll`, etc.

### Linux / Raspberry Pi

```bash
./build/doorway-counter
```

The server starts on port 8000. Open `http://localhost:8000` in a browser.

### Environment Variables

| Variable | Default | Description |
|---|---|---|
| `PORT` | `8000` | HTTP server port |
| `CAMERA_INDEX` | `0` | Camera device index |
| `MODEL_PATH` | `models/yolov8n.onnx` | Path to YOLOv8n ONNX model |
| `DB_PATH` | `data/counts.db` | SQLite database file |
| `WEB_DIR` | `web` | Directory for static web files |
| `PROFILES_DIR` | `profiles` | Directory for profile JSON files |

Example:
```cmd
set PORT=9000 && set CAMERA_INDEX=1 && run.bat
```

---

## Usage

### 1 — Create a profile (calibration)

1. Open `http://localhost:8000`
2. Click **+ New Profile**
3. Follow the 8-step wizard:
   - **Step 1** — Grant camera permission
   - **Step 2** — Preview and confirm camera view
   - **Step 3** — Capture 5 photos from slightly different angles
   - **Step 4** — Quality check (lighting, door visibility)
   - **Step 5** — Review the auto-detected doorway boundary and counting line
   - **Step 6** — (Optional) Draw the boundary manually if auto-detection is wrong
   - **Step 7** — Confirm whether the door opens randomly (affects accuracy warning)
   - **Step 8** — Name and save the profile
4. The browser automatically opens the live counting view

### 2 — Start counting

- From the profile list, click **▶ Start Counting** on any saved profile
- The live stream shows:
  - Purple polygon — the Region of Interest (ROI)
  - Yellow line — the virtual counting line with **COUNT LINE** label
  - Green bounding boxes — tracked persons inside the ROI
  - FPS and IN/OUT/OCC counts in the top-left HUD
- Events appear in the **Recent Events** panel and update counts in real time

### 3 — Controls

| Button | Action |
|---|---|
| ↔ Flip Direction | Swap IN and OUT directions without recalibrating |
| ⏸ Pause | Freeze counting (stream continues) |
| ■ Stop | End session and return to profile list |
| 📋 Export CSV | Download all events for this session as a CSV file |
| 🔲 Grayscale | Toggle grayscale stream |
| ⚙ Recalibrate | Return to calibration wizard |

### 4 — View history

From the profile list, click **History** on any profile to see all past sessions with IN/OUT totals. Each session has an **Export CSV** button.

---

## REST API

The binary exposes a REST API on the same port as the web UI.

| Method | Path | Description |
|---|---|---|
| `GET` | `/api/health` | Model and camera status |
| `GET` | `/api/cameras` | List available cameras |
| `GET` | `/api/profiles` | List all profiles with session stats |
| `POST` | `/api/profiles` | Create a new profile |
| `GET` | `/api/profiles/:id` | Get a single profile |
| `PATCH` | `/api/profiles/:id/direction` | Flip inside direction |
| `DELETE` | `/api/profiles/:id` | Delete profile |
| `POST` | `/api/profiles/import` | Import a profile JSON file |
| `POST` | `/api/sessions/start` | Start a counting session |
| `POST` | `/api/sessions/:id/end` | End a session |
| `POST` | `/api/sessions/:id/pause` | Pause counting |
| `POST` | `/api/sessions/:id/resume` | Resume counting |
| `GET` | `/api/sessions?profile_id=` | List sessions for a profile |
| `GET` | `/api/sessions/:id/export` | Download events as CSV |
| `POST` | `/api/calibrate/frames` | Upload frames for auto-calibration |
| `POST` | `/api/calibrate/retry` | Re-run auto-calibration |
| `GET` | `/stream?profile_id=` | MJPEG video stream |
| `WS` | `/ws/counts?profile_id=` | WebSocket crossing events |

WebSocket events have the form:
```json
{"direction": "in", "occupancy": 3, "timestamp": "2026-04-30T12:00:00Z"}
```

---

## Running Unit Tests

```bash
# From the build directory
ctest --output-on-failure

# Or run individual test binaries
./test_counter
./test_tracker
./test_db
./test_calibration_math
```

All 4 test suites must pass before merging to `master`.

---

## Technology Stack

| Concern | Technology |
|---|---|
| Person detection | YOLOv8n ONNX via OpenCV DNN (CPU) |
| Tracking | Custom greedy IoU tracker (pure C) |
| Crossing detection | Centroid line-crossing with ROI-aware prev position |
| HTTP / WebSocket | [mongoose](https://mongoose.ws/) v7.14 (vendored, single file) |
| JSON | [cJSON](https://github.com/DaveGamble/cJSON) v1.7.18 (FetchContent, static) |
| Database | SQLite3 C API |
| Video I/O | OpenCV `VideoCapture` (`CAP_DSHOW` on Windows, `CAP_V4L2` on Linux) |
| Image processing | OpenCV (Canny, contours, JPEG encode, DNN blob) |
| Build system | CMake 3.20+ with Ninja |
| Language | C11 (core logic) + C++17 (OpenCV wrappers) |

---

## Configuration Defaults

| Constant | Value | Where |
|---|---|---|
| `MAX_TRACKS` | 32 | `src/tracker.h` |
| `MAX_AGE` | 8 frames | `src/tracker.h` — track removed after 0.8 s without detection |
| `MIN_HITS` | 2 frames | `src/tracker.h` — track confirmed after 2 consecutive detections |
| `MAX_JPEG_BYTES` | 512 KB | `src/stream.h` — MJPEG frame buffer size |
| `CONF_THRESH` | 0.45 | `src/detector.cpp` — YOLO detection confidence threshold |
| `NMS_THRESH` | 0.45 | `src/detector.cpp` — non-maximum suppression threshold |
| `INPUT_SIZE` | 640 px | `src/detector.cpp` — YOLO input resolution |

---

## Raspberry Pi Deployment Notes

The project is designed for future deployment on Raspberry Pi 4:

- Cross-compile using `scripts/toolchain-rpi4.cmake` on a Linux host
- At 640×640 inference, expect ~5–8 fps on RPi4 CPU
- Set `INPUT_SIZE = 320` in `detector.cpp` for ~20 fps at slightly reduced accuracy
- The two-thread pipeline ensures the camera never stalls waiting for inference
- Set `DETECT_INTERVAL` (future env var) to skip frames and reduce CPU usage

---

## License

MIT
