# IndustrialVision Project Status

## Objective

Build a local, recipe-driven industrial visual inspection platform for Raspberry Pi using C++17, Qt Widgets, libcamera, OpenCV, SQLite, and libgpiod. Do not report production PASS/FAIL results until the real capture and inspection path is implemented and validated.

## Workspace Audit

Audited on 2026-11-09:

- OS: Debian GNU/Linux 13 (Trixie), aarch64.
- Compiler: GCC 14.2.0.
- CMake: 3.31.6.
- Qt Widgets: 6.8.2.
- SQLite: 3.46.1.
- libcamera: 0.7.2; development headers and libraries installed.
- OpenCV: 4.10.0; development headers installed for core and imgproc.
- Camera stack: `rpicam-hello --list-cameras` detects IMX477 at 4056x3040.
- libgpiod development package: not installed.

The installed libcamera 0.7 public headers use `std::span`, so the small adapter target is compiled as C++20 while the application and remaining project targets stay C++17.

## Milestones

### Milestone 0 — Workspace audit
Status: Completed
- Recorded the operating system, architecture, toolchain, library versions, and camera discovery above.

### Milestone 1 — Project foundation
Status: In progress
- C++17/CMake project and Qt6 Widgets application entry point exist.
- The main window has industrial-style dark navigation and an operator-oriented layout.
- Core logging, full application services, and deployable packaging are not yet implemented.

### Milestone 2 — Camera integration
Status: Implemented and exercised on this Pi 5 / IMX477; Zero 2 W still unvalidated
- Replaced the mock `CameraManager` with native libcamera enumeration, camera selection, viewfinder setup, request and buffer allocation, mmap buffer reads, asynchronous capture, and clean stop/release.
- Configures an RGB888 output stream at the requested capture resolution; applies auto-exposure by default and supports manual exposure time / analogue gain when configured.
- Applies requested frame rate through libcamera's frame-duration controls; unsupported camera controls produce explicit errors.
- Copies each completed RGB frame before returning the camera request, then uses a bounded queued Qt delivery path so slow UI rendering does not accumulate unbounded preview frames.
- Displays the live frame in the Production page and reports camera startup/runtime errors. Scanner-triggered inspection is an engineering test only and remains unqualified for production.
- Camera discovery starts after the main window is shown; a missing/unavailable camera leaves the app usable and discovery retries every three seconds. V4L2 USB devices are preferred when no saved camera selection is found.
- Libcamera manager cleanup releases camera references before shutting down the manager, including failed/missing camera startup paths.
- Converts RGB888 frames to OpenCV BGR `cv::Mat` with stride-aware conversion. Tests check exact channel order and convert a frame from the real IMX477.
- Qt preview resizing, detected camera enumeration, capture lifecycle, and a real 640x480 frame were verified on this host. The UI also displayed a live 1920x1080 capture during a test.

### Milestone 3 — Database
Status: Partial; requirements incomplete
- SQLite opens in full-mutex mode with a busy timeout, WAL journaling, and transactional schema initialization.
- Recipe writes use prepared statements and an atomic transaction for updating the current recipe and appending its immutable version; recipe history has uniqueness and lookup indexes.
- The Recipe Library loads and saves versioned recipes across restarts. SQLite failures are shown in the Recipe Library rather than silently treated as success.
- User creation, lookup, listing, role updates, and deletion use prepared statements; account passwords are salted PBKDF2-SHA256 hashes.
- Recipe and inspection-result writes use prepared statements. Recipe/result schema migrations now add archive, serial, and exact-version fields to existing databases.
- The product repository, foreign-key relationships, additional migrations, and complete persistence error handling remain outstanding.

### Milestone 4 — Vision Lab
Status: Functional classical-CV engineering prototype; production accuracy not validated
- OpenCV implements HSV and sampled-background color segmentation, binary threshold, Canny edge detection, morphology open/close, contour detection, ROI masking, and overlay/mask output.
- Vision Lab's guided suggestion workflow samples a target and background patch, compares HSV, Lab background-difference, and grayscale-threshold candidates, then applies the best-scoring editable settings to the preview without saving them automatically. This is a sample-driven classical-CV heuristic, not general object recognition.
- Named object profiles can use their own HSV range or the selected OpenCV tool mask, with per-profile minimum/maximum contour area, corner count, aspect ratio, circularity, and optional HSV color-match score limits. A tool-mask profile with a color-independent tool (such as Canny or grayscale thresholding) supports shape matching across different colors.
- HSV color-match score measures how centrally a detected color falls within the configured ranges; it is a deterministic heuristic, not a learned/statistical probability. Tool-mask profiles do not apply HSV matching and report a neutral 100 score.
- Engineer Lab now supports live, debounced feedback as vision parameters change. The current pipeline settings and ROI coordinates are displayed, and the preview redraws the ROI during adjustments. Saved named-object profiles can be edited in place, creating a new immutable recipe version.
- The target/background suggestion workflow compares candidate segmentation strategies using the selected patches and reports the result in a prominent two-step status above the preview. It is editable and opt-in for saving; it is not a general learned object detector.
- Numeric OpenCV settings expose bounded circular dials alongside exact numeric controls; contour area uses a logarithmic dial mapping.
- Named rectangular regions are persisted per recipe version. Profile detections calculate count/area/shape/mean bounding-box center, bounding-box containment in each named region, and pairwise bounding-box overlap counts.
- Recipe scale calibration supports a clicked known-length reference and unit. Engineers can save named grayscale template landmarks on a selected detection; the pipeline searches for each landmark in matching objects and reports found counts and pairwise distances in pixels and the calibrated unit.
- Scale conversion is tied to the reference image width and assumes the same object plane/camera geometry. Landmark template matching is a classical-CV aid that is sensitive to illumination, rotation, occlusion, and substantial scale/appearance changes; planar perspective correction is not implemented.
- Generic contour measurements include polygon corner count, aspect ratio, circularity, and mean bounding-box center; area and coordinates remain pixel-based.
- Existing OpenCV tools and single-ROI workflow are preserved; named profiles/regions add to them.
- Engineer Lab can analyze a selected still image or the latest live camera frame. It can pin a camera frame during object selection and exposes mask inversion and sampled-background tolerance for manual refinement. Algorithms and thresholds are engineering/test tools, not validated production inspection methods.
- Minimum contour area and a maximum-object cap (0 = unlimited; largest contours retained first) are adjustable and persisted per recipe. Named profiles also obey the cap.
- Detections are ordered largest-first. Display bounds are smoothed while measurement and rule calculations continue to use raw detections. Selection follows a detection by box overlap / nearby center matching and can be held through eight missed analysis frames.
- Vision Lab provides zoom-to-selected and fit-image controls; zoom follows the selected object, and preview clicks map back to source-image coordinates while zoomed.
- The selected recipe's visible ROI is drawn on the live Production preview. Diagnostics shows camera state, latest frame dimensions/sequence/time, storage availability, latest vision status, and runtime versions, with camera refresh controls.
- Vision Lab keeps its preview visible above a scrollable controls panel; the top-bar UI scale selector offers 100%, 90%, and 80% text/control spacing.

### Milestone 5 — Recipe Engine
Status: Partial; requirements incomplete
- Version creation and validated JSON import/export are connected to SQLite-backed version history and persist across application restarts.
- Engineer Lab supports add/edit/remove rule workflows and AND/OR/NOT logic; each saved edit creates a new version while retaining previous definitions.
- Rules can evaluate OpenCV measurement keys; equality tolerance and inequality-boundary semantics are shown in the UI.
- JSON serialization preserves escaped strings, camera settings, logical rule operator, numeric tolerances, and string parameters.
- Recipe versions and rules persist; metric names, comparators, numeric ranges, unique rule IDs, and single-rule NOT logic are validated.
- Vision Lab algorithm, threshold, contour, ROI, mask inversion, sampled-background, and detection-box appearance parameters are stored with each recipe version and restored when that version is selected.
- Named object types and named regions are included in recipe JSON/version storage. Deleting a type or region used by a rule is blocked until dependent rules are updated or removed.
- Rule builder presents named object/region measurements as readable conditions and reports actual values per rule. Pair collision checks mean bounding-box overlap only.
- Selecting an exact recipe version for an engineering test is supported; recipe release/publishing and production qualification remain outstanding.

### Milestone 6 — Production UI
Status: Engineering test workflow implemented; production qualification incomplete
- Implemented navigation among Production, Recipe Library, Engineer Lab, Inspection History, Diagnostics, and Administration.
- The app opens maximized in a focused Production view with navigation collapsed; the **MENU** control exposes navigation. The live preview occupies over 85% of tested window width and 75% of height.
- New recipe creation and JSON import/export are wired into the UI; recipe deletion archives all versions from active lists while retaining version and result history.
- Recipe JSON import now rejects malformed JSON and invalid required fields rather than silently accepting defaults.
- Recipe persistence and versioned rule editing are wired to local SQLite; recipe release/publishing controls remain outstanding.
- A scanner/serial input triggers an engineering test against the selected recipe version and latest frame. The image overlay shows serial, timestamp, recipe version, and test outcome.
- Test outcomes, score, barcode, exact recipe version, and notes are stored in SQLite and displayed in Inspection History.
- Vision Lab contours can be selected and applied as a persisted ROI; presence and expected-count rules connect that image workflow to recipe evaluation.
- Selected contours can be saved as named HSV- or tool-mask-based object types with optional shape filters. Named ROIs, full-box containment checks, and pairwise bounding-box overlap rules are persisted and usable in engineering tests.
- Results are labeled `TEST PASS` / `TEST FAIL`; no production acceptance, release/reject control, audit-grade measurement record, or inspection qualification is implemented.
- Sign-in and role enforcement, release/reject handling, and audit logging remain unimplemented.
- Administration provides local account add, role change, and removal; PBKDF2 password hashes are stored, but the account directory is not an authentication boundary.

### Milestone 7 — GPIO
Status: Not implemented
- No libgpiod integration. Physical outputs must remain disabled until explicitly configured and safety boundaries are reviewed.

### Milestone 8 — Raspberry Pi Zero 2 W
Status: Not validated
- Requires a separate build, memory, and performance validation on the target.

### Milestone 9 — Validation
Status: Partial
- Build and core/UI tests pass. UI tests cover recipe archive and retained history, detected-object-to-ROI/rule use, scanner-triggered result persistence, and history reload.
- The real IMX477 camera enumeration, frame capture, RGB-to-BGR conversion, Qt display, and clean shutdown were exercised on this host.
- No production inspection accuracy, reliability, GPIO, or performance validation has been performed.

## Deployment Goal

The desired handoff is one executable that can be copied between compatible Raspberry Pi systems. This is not yet available. A portable binary must match the target CPU architecture and OS ABI and account for Qt/runtime libraries; camera and device access still depend on Raspberry Pi OS drivers and permissions. Do not claim cross-model portability until tested on both Pi 5 and Zero 2 W.

## Latest Validation

- `cmake -S . -B build`
- `cmake --build build --parallel 2` — rebuilt the application and all test binaries successfully after the landmark/calibration changes.
- Latest UI update rebuilt successfully with `cmake --build build -j2`; `git diff --check` passed.
- Latest full `ctest --test-dir build --output-on-failure` run passed all 3 suites, including the new tracking/zoom, Production ROI, and Diagnostics UI tests.
- Offscreen application startup smoke test remained active for five seconds while camera discovery found a USB UVC device.
- `./build/industrialvision_tests` — passed, including synthetic landmark matching, calibrated measurement/rule evaluation, and recipe JSON round-trip.
- `QT_QPA_PLATFORM=offscreen ./build/industrialvision_ui_tests calibratesScaleAndCapturesNamedLandmarks` — passed the calibration, two-point capture, and physical-distance rule workflow.
- All 13 hardware-independent UI cases passed; the 3 camera tests that do not require libcamera hardware also passed.
- `ctest --test-dir build --output-on-failure` — 3/3 tests passed after fixing libcamera cleanup and making camera enumeration tests hardware-agnostic.
- Offscreen application launch smoke test — window/event loop stayed running for five seconds while camera discovery found a USB UVC device.
- Offscreen Qt startup smoke test — event loop remained active until the intentional timeout.
- Recipe JSON round-trip tests cover escaped text, camera options, rule operators, numeric values/tolerances, parameters, and malformed input rejection.
- SQLite recipe tests cover parameterized values containing SQL punctuation, exact lookup, version listing, and rollback when a duplicate version is rejected.
- UI tests create a recipe in a temporary SQLite database, construct a new window, and verify that the recipe survives the restart.
- Core vision tests use synthetic color targets to verify HSV segmentation, contours/measurements, ROI exclusion, Canny, and binary threshold behavior.
- UI tests exercise rule creation/edit/removal across immutable versions, local user administration/password hashing, image-based rule evaluation, and live-camera Vision Lab analysis.
- Synthetic-image UI workflow verifies contour selection → persisted ROI → presence rule → serial-triggered engineering test → annotated result/history with the exact recipe version.
- Core vision test verifies separate named HSV objects, contour corners, named-region containment, pairwise overlap, and a shape-filtered object detected from the existing binary-threshold mask.
- Core vision test verifies saved landmark templates, template localization, calibrated inter-point distance measurements, rule evaluation, and JSON persistence. UI test calibrates a scale, marks two named points, adds a physical-distance rule, and confirms the recipe test passes.
- Core vision test covers profile minimum/maximum area limits, HSV match-score gating, color-independent tool-mask matching, and JSON persistence of the added profile limits.
- UI tests verify parameter changes refresh the preview without pressing Analyze, ROI coordinates update in the live settings display, and saved object profiles can be edited and persisted.
- UI tests click a contour in the preview and verify its selected row follows the same object when a newly detected larger contour changes the list order. Core tests cover minimum area and maximum-object limiting.
- UI tests verify smoothed object bounds, focus retention over a brief detection miss, zoomed preview click mapping, Production ROI rendering, and live Diagnostics values/actions.
- Responsive-layout UI tests verify the 100% / 90% / 80% scale selector; recipe UI tests verify persistence of the maximum-object setting.
- Recipe JSON/UI tests verify named object/region persistence and readable rules that reference their exact names.
- Recipe archive UI test verifies active recipe selectors are cleared while the archived version remains in SQLite.
- Engineer Lab UI test loads a synthetic PNG, runs HSV/contour analysis against a saved rule, then verifies edits/removals persist as later recipe versions.
- Production preview UI test verifies the preview occupies over 85% of window width and 75% of height.
- `industrialvision_camera_tests`: detected the IMX477 with libcamera, captured a 640x480 RGB888 image, converted it to a 640x480 BGR `cv::Mat`, and cleanly stopped capture.
- `industrialvision_ui_tests`: displayed a live 1920x1080 camera frame in the Qt Production preview.

## Next Work

Known-length physical scale calibration and manually marked/template-matched landmarks are implemented. Next, add checkerboard/planar perspective calibration and validate scale and landmark repeatability on representative labeled parts. Harden database relationships/migrations; implement sign-in and role enforcement before enabling administrative controls. Add recipe release and controlled acceptance only after inspection validation. GPIO remains disabled until its safety behavior is specified and reviewed; build/performance validation on Raspberry Pi Zero 2 W is also pending.

## Last Updated

2026-11-10
