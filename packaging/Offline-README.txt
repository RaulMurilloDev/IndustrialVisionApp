IndustrialVision ARM64 offline deployment
=========================================

Requires Raspberry Pi OS Trixie (Debian 13) 64-bit with a working desktop,
Raspberry Pi kernel and firmware, and the image's stock Mesa EGL/GLX drivers.
Use Raspberry Pi OS with desktop on the Pi 5 or Zero 2 W/WH. Older Raspberry Pi
OS releases, 32-bit images, and bare Lite installations are outside this
bundle's target. The installer checks architecture, release, and dependency
resolution against the actual target. On the Zero, the IMX477 HQ Camera
requires a Zero-compatible CSI ribbon and working kernel sensor detection.

Copy the entire folder onto the target, including dependencies/ and SHA256SUMS.
From a terminal in the copied folder run:

    bash install-offline.sh --check
    sudo bash install-offline.sh
    industrialvision

Package installation uses disk-backed /var/tmp. To choose another existing
disk-backed directory with sufficient free space, run:

    sudo IV_INSTALL_TMPDIR=/path/on/disk bash install-offline.sh

Run IndustrialVision as the desktop user. To recheck the runtime, run
bash verify-installation.sh. Verify the actual CSI stream and USB capture
in the application with those devices connected.

For a quick Pi 5 test, copy the release AppImage to a folder containing only
one IndustrialVision AppImage. On the development Pi, where the Qt and OpenCV
runtime libraries are available, run:

    chmod +x IndustrialVision-*-aarch64.AppImage
    ./IndustrialVision-*-aarch64.AppImage --appimage-extract-and-run

The AppImage includes the private camera runtime from the matching Debian
package. The whole release folder supplies the dependencies for offline
installation on another Pi.

Build from the included source on the Pi
----------------------------------------

The source/ folder contains the CMake project, code, tests and packaging
scripts. Install the build tools and development headers on Raspberry Pi OS
Trixie 64-bit. This step uses the configured APT repositories and requires
network access unless you already have the development packages.

    sudo apt update
    sudo apt install build-essential cmake ninja-build pkg-config qt6-base-dev libopencv-dev libsqlite3-dev libcamera-dev

From this release folder:

    cd source
    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel -DBUILD_TESTING=OFF
    cmake --build build --parallel 1
    ./build/industrialvision_app

Use one compiler job on the Pi Zero 2 W/WH to limit peak memory. The
serial build used about 900 MiB of peak compiler memory on a Pi 5. On the
Zero, allow at least 1 GiB of disk-backed swap for the build.
To build the test programs too, configure with -DBUILD_TESTING=ON and run
ctest --test-dir build --output-on-failure after compiling.

The application package installs into /opt/industrialvision, with launchers
and a desktop entry under /usr. It ships Raspberry Pi libcamera and
libcamera-base, signed IPA modules and proxies, VC4 and PiSP pipeline data
and IMX477 tuning, and matching PiSP libraries and backend configuration.
The launcher sets runtime discovery paths only in the application process
and its children. Qt uses the Trixie plugin directory configured in qt.conf.

The dependencies/ repository contains the Debian and Raspberry Pi runtime
packages selected by APT, including Qt Core, Gui, Widgets and Network,
X11/Wayland/headless and image format plugins, OpenCV Core, Imgproc,
Imgcodecs and Videoio, SQLite, image/video codecs, and other transitive
libraries. Installer APT sources are limited to this local repository.
The pre-existing OS supplies its loader, glibc, kernel, firmware, graphics
drivers, desktop/compositor, and device permissions. APT rejects plans
requiring package removal. An incompatible image may need a matching bundle.

Installation and upgrades leave user homes and application data paths alone.
Existing recipes, taught references, inspection history, and settings remain
in their original locations. The launcher retains the previous
industrialvision_app command as a compatibility entry point.

PACKAGES.tsv records each package's version, architecture and source.
UPSTREAM-ARCHIVES.txt in dependencies/ and PRIVATE-CAMERA-ARCHIVES.txt
record upstream binaries and their archive hashes. The original system DEBs
retain their license notices under /usr/share/doc. Private camera and PiSP
notices are installed under /usr/share/doc/industrialvision/third-party.
Before redistributing the bundle, make the corresponding sources available
as required by each package's license. The source package names and versions
in PACKAGES.tsv identify the Debian and Raspberry Pi source archives.

Rebuild on Raspberry Pi OS Trixie ARM64 with its native Qt6, OpenCV, SQLite,
and Raspberry Pi libcamera development packages, plus cmake, ninja-build,
dpkg-dev, binutils, curl, pkg-config and Python 3. Use authenticated Trixie
Debian and Raspberry Pi APT indexes. From the repository root run:

    ./scripts/build_offline_arm64.sh

The optional positional argument is a new output directory. Set IV_JOBS
to change build parallelism or IV_PACKAGE_CACHE to reuse official binary
archives. The build can fetch missing packages. Preserve the source
checkout, compiler, authenticated repository snapshot and archive versions
listed in the bundle to reproduce the same release inputs.
