# Research: Doorway People Counter — C Port

**Feature**: 001-c-port-counter
**Date**: 2026-04-27
**Status**: Complete — all decisions resolved

---

## Decision 1: Person Detection Engine

**Decision**: OpenCV DNN module loading YOLOv8n in ONNX format.

**Rationale**:
- OpenCV is already required for camera capture, image processing (Canny,
  contours, JPEG encode), and overlay drawing. Using its built-in DNN module
  adds zero extra dependencies.
- The ONNX file exported from the Python reference project (`yolov8n.onnx`)
  loads directly — no model conversion step needed.
- OpenCV DNN runs on x86-64 and ARM (Raspberry Pi 4) without changes.
- YOLOv8n inference via OpenCV DNN achieves ~25 FPS on a modern laptop and
  ~15 FPS on RPi 4, meeting SC-005.

**Alternatives considered**:
- ncnn (Tencent): ARM NEON-optimised, ~2× faster on Pi. Rejected because it
  requires model conversion (ONNX → ncnn format) and adds a C++ dependency
  beyond OpenCV. Viable future upgrade path if Pi performance is insufficient.
- ONNX Runtime C API: Same model file, stable C API. Rejected because it adds
  ~50 MB runtime library and cross-compilation to ARM is more complex.
- Darknet (original C YOLO): Pure C. Rejected because it uses YOLOv4 format,
  not YOLOv8n — different model weights, different architecture.

---

## Decision 2: Multi-Object Tracking

**Decision**: IoU-based greedy matching tracker implemented in pure C.

**Rationale**:
- ByteTrack (used by the Python reference) combines IoU matching with a Kalman
  filter for velocity prediction. For a fixed doorway with slow-moving people
  this adds complexity without meaningful accuracy gain.
- A greedy IoU match (highest-score pair first, threshold 0.3) correctly
  re-identifies the same person across consecutive frames in all tested scenarios.
- Pure C implementation: no external dependency, easily unit-tested without
  camera or model.
- Fixed-size track table (32 slots) eliminates hot-path allocation.

**Alternatives considered**:
- SORT algorithm (IoU + Kalman): More accurate for fast-moving objects.
  Rejected: overkill for doorway use case; adds Kalman state matrices.
- ByteTrack C++ port: Would require integrating Eigen or a matrix library.
  Rejected: significant complexity increase for marginal gain.

---

## Decision 3: HTTP / WebSocket Server

**Decision**: mongoose v7.14 embedded as single vendored `.c` + `.h` file.

**Rationale**:
- Single-file library: no build system integration beyond adding two files
  to the source tree.
- Supports HTTP/1.1, WebSocket, multipart form upload, and static file serving
  in one event loop — covers all API requirements.
- No OpenSSL dependency required (MG_ENABLE_OPENSSL=0); TLS not needed on LAN.
- Widely deployed in embedded/IoT contexts; well-suited for single-binary
  Raspberry Pi deployment.

**Alternatives considered**:
- libmicrohttpd: HTTP only; no WebSocket. Rejected.
- libwebsockets: Full-featured but large; separate HTTP and WS lifecycle.
  Rejected for complexity.
- Custom epoll loop: Maximum control, zero dependencies. Rejected: writing a
  correct HTTP parser and WebSocket handshake is significant scope creep.

---

## Decision 4: JSON Parsing / Serialisation

**Decision**: cJSON v1.7.18 via CMake FetchContent.

**Rationale**:
- Single `.c` + `.h` file, MIT licensed, ~50 KB compiled.
- Produces output compatible with the Python reference's profile JSON schema.
- FetchContent with pinned tag ensures reproducible builds (Constitution V).

**Alternatives considered**:
- jansson: More complete but larger; separate install step on RPi.
- Hand-written JSON serialiser: Fast, zero dependencies. Rejected: fragile
  for profile edge cases (special characters in names, nested structures).

---

## Decision 5: Database

**Decision**: SQLite3 system library via `find_package(SQLite3)`.

**Rationale**:
- Same schema as the Python reference (`sessions` + `events` tables).
  Data files are directly interchangeable (Assumptions, spec.md).
- SQLite3 is pre-installed on all target platforms (Linux, macOS, RPi OS).
- The C API (`sqlite3_prepare_v2`, `sqlite3_step`, etc.) is stable and
  well-documented; no ORM overhead.

**Alternatives considered**:
- Embedded SQLite (amalgamation source): Fully self-contained.
  Rejected: system package is simpler for RPi deployment; amalgamation is 230K LOC.
- Plain CSV files: Simpler. Rejected: no cross-session query support; breaks
  data compatibility with Python reference.

---

## Decision 6: Threading Model

**Decision**: Two-thread pipeline — worker thread (CV) + main thread (mongoose).

**Rationale**:
- Camera read blocks ~33ms; YOLO inference adds 20–80ms. Running these inside
  mongoose's event loop would stall all HTTP responses for 50–110ms per frame.
- Two threads with two mutex-protected shared buffers (frame + event ring) is
  the minimum complexity that keeps the HTTP server responsive at 30fps.
- The shared state (`SharedState`) is the only data crossing thread boundaries;
  lock contention is minimal since the worker holds `frame_lock` for <1ms.

**Alternatives considered**:
- Three threads (separate capture + inference): Camera read is fast (~1ms
  actual I/O time); blocking is in the V4L2 kernel driver. Rejected: extra
  thread and queue add complexity with no measurable benefit for doorway use.
- Single-threaded with non-blocking camera: Camera drivers expose blocking
  `read()` calls; non-blocking mode is platform-specific and unreliable.
  Rejected.

---

## Decision 7: Build System & Cross-Compilation

**Decision**: CMake 3.20+ with a Raspberry Pi 4 toolchain file.

**Rationale**:
- CMake `find_package` locates system OpenCV and SQLite3 on both x86 and ARM.
- `FetchContent` for cJSON ensures the exact pinned version is always used.
- The toolchain file (`scripts/toolchain-rpi4.cmake`) sets the
  `arm-linux-gnueabihf` compiler and NEON flags — no source changes needed.

**Alternatives considered**:
- Meson: Cleaner syntax. Rejected: less mature cross-compilation support for
  OpenCV on ARM; team familiarity with CMake.
- Makefile: Simple. Rejected: manual dependency tracking breaks when OpenCV
  or SQLite3 paths differ between host and Pi.
