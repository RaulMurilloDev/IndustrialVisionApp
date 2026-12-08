# IndustrialVision

IndustrialVision is an in-progress C++17/Qt Widgets application for a local, recipe-driven industrial vision station targeting Raspberry Pi. The current build is an application and workflow prototype, not yet a production inspection system.

## Current Capabilities

- Industrial-style Qt Widgets application; it opens maximized with the live camera view filling nearly the entire Production screen. Use **MENU** to access other pages.
- Versioned recipe creation and JSON import/export, with recipes persisted in local SQLite.
- Engineer Lab: add, edit, and remove inspection rules, named object types, and named regions (each change creates a new recipe version); test the current image or camera frame.
- Vision Lab smooths displayed detection bounds, holds a selected object's focus through brief misses, and offers zoom-to-selection with image-fit controls. Capture a live frame to pause a moving target while selecting it; resume with **Use Live Camera**. These display aids do not alter measured inspection values.
- **Suggest Settings…** guides the operator through clicking a target and a separate background patch, compares classical segmentation candidates, and displays its two-step status above the preview. It updates editable settings and can be cancelled by pressing the same button again; suggestions are never saved automatically.
- OpenCV numeric settings use bounded circular dials with visible numeric values and min/max limits. The contour-area dial is logarithmic so it remains adjustable across small and large thresholds.
- OpenCV HSV and sampled-background segmentation, binary threshold, Canny edges, morphology open/close, contour extraction, rectangular ROI masking, and overlay/binary-mask display. Sample a clear background patch to automatically separate foreground objects of different colors. Detected boxes support recipe-saved palette colors and adjustable fill opacity.
- Production draws the selected recipe's visible ROI with the product label, and includes the scanned serial on the inspected ROI image. Diagnostics reports camera/frame, database, vision, and runtime status and can refresh camera discovery.
- The optional ROI overlay is a translucent filled box and can be hidden independently of ROI analysis.
- Save named object types from a selected detection using the current HSV color range or any existing OpenCV tool's mask. Optional triangle, quadrilateral, or circle-like contour filters use polygon corners and circularity heuristics.
- Save named rectangular regions from pixel-coordinate ROIs. Named objects can be checked for presence/count, shape descriptors, mean position, full bounding-box containment, minimum segmented-pixel coverage in a named region, and bounding-box overlap with another named object.
- Calibrate a recipe's pixel scale by clicking the ends of a known length and entering its value/unit. When calibrated, new landmark-distance rules default to the physical unit and explicitly label pixel distances as uncalibrated; rule feedback includes the measured unit. Mark named grayscale-template landmarks on named objects, locate them in later detections, and evaluate point counts or inter-point distances in pixels or calibrated units.
- Each rule independently defines whether a matched condition passes or rejects the item, with a configurable defect message. All rules are evaluated in recipe order without stopping at the first failure; engineers can test one selected rule or review all rule outcomes together. Older NOT recipes are imported as a single reject-if-matched rule; older AND/OR recipes are migrated to independent checks.
- Test measurements: object count, contour area and corners, shape ratios/circularity, average bounding-box center, foreground/edge pixels, and image dimensions. Vision settings and object/region definitions are saved with recipe versions.
- Delete recipes from the active library by archiving them; old recipe versions and inspection history are retained.
- Engineering inspection workflow: accept scanner input, choose an exact recipe version, evaluate the current frame, display an on-image serial/time/test result overlay, and save the evidence and rule results to the configured folders and Inspection History.
- Administration: local user add, role change, removal, and salted PBKDF2 password-hash storage.
- Selectable libcamera and Linux V4L2 video inputs (including compatible USB microscopes), with RGB preview and OpenCV frame conversion.

All PASS/FAIL results are explicitly engineering tests (shown as `TEST PASS` / `TEST FAIL`) and are not production acceptance decisions. Results include the scanner serial, exact recipe version, timestamp, score, and evaluated rule details in local history, but vision thresholds and inspection accuracy have not been qualified for production.

Object recognition currently uses classical OpenCV segmentation and contour heuristics, not a trained classifier. Landmark localization uses grayscale template matching within each detected object's bounding box; it is sensitive to lighting, rotation, occlusion, and large appearance changes. Bounding-box overlap is a geometric approximation, not proof of physical contact or collision. A known-length scale is recipe-specific and assumes the measured object stays in the same plane and camera geometry as calibration; perspective/checkerboard correction is not implemented. Generic positions, ROIs, and areas remain pixel-based; named regions retain their reference-image dimensions and scale with frame resolution.

The local account directory is functional, but sign-in enforcement and role-gated access are not implemented. Do not treat the Admin page as an access-control boundary.

### Storage locations and test cleanup

Sign in as an administrator and open **Administration → Storage Locations**. Choose separate folders for **PASS evidence** and **REJECT evidence**. Each new saved test writes an annotated PNG, an original PNG, and a JSON file to the corresponding folder. FAIL, HOLD, and ERROR evidence goes to REJECT. The default folders are `inspection-images/PASS` and `inspection-images/REJECT` under Qt's application data directory (`~/.local/share/IndustrialVision` on a typical Raspberry Pi OS desktop).

Use **Choose Folder…** beside **Database file** to copy the active SQLite database, including recipes, accounts, and history, and start using it from the chosen folder. The original file is kept. Choose a folder that does not already contain an `industrialvision.sqlite3` file. Use **Open Folder** to see the active locations. Recipe JSON import/export remains available for moving definitions between stations.

To clean up old tests, use **Open Folder** beside **Previous default evidence folder** to find the images and JSON files saved before the folder split. For a specific run, select it in **History** and click **Open Selected Evidence Folder**. Delete the unwanted evidence files in the file manager, then use **Clear Inspection History** in Administration to remove all test rows from the active database. That button preserves recipes, accounts, and evidence files.

### Evidence image size

In **Administration → Evidence Image Size**, future annotated and original evidence
PNG files can be saved at 100%, 75%, 50%, or 25% of their original dimensions.
This is dimension scaling, so the options provide predictable 25% steps without
changing the evidence resolution metadata or inspection measurements. Existing
evidence files are not modified.

### Inspection retention and GPIO output

In **Administration**, **Inspection Retention** can limit the number of saved history records. Set a maximum (for example, `100000`) and a purge size (for example, `1000`). At the limit, the oldest rows are deleted in batches and the corresponding oldest evidence groups in the PASS/REJECT folders are removed. Set the maximum to `0` or choose **Disabled** to turn off automatic retention.

**GPIO Output Action** can pulse an output line after an inspection. Select the Linux GPIO chip name (for example, `gpiochip0`), output line number, and pulse duration, then enable the action. It uses the `gpioset` utility provided by libgpiod; it does not add itself to an inspection recipe and remains a station-wide post-inspection action. GPIO input triggering is not currently implemented.

## Project Status

See [PROJECT_STATUS.md](./PROJECT_STATUS.md) for the current milestone status, completed work, and validation log.

## Requirements

- C++17 compiler
- CMake 3.16+
- SQLite3 development package
- Qt 6 Widgets and Network development packages
- libcamera development package
- OpenCV development package (core, imgproc, and videoio)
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

CMake copies this README into the build folder next to the compiled application.

## Offline ARM64 deployment

Build a Raspberry Pi OS Trixie (64-bit) desktop bundle on the Pi 5. The release
script uses ARM64 `appimagetool` from your PATH or
`build-offline/appimage-tools/appimagetool`. Set `APPIMAGETOOL` to use another
location. It can use a local ARM64 Type 2 runtime at
`build-offline/appimage-tools/runtime-aarch64` or the path in `APPIMAGE_RUNTIME`.
See the [appimagetool releases](https://github.com/AppImage/appimagetool/releases)
and [Type 2 runtime releases](https://github.com/AppImage/type2-runtime/releases).

```bash
./scripts/build_offline_arm64.sh
```

If the default output folder already exists, pass a new output path, for example
`./scripts/build_offline_arm64.sh dist/IndustrialVision-ARM64-Offline-next`.

Copy the entire output folder (by default `dist/IndustrialVision-ARM64-Offline/`)
to the target. It includes this README and the deployment guide (`README.txt`).
Open a terminal in the copied folder and run:

```bash
bash install-offline.sh --check
sudo bash install-offline.sh
bash verify-installation.sh
industrialvision
```

### Test on the Pi 5 with the AppImage

The bundle also contains `IndustrialVision-<package-version>-aarch64.AppImage`,
built from the same Debian package with its private camera runtime. For a Pi 5
with the Qt and OpenCV runtime dependencies available, copy the AppImage and
run it as the desktop user:

```bash
chmod +x IndustrialVision-*-aarch64.AppImage
./IndustrialVision-*-aarch64.AppImage --appimage-extract-and-run
```

Use a directory containing a single release AppImage for these commands. The
extract-and-run option works without a FUSE mount. For offline installation
with dependencies on another Pi, copy the full release folder.

The application uses a private Raspberry Pi camera runtime. The local package
repository supplies Qt, OpenCV, SQLite and their dependencies. The target
supplies the Raspberry Pi kernel, firmware, glibc and desktop graphics drivers.
See [the offline deployment guide](packaging/Offline-README.txt) for prerequisites,
camera details and rebuild inputs.

The legacy CMake `package-deb` and `package-appimage` targets require their
runtime libraries to be installed on the host. Use the offline bundle for
USB deployment.

## Camera settings on Raspberry Pi

In **System Diagnostics → Camera Settings**, engineers and administrators can
select a camera, profile, resolution, acquisition FPS and preview limit. Apply
saves the settings and restarts capture. The Pi Zero 2 W/WH starts with the Low
Resource profile (640×480 at 10 FPS, two OpenCV threads and a three-buffer target).
The Pi 5 and other systems start with High Performance (1920×1080 at 30 FPS).
Balanced starts at 1280×720 at 15 FPS. Use Restore Profile Defaults to reset the
controls for the selected profile, then Apply to save them.

Production inspections require the capture resolution recorded in the recipe.
If it differs, restore the recipe's resolution or create and retrain a recipe at
the new capture resolution. A matching resolution alone does not establish that
camera placement, field of view, or calibration is unchanged.

The offline installer uses disk-backed `/var/tmp`. To use another existing
disk-backed directory, run `sudo IV_INSTALL_TMPDIR=/path/on/disk bash install-offline.sh`.

## Run the Application

```bash
./build/industrialvision_app
```

The application window opens before camera discovery starts. It searches for libcamera and V4L2 inputs, prefers a USB/V4L2 device when no saved camera is available, and automatically retries discovery every three seconds if a camera is disconnected or unavailable. You can also use **Refresh devices** or select another camera, including a compatible USB microscope. The Production page remains available without a camera; live capture and inspection require an available input. The scanner-triggered workflow is for engineering evaluation only. Do not use its test results to accept/reject production parts.

If `rpicam-hello --list-cameras` finds the camera in the Raspberry Pi desktop terminal but the app cannot see any camera devices in your editor session, run the app from that desktop terminal. Stop any running `rpicam-hello` preview with Ctrl+C first so it releases the camera.

## Engineering Tests

1. In **Recipe Library**, create a recipe.
2. Open **Engineer Lab → Vision Lab** and load a test image or use the live camera frame. For a semi-automatic starting point, click **Suggest Settings…**, click inside the target, then click a clear background patch. The app compares color, background-difference, and (when useful) grayscale-threshold segmentation, then proposes the best fit for those samples. It updates the editable controls and preview, but does not save to the recipe; inspect the separation, make small adjustments, then click **Save Vision Settings to Recipe**. This is a classical-CV heuristic, not object recognition; results depend on representative sample points and scene lighting.
   For moving objects, **Capture Current Frame** freezes the latest frame before selection; **Use Live Camera** resumes the stream. **Sample Background…** remains available for background-only sampling. **Live feedback** reruns the preview as settings change. Choose a detection-box color and fill opacity (`0%` is outline-only; `100%` is solid), then save the settings to the recipe. Choose **UI 100% / 90% / 80%** in the top bar to resize text and control spacing. Clear **Live feedback** to pause automatic analysis.
3. Use **Minimum blob area (px²)** to reject small contours. **Maximum objects** retains the largest contours first; `0` means unlimited. Click a contour in the preview or select its table row; the corresponding box highlights and the selection follows the object across live refreshes when a close spatial match exists. Then click **Save Selected as Named Object**. Each named profile can independently limit contour area, corner count, aspect ratio, circularity, and (in HSV mode) color-match score. Select a saved type before **Add Count Rule…** to create a count rule for that type; otherwise the rule counts all segmented objects. Select a saved type and click **Edit Selected Type** to adjust its limits.
   - Choose **HSV color range + shape** when color is part of the object's identity.
   - Choose **Current OpenCV mask + shape** to identify by geometry without the profile's HSV filter. Choose an appropriate color-independent mask tool, such as Canny or a grayscale binary threshold, when similar-shaped objects may have different colors. The result still depends on contrast, lighting, and the selected OpenCV tool.
   - The HSV color-match score describes how centrally the detected color falls within the configured ranges. It is a heuristic filter, **not** a machine-learning probability or a validated production confidence.
4. Set the ROI coordinates; **Show ROI overlay** displays a translucent filled box while you configure it and can be unchecked to hide it. **Limit to ROI** controls whether it restricts analysis, independently of whether it is visible. Click **Save Current ROI as Named Region** to create a named zone such as `Pocket`. The region is defined against the current image dimensions. Select a saved object type or named region and use its Delete button to remove it; each deletion creates a new recipe version.
5. Use **Use Selected Object as ROI** when you want the existing single processing ROI workflow. Use **Save Vision Settings to Recipe** to persist other parameter changes; adding/editing rules and definitions also saves a new version.
6. Click **Calibrate Physical Scale**, enter the known distance and unit, then click both ends of that distance in the preview. Calibrate using a reference in the same plane and camera setup as the inspected object.
7. Select a detected object and click **Mark Landmark**. Choose its saved object type, name the point, and click the point in the preview. Repeat for other landmarks. The app stores a small grayscale template and searches for it inside each matching object. In **Recipe Rules → Add Rule**, choose landmark found counts or the mean distance between two landmarks across matches; distance rules are available in pixels and, after calibration, the chosen unit.
8. In **Recipe Rules**, add other readable conditions as needed. A full-containment count includes an object only when **100% of its bounding box** is inside the region; e.g. set the count target to `>= 2`. The minimum object-pixel coverage is the lowest percentage inside the region across detections; e.g. `>= 80` requires every detected object to have at least 80% of its pixels there. Use a count/presence rule with coverage when the object must exist. Choose the recipe's AND/OR logic and review each condition's test feedback.
   The image fills the left workspace; resize the divider to adjust the right-hand controls. Use **Zoom +**, **Zoom -**, or Ctrl + mouse wheel to zoom, **Hand** and drag to pan, and **Fit** to restore the full image. Turn **Hand** off to draw or edit an ROI. The inspections list, recipe results, and advanced rules are in the scrollable right-hand panel.
   Named regions and landmark rules here apply to segmented object types, not Object Teaching state recognition. Taught-object presence rules currently use a separate fixed-position fixture window and do not provide a named-region/required-state/landmark chain.
9. Return to **Production**, select the intended recipe version, and scan/enter a serial. Press Enter or click **Run Engineering Test**.
10. Review the annotated image and `TEST PASS` / `TEST FAIL` outcome. When **Show ROI overlay** is enabled, the ROI displays the product label during live preview and the product label plus scanned serial on the saved inspection image. The image path is shown in the result and recorded with the rule details in **Inspection History**.

This scanner-triggered workflow writes **engineering test** results, not qualified production acceptance results. Validate algorithms on representative labeled parts before any production use.

## Object Teaching, Multiple References and Object States (MVP 1 + MVP 2)

**Engineer Lab → Object Teaching** teaches an object by hand, finds it again in a different image and, optionally, tells which *physical state* it is in. It works from image files; no camera is required. Object identity (which object), object state (e.g. OPEN/CLOSED) and inspection acceptance are separate concepts: this page never produces PASS/FAIL.

**Teach an object (MVP 1 workflow, unchanged)**

1. Click **Freeze Camera Frame** (copies the latest live frame) or **Open Image…**.
2. Click **Teach Object** and drag a rectangle on the image. Drag an edge/corner to resize or the body to move it; draw again or press **Cancel Selection** / `Esc` to discard. Selections cannot start outside the image, are clamped to it, and must be at least 16×16 px. The ROI is stored in original image pixels, independent of window size. Automatic detection overlays are not drawn on this tab.
3. In **Object Library**, enter a name such as `CPA_Type_A` (letters, digits, space, `_`, `-`, `.`; names are unique, case-insensitively) and click **Save as New Object**. **REFERENCE SAVED** means only that the files exist on disk; it does not mean recognition was verified. Saving never overwrites an existing object.
4. After a restart, choose the object under **Object**, open or freeze a *different* image, and click **Test Recognition**. The result shows `MATCH`, `NO MATCH`, `UNCERTAIN` or `ERROR`, the raw `TM_CCOEFF_NORMED` score, and a box only around the candidate location found in the new image (**RECOGNITION TESTED**). Testing one of the object's own teaching images is reported as *not tested*. Matching runs on a worker thread; the button shows "Testing…" meanwhile.

**Add more reference examples of the same object**

Select the object, open another image, **Teach Object**, draw the object and click **Add Reference Example to Selected Object**. The summary shows e.g. `CPA_Type_A — 4 reference examples`; examples are labelled `Reference_001`, `Reference_002`, … (labels are never reused). **View…** shows an example's source image with its ROI; **Delete…** asks for confirmation and never deletes the parent object (the last reference cannot be removed). Teach examples with different lighting, positions or states so one object is not forced to match through a single image.

**Teach states (physical conditions, not verdicts)**

1. **Object States** tab → name a state (`OPEN`, `CLOSED`, `ENGAGED`, … any names) and click **Add State**. Add at least two.
2. Open an image showing the object in one state, **Teach Object**, draw the object ROI and click **1. Set Object ROI**. Then draw (or move) the **State ROI** around the feature that changes — e.g. the latch — and, with the state selected, click **2. Add State Example**. You choose the state label explicitly; the app never assigns it. Repeat with other images, at least twice per state.
3. The first example defines the State ROI, stored **relative to the object ROI's top-left corner** (not in camera coordinates). The state ROI must overlap the object ROI, but may extend beyond it to include an open or enlarged feature; it must fit inside the image. Later examples may differ in size and position. After **Set Object ROI** the first State ROI is proposed at the expected position. **Reset State ROI…** deletes all state examples so a different region can be defined. Draw the object ROI consistently around the stable part of the object.
4. **Test Recognition** now shows the object result, the reference that produced it, the predicted state, the raw score of every state and the final state result (`CLOSED`, `OPEN`, `UNKNOWN` or `ERROR`). **Show diagnostics** adds per-reference scores, the competing candidate and the state alignment window.

**Storage and migration.** Objects live in `AppDataLocation/object-references/<object-uuid>/`:

```text
reference.json                      schema 2 metadata (ids, labels, ROIs, hashes, criteria, states)
references/<ref-uuid>/source.png    lossless source image of a reference example
references/<ref-uuid>/crop.png      cropped template
states/<state-uuid>/<example-uuid>/source.png, crop.png
```

All parts are addressed by stable UUIDs, not display names. Folders are assembled under a hidden `.staging-*` name and renamed into place, and `reference.json` is replaced atomically, so an interrupted change is never loaded half-written. Crops carry a SHA-256 checksum, source images are checked by size, relative paths are validated, and missing, corrupted or inconsistent files make an object fail to load (it is listed as a problem and ignored) instead of being used. **MVP 1 data (schema 1) keeps working:** it is read as an object with one reference (`Reference_001`, with a stable id derived from the object's id), nothing is rewritten by reading, and the first change (adding a reference, state, …) upgrades `reference.json` to schema 2 atomically after saving the original as `reference.v1.json`. The old `source.png`/`crop.png` are not moved.

**Object recognition with several references.** The current single-template matcher (`cv::matchTemplate`, `TM_CCOEFF_NORMED`, grayscale) runs once per reference. Candidate peaks whose rectangles overlap by at least 40 % (intersection over union) are consolidated as the same physical object, so references of different sizes do not produce several boxes for one object. The consolidated candidate keeps the **raw score of the best reference** (scores are never averaged) and names that reference. `MATCH`: the best candidate reaches the threshold and no spatially distinct candidate does. `UNCERTAIN`: a distinct candidate from any reference also reaches the threshold or lies within the 0.05 margin of the best score (both boxes are shown). `NO MATCH` / `ERROR` as before; a reference that is larger than the search image is skipped and reported, not fatal. The default threshold of 0.80 and the margin are **provisional**, raw correlation values, not probabilities.

**State recognition (classical baseline).** Only when the object result is `MATCH`, the State ROI is mapped using the detected pose; if it falls outside the image the state is `UNKNOWN`. With a valid pose, the search image is aligned to the object's reference orientation and scale before comparing the state examples. A state's score is the **maximum over its examples**. The best state must meet the configured minimum similarity and separation from the runner-up, otherwise it is `UNKNOWN`. Examples must be provided for at least two states. The thresholds and alignment tolerance are provisional, editable under **Criteria**, and are not calibrated probabilities.

**Limitations.** This is classical template matching, not general rotation, scale or perspective invariance. Pose alignment depends on a correct object match and is provisional; similar-looking objects or repeated patterns can score high, while occlusion and lighting changes can lower scores. State crops should cover the same physical feature in each example, including its full range of motion. Flat regions cannot be taught because normalized correlation is undefined there. Taking the maximum over examples favours the state with more or more varied examples. If the changing feature is a large part of the object, teach object references in both states. Validate against representative positive and negative images before relying on any result.

## Fixed-tray engineering tests

1. Create a recipe with the full-tray camera running so the recipe records the full capture size. Crop one representative slot from a tray image at native pixel size and open it with **Load Test Image** in the fixture editor. Draw the fixture ROIs on that crop so they are relative to the slot’s top-left corner. The same rules apply independently to each occupied slot. Recipes containing legacy measurement rules are unavailable for tray tests.
2. In Production, scan the part number if scan linkage is enabled. Click **Run Tray Test** and enter the grid dimensions. The grid starts at the upper-left corner of the image and divides it into equal pixel-sized cells, up to 20 total. Any remainder pixels at the right or bottom are outside the grid.
3. Scan each serial into its numbered physical slot. Pressing Enter advances to the next field. Leave empty slots blank. The test uses the slots you assign and does not verify whether an unassigned slot contains a part.
4. Click **Capture and Inspect** to use one camera frame for the batch. Each assigned serial gets a separate Inspection History record with its slot crop and rule evidence. The records share a batch ID and the original tray image under the application’s inspection image folder. Live camera resolution and orientation must match the recipe.

## Fixture-Based Fixed-ROI Inspection

Fixture mode is deterministic and local: no full-image object detection is used.

1. In **Engineer Lab → Object Teaching → Object States**, select an object and draw a fixed-size ROI in the image.
2. Click **Use Selected ROI as Fixture**, enter the positional tolerance X/Y and click **Enable Fixture Search**.
3. Select a state if the object has a required physical state. The required state is stored with the object.
4. Every reference crop must exactly match the fixture width and height. A mismatch is reported and is not silently resized.

Recognition evaluates only:

```text
x in [expected_x - tolerance_x, expected_x + tolerance_x]
y in [expected_y - tolerance_y, expected_y + tolerance_y]
```

All integer top-left positions are covered; the candidate size is always the exact fixture width and height. If the best match lands at a tolerance boundary and improves at the immediately adjacent out-of-window position, it is held as UNKNOWN rather than accepted. Objects elsewhere in the image do not influence the result. The final result includes expected ROI, detected ROI, x/y offset, fixed candidate size, raw score, required/detected state and PASS/FAIL/UNKNOWN/HOLD decision.

When a State ROI is configured, fixture presence matching excludes that region from the object template. This keeps the object detectable when a feature such as a latch or marking is missing; the excluded region is then evaluated separately as PRESENT/GOOD/WRONG/MISSING state evidence.

- PASS: object confidently matches and required state is confirmed.
- FAIL: object matches but the detected state differs.
- UNKNOWN/HOLD: object missing, ambiguous, outside the window, or state not reliable.
- ERROR: invalid ROI, mismatch or processing failure.

For serial-number-triggered Production inspection, a taught object is evaluated when a recipe object profile has the same name. Fixture decisions can override legacy recipe PASS/FAIL as `FAIL` or `UNKNOWN/HOLD`; legacy image capture and evidence saving remain in use.

## MVP 4: Recognition Performance and Alignment

Recognition uses cached decoded grayscale templates and a coarse-to-fine search:

- Reference grayscale/coarse representations are cached per object and reused until reference signatures change.
- The scene is preprocessed once.
- An enlarged local region is searched after a coarse 25%-scale location pass.
- Limited ±15°, ±10° and ±5° rotation variants are evaluated for object localization.
- ±5% and ±10% scale variants are available in the baseline matcher.
- The result includes a reusable 2×3 similarity/pose matrix, center, tentative scale and validity. Rotation is reported as unvalidated until geometric consistency can be established reliably.
- The Engineering UI can show or copy preprocessing, reference, localization and total timings.
- Heavy recognition runs on the existing Qt worker thread and blocks no repeated concurrent test.

No speedup is claimed for the old 15-second real-photo baseline until it is measured here. The deterministic benchmark suite currently measures, on this repository's Raspberry Pi class environment:

- Synthetic 640×480 scene.
- Fifteen synthetic reference examples.
- Release build.
- Uncached median: approximately 3527 ms.
- Cached coarse-to-fine median: approximately 501 ms.
- Measured speedup: approximately 7.0×.

This benchmark is not a real-CPA accuracy result and is not a desktop or Raspberry Pi Zero 2 W production guarantee.

State ROIs remain relative to the object. State comparisons use the detected pose when available, the configured alignment tolerance, and native example crop sizes. Robustness to rotation and scale requires validation on representative images.

## Run Tests

## Production scan linkage

Enable **part-number and serial-number scan linkage** in User Administration to require
two scans in Production:

1. The part-number scan selects the recipe using that recipe's configured patterns.
2. The serial-number scan must match the recipe's configured regular expression.
3. The inspection runs once both scans are valid. The combined traceability value is
   stored with the evidence image and JSON record, and the part number and serial
   number are stored separately in inspection history.

Recipe JSON uses these string parameters for the linkage rules:

- `scan.part.pattern.0`, `scan.part.pattern.1`, etc. — regular expressions, checked
  in numeric order.
- `scan.part.pattern.0.priority`, etc. — optional integer priorities for overlapping
  patterns.
- `scan.serial.format` — serial pattern format token list (e.g. `L,L,N,N` or `=L,=X,N,N`).
- `scan.serial.regex` — the compiled or custom serial-number regular expression.

In the **Add / Edit Part-number Mapping** dialog, engineers configure the serial
pattern dynamically using character-position selectors:

- **Length**: Set the total number of characters/digits (1 to 30).
- **Position rules**: Select the required type for each position:
  - `Letter (A-Z, a-z)` (`L`)
  - `Number / Digit (0-9)` (`N`)
  - `Letter or Number` (`A`)
  - `Symbol` (`S`)
  - `Space` (`_`)
  - `Symbol or Space` (`W`)
  - `Any character` (`?`)
  - `Fixed character` (`=<char>`, e.g. `=L` or `=-`)
- **Quick presets**: One-click fill for All Letters, All Numbers, All Alphanumeric, or All Any.
- **Custom / Advanced regex**: Optional toggle for raw regular expressions.

Use anchored expressions such as `^LH6T-14B322-(AB|AC)$` and
`^[A-Z]{2}[0-9]{13}$` when the entire scan must conform to the rule.

```bash
ctest --test-dir build --output-on-failure
```

The UI tests run with Qt's offscreen platform, so they do not require a connected display. The teaching tests use synthetic images generated in code, no camera and no image files from the repository:

- `industrialvision_teaching_tests` (no GUI): ROI geometry and State ROI coordinate transformations, name/ROI validation, schema 2 persistence across store instances, multiple references and states per object, ownership and removal rules, MVP 1 (schema 1) loading and upgrade, missing/corrupted/tampered files, single- and multi-reference matching, duplicate-candidate consolidation, ambiguous matches, state selection on controlled examples, `UNKNOWN` for similar scores / low similarity / unlocated object / unalignable State ROI, and configuration errors. Always use different images for teaching and recognition.
- `industrialvision_teaching_ui_tests`: mouse selection on the canvas, the MVP 1 save → restart → recognize workflow, the multi-reference + states workflow across a restart, confirmation dialogs, the example viewer, and the asynchronous recognition (busy state, discarded stale results).

To additionally check an existing installation, run the core test on a *copy* of its data (the originals are never modified): `OVI_REAL_DATA_DIR=~/.local/share/IndustrialVision/object-references ./build/industrialvision_teaching_tests`.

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
│   ├── main_window.cpp
│   └── teaching/
├── tests/
│   ├── industrialvision_tests.cpp
│   ├── industrialvision_ui_tests.cpp
│   ├── teaching_tests.cpp
│   ├── teaching_ui_tests.cpp
│   ├── teaching_test_support.hpp
│   └── camera_manager_tests.cpp
└── build/
```

## Notes

Native libcamera frame capture, RGB888 preview, and RGB-to-BGR OpenCV conversion are implemented and tested on the current IMX477 system. The app is still not a production inspection system. See [PROJECT_STATUS.md](./PROJECT_STATUS.md) for audited dependencies, implemented versus incomplete milestones, and validation details. Test camera compatibility and performance on each target Raspberry Pi model.
