# Feature Specification: Doorway People Counter — C Port

**Feature Branch**: `001-c-port-counter`
**Created**: 2026-04-27
**Status**: Draft
**Input**: Port the working Python/FastAPI doorway people counter to C for performance, low memory footprint, and Raspberry Pi deployment readiness.

## User Scenarios & Testing *(mandatory)*

### User Story 1 — First-Time Camera Calibration (Priority: P1)

A facility manager mounts a camera above a doorway for the first time.
They open the counter's web page, go through a guided setup process,
and the system automatically identifies the door boundary and proposes
where to draw the counting line. The manager confirms or manually adjusts
the boundary, then saves the profile.

**Why this priority**: Without a calibrated profile the system cannot count
anything. This is the entry point to every other story.

**Independent Test**: Can be fully tested by visiting the web UI on a fresh
install (no profiles), completing all calibration steps with a camera present,
and verifying a profile JSON file is created on disk.

**Acceptance Scenarios**:

1. **Given** no profile exists, **When** the manager opens the home page,
   **Then** they see a prompt to create a new profile.
2. **Given** the manager clicks "New Profile", **When** they complete the
   8-step calibration wizard (camera permission → preview → capture →
   quality check → doorway proposal → confirmation → door behaviour → save),
   **Then** a profile is saved and they are redirected to the live counting view.
3. **Given** the automatic doorway proposal is incorrect, **When** the
   manager clicks "Reject" up to two times, **Then** a manual boundary-drawing
   tool becomes available.
4. **Given** poor lighting is detected during the quality check step,
   **When** the result is shown, **Then** the UI displays a warning badge
   and offers the option to re-capture.

---

### User Story 2 — Live People Counting Session (Priority: P1)

A security officer starts a counting session for a saved profile.
They watch a live video stream with overlays showing the door boundary,
the counting line, and bounding boxes around detected people.
Each time someone crosses the line the in/out count and current occupancy
update instantly in the browser.

**Why this priority**: This is the primary operational value of the system.

**Independent Test**: Can be tested independently by starting a session on an
existing profile, walking through the camera's field of view, and confirming
the in/out counter increments correctly in the browser without page refresh.

**Acceptance Scenarios**:

1. **Given** a saved profile, **When** the officer opens its counting page,
   **Then** the live video stream appears within 3 seconds with overlays visible.
2. **Given** a person walks from outside to inside through the door frame,
   **When** their centroid crosses the counting line in the "inside" direction,
   **Then** the IN counter increments by 1 and the occupancy updates.
3. **Given** occupancy is 0 and a person exits, **When** the OUT event fires,
   **Then** occupancy remains 0 (never goes negative).
4. **Given** the officer clicks "Pause", **When** people move through the door,
   **Then** no new crossing events are recorded until "Resume" is clicked.
5. **Given** the camera is temporarily disconnected, **When** it reconnects,
   **Then** the stream resumes automatically and counting continues.

---

### User Story 3 — Session History & Data Export (Priority: P2)

A building manager reviews how many people entered and exited during
past sessions. They download a CSV of crossing events for a session
to import into a spreadsheet for reporting.

**Why this priority**: Operational reporting is needed but the system
delivers value without it — counting works independently of history.

**Independent Test**: Can be tested by ending a session that had crossings,
navigating to session history, and downloading the CSV — verifiable without
a live camera.

**Acceptance Scenarios**:

1. **Given** a completed session, **When** the manager opens the profile's
   history, **Then** they see a list of sessions with total in/out counts.
2. **Given** they click "Export CSV" on a session, **When** the download
   completes, **Then** the file contains one row per crossing event with
   columns: id, timestamp, direction, occupancy.

---

### User Story 4 — Multi-Profile Management (Priority: P3)

A site administrator manages multiple door profiles (e.g., main entrance,
side entrance, warehouse bay). They can create, rename, delete, and export
profiles without affecting other profiles or running sessions.

**Why this priority**: Single-profile operation covers most deployments;
multi-profile is an enhancement for larger sites.

**Independent Test**: Can be tested by creating two profiles, deleting one,
and verifying only the remaining profile appears on the home page.

**Acceptance Scenarios**:

1. **Given** two saved profiles, **When** the admin deletes one,
   **Then** only the remaining profile appears on the home page.
2. **Given** a saved profile, **When** the admin exports it as JSON,
   **Then** importing that JSON on another device recreates the profile
   with the same boundary settings.

---

### Edge Cases

- What happens when the camera is unavailable at session start?
  The stream shows a "camera unavailable" state; the server retries
  reconnection every 2 seconds without crashing.
- How does the system handle a person stopping on the counting line?
  They are tracked but no crossing event fires until they complete the crossing.
- What if two people cross simultaneously?
  Each is tracked independently; two separate crossing events fire.
- What if the counting occupancy would go below zero?
  It is clamped to zero and the display never shows a negative number.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: The system MUST provide a browser-accessible web interface
  requiring no installation on the client device.
- **FR-002**: The system MUST detect people in the camera field of view
  in real time and display bounding boxes with persistent identifiers.
- **FR-003**: The system MUST automatically propose a door boundary polygon
  from captured calibration frames.
- **FR-004**: The system MUST allow the user to manually draw a door boundary
  when the automatic proposal is rejected twice.
- **FR-005**: The system MUST assess camera placement quality (lighting,
  door visibility, crowding risk, camera distance) and surface results
  to the user before counting begins.
- **FR-006**: The system MUST count people crossing the virtual counting line
  in both directions (in/out) and maintain a running occupancy total.
- **FR-007**: Occupancy MUST never be displayed as a negative number.
- **FR-008**: The system MUST stream live annotated video to the browser
  with door overlay, counting line, direction arrow, bounding boxes,
  and a frames-per-second indicator.
- **FR-009**: The system MUST push crossing events to all open browser tabs
  in real time without requiring a page refresh.
- **FR-010**: The system MUST support pausing and resuming counting within
  a session without stopping the video stream.
- **FR-011**: The system MUST persist all crossing events to durable storage
  so they survive a server restart.
- **FR-012**: The system MUST allow exporting session crossing events as a CSV file.
- **FR-013**: The system MUST support multiple named door profiles on one device.
- **FR-014**: The system MUST allow flipping the inside/outside direction of
  a profile without re-calibrating.
- **FR-015**: The system MUST run as a single self-contained binary requiring
  no separate runtime environment (no Python, no Node.js).
- **FR-016**: The system MUST start and serve the web interface within
  5 seconds of launch on target hardware.

### Key Entities

- **Profile**: Represents a single calibrated door. Attributes: unique identifier,
  human-readable name, door boundary polygon (4 points), counting line coordinates,
  inside direction, camera index, resolution, door-behaviour flag.
- **Session**: A counting run tied to one profile. Attributes: identifier,
  profile reference, start time, end time (nullable while active).
- **Crossing Event**: A single person crossing the counting line. Attributes:
  session reference, profile reference, timestamp, direction (in/out), occupancy at time of event.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A new user can complete first-time calibration and start
  their first counting session in under 5 minutes.
- **SC-002**: The live video stream appears in the browser within 3 seconds
  of opening the counting page on the same local network.
- **SC-003**: Crossing events appear in the browser counter within 1 second
  of the person completing the crossing.
- **SC-004**: The system uses less than 15 MB of RAM during a live counting
  session (verified by OS memory reporting).
- **SC-005**: The system sustains at least 15 frames per second on a
  Raspberry Pi 4 and at least 25 frames per second on a modern laptop.
- **SC-006**: The system counts people with accuracy ≥ 90% under normal
  indoor lighting conditions with a single person walking at normal pace.
- **SC-007**: All crossing events recorded during a session are retrievable
  after a server restart (zero data loss on clean shutdown).
- **SC-008**: The binary starts and serves its first HTTP response within
  5 seconds on target hardware.

## Assumptions

- The system operates on a single device serving a single local network;
  multi-site remote access is out of scope.
- One camera is connected at a time per running instance of the binary.
- The browser UI is accessed from a device on the same local network
  (not over the internet).
- Calibration frames are captured from the browser's built-in camera API
  and uploaded to the server; the server does not access the browser camera directly.
- The existing Python reference implementation's profile JSON format and
  SQLite database schema are treated as the compatibility target;
  data files MUST be interchangeable between the Python and C versions.
- Authentication and multi-user access control are out of scope for this version.
- The ONNX model weights for person detection are provided separately and
  are not bundled inside the binary.
