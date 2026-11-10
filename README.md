# IndustrialVision

IndustrialVision is an in-progress C++17/Qt Widgets application for a local, recipe-driven industrial vision station targeting Raspberry Pi. The current build is an application and workflow prototype, not yet a production inspection system.

## Current Capabilities

- Industrial-style Qt Widgets application; it opens maximized with the live camera view filling nearly the entire Production screen. Use **MENU** to access other pages.
- Versioned recipe creation and JSON import/export, with recipes persisted in local SQLite.
- Engineer Lab: add, edit, and remove rules (each change creates a new recipe version); choose AND/OR/NOT; test a loaded image or current camera frame. Saved object types and regions are retained and can be edited or updated, not deleted.
- OpenCV HSV color segmentation, binary threshold, Canny edges, morphology open/close, contour extraction, rectangular ROI masking/visualization, and overlay/binary-mask display.
- Save named object types from a selected detection using the current HSV color range or any existing OpenCV tool's mask. Optional triangle, quadrilateral, or circle-like contour filters use polygon corners and circularity heuristics.
- Save named rectangular regions from pixel-coordinate ROIs. Named objects can be checked for presence/count, shape descriptors, mean position, full bounding-box containment, minimum segmented-pixel coverage in a named region, and bounding-box overlap with another named object.
- The rule editor exposes these named measurements with readable descriptions, comparator, target, tolerance, required/optional behavior, and per-rule test feedback. AND/OR and single-condition NOT remain available.
- Test measurements: object count, contour area and corners, shape ratios/circularity, average bounding-box center, foreground/edge pixels, and image dimensions. Vision settings and object/region definitions are saved with recipe versions.
- Delete recipes from the active library by archiving them; old recipe versions and inspection history are retained.
- Engineering inspection workflow: accept scanner input, choose an exact recipe version, evaluate the current frame, display an on-image serial/time/test result overlay, save the annotated PNG under `AppDataLocation/inspection-images/`, and save the result and image path to Inspection History.
- Administration: local user add, role change, removal, and salted PBKDF2 password-hash storage.
- Native libcamera RGB888 preview and conversion to OpenCV BGR frames.

All PASS/FAIL results are explicitly engineering tests (shown as `TEST PASS` / `TEST FAIL`) and are not production acceptance decisions. Results include the scanner serial, exact recipe version, timestamp, score, and evaluated rule details in local history, but vision thresholds and inspection accuracy have not been qualified for production.

Object recognition currently uses classical OpenCV segmentation and contour heuristics, not a trained classifier. Bounding-box overlap is a geometric approximation, not proof of physical contact or collision. Positions, ROIs, and areas are pixel-based; named regions retain their reference-image dimensions and scale with frame resolution, but physical calibration (known-length reference or checkerboard/perspective calibration) is deferred. Existing vision tools remain available and can be selected as the segmentation mask for shape-based object profiles.

The local account directory is functional, but sign-in enforcement and role-gated access are not implemented. Do not treat the Admin page as an access-control boundary.

The application database is created under Qt's platform-specific `AppDataLocation` (for example, `~/.local/share/IndustrialVision/industrialvision.sqlite3` on many Linux desktop setups). Annotated inspection images are saved in an `inspection-images` subfolder beside the database; the full image path is shown after each test and recorded in its history notes. Recipe JSON import/export remains available for moving definitions between stations.

## Project Status

See [PROJECT_STATUS.md](./PROJECT_STATUS.md) for the current milestone status, completed work, and validation log.

## Requirements

- C++17 compiler
- CMake 3.16+
- SQLite3 development package
- Qt 6 Widgets and Network development packages
- libcamera development package
- OpenCV development package (core and imgproc)
- Linux / Raspberry Pi OS 64-bit environment

## Install Dependencies

On Debian-based systems, install the native Qt, SQLite, libcamera, and OpenCV development packages:

```bash
sudo apt-get update
sudo apt-get install -y libsqlite3-dev qt6-base-dev qt6-base-dev-tools qt6-tools-dev qt6-tools-dev-tools libcamera-dev libopencv-dev
```

## Build from Source

From the project root:

```bash
cmake -S . -B build
cmake --build build --parallel
```

## Run the Application

```bash
./build/industrialvision_app
```

On startup, the application opens its local recipe database and configured libcamera device, then attempts to show a live RGB888 preview. If storage or a compatible camera cannot be opened, the relevant page displays an error. The scanner-triggered workflow is for engineering evaluation only. Do not use its test results to accept/reject production parts.

## Engineering Tests

1. In **Recipe Library**, create a recipe.
2. Open **Engineer Lab → Vision Lab**, load a test image or use the live camera frame, choose an OpenCV tool, and adjust its parameters. **Live feedback** reruns the preview as settings change; the displayed settings and ROI outline update with it. After loading a test image, click **Use Live Camera** to return to the camera stream. The preview stays above a scrollable control panel. Choose **UI 100% / 90% / 80%** in the top bar to resize text and control spacing. Clear **Live feedback** to pause automatic analysis.
3. Use **Minimum blob area (px²)** to reject small contours. **Maximum objects** retains the largest contours first; `0` means unlimited. Click a contour in the preview to select it; the corresponding table row and bounding box highlight together. The selection follows that object across live refreshes when a close spatial match exists, and clears if the object is no longer detected. Then click **Save Selected as Named Object**. Each named profile can independently limit contour area, corner count, aspect ratio, circularity, and (in HSV mode) color-match score. Select a saved type and click **Edit Selected Type** to adjust its limits.
   - Choose **HSV color range + shape** when color is part of the object's identity.
   - Choose **Current OpenCV mask + shape** to identify by geometry without the profile's HSV filter. Choose an appropriate color-independent mask tool, such as Canny or a grayscale binary threshold, when similar-shaped objects may have different colors. The result still depends on contrast, lighting, and the selected OpenCV tool.
   - The HSV color-match score describes how centrally the detected color falls within the configured ranges. It is a heuristic filter, **not** a machine-learning probability or a validated production confidence.
4. Set the ROI coordinates; **Show ROI overlay** displays its outline while you configure it. **Limit to ROI** controls whether it restricts analysis, independently of whether it is visible. Click **Save Current ROI as Named Region** to create a named zone such as `Pocket`. The region is defined against the current image dimensions.
5. Use **Use Selected Object as ROI** when you want the existing single processing ROI workflow. Use **Save Vision Settings to Recipe** to persist other parameter changes; adding/editing rules and definitions also saves a new version.
6. In **Recipe Rules**, click **Add Rule** and choose readable named conditions. A full-containment count includes an object only when **100% of its bounding box** is inside the region; e.g. set the count target to `>= 2` to require two such detections. The minimum object-pixel coverage measurement is the lowest percentage of segmented pixels inside the region across all detections of that type; e.g. `>= 80` requires every detected object to have at least 80% of its pixels in the region. Use a count/presence rule with coverage when the object must exist as well. Choose the recipe's AND/OR logic and review each condition's test feedback.
7. Return to **Production**, select the intended recipe version, and scan/enter a serial. Press Enter or click **Run Engineering Test**.
8. Review the annotated image and `TEST PASS` / `TEST FAIL` outcome. The ROI outline appears in the saved inspection image when **Show ROI overlay** is enabled. The PNG is saved under `AppDataLocation/inspection-images/`; its full path is shown in the result and recorded with the rule details in **Inspection History**.

This scanner-triggered workflow writes **engineering test** results, not qualified production acceptance results. Validate algorithms on representative labeled parts before any production use.

## Run Tests

```bash
ctest --test-dir build --output-on-failure
```

The UI tests run with Qt's offscreen platform, so they do not require a connected display.

## Clean Build Directory

```bash
rm -rf build
```

## Project Layout

```text
IndustrialVision/
├── CMakeLists.txt
├── README.md
├── PROJECT_STATUS.md
├── include/
│   └── industrialvision/
│       ├── camera/
│       ├── core/
│       ├── database/
│       ├── inspection/
│       ├── production/
│       ├── ui/
│       ├── vision/
│       └── industrialvision.hpp
├── src/
│   ├── camera_manager.cpp
│   ├── main.cpp
│   └── main_window.cpp
├── tests/
│   ├── industrialvision_tests.cpp
│   ├── industrialvision_ui_tests.cpp
│   └── camera_manager_tests.cpp
└── build/
```

## Notes

Native libcamera frame capture, RGB888 preview, and RGB-to-BGR OpenCV conversion are implemented and tested on the current IMX477 system. The app is still not a production inspection system. See [PROJECT_STATUS.md](./PROJECT_STATUS.md) for audited dependencies, implemented versus incomplete milestones, and validation details. A single-file deployment package is a goal, not a current deliverable; cross-device compatibility must be established by testing on each target Raspberry Pi model.
