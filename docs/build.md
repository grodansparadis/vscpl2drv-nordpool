# Build the driver from source

The driver is built with CMake 3.16 or newer and a C++17 compiler.

CMake downloads the VSCP sources the driver uses with FetchContent, at a fixed commit that `cmake/vscp-sources.cmake` names. It also downloads nlohmann/json and spdlog. Every download is checked against its SHA256.

To build against a local vscp checkout instead, add `-DFETCHCONTENT_SOURCE_DIR_VSCP_SOURCES=/path/to/vscp`. With `-DFETCHCONTENT_FULLY_DISCONNECTED=ON`, the sources downloaded before are used without network access.

The libraries the driver needs are:

* libcurl (HTTPS);
* Expat (the ENTSO-E XML);
* OpenSSL (the VSCP helper code);
* pthreads, which on Windows comes from PThreads4W.

## Linux (also Raspberry Pi)

```bash
sudo apt install build-essential cmake git pandoc python3 \
                 libcurl4-openssl-dev libssl-dev libexpat1-dev
git clone https://github.com/grodansparadis/vscpl2drv-nordpool.git
cd vscpl2drv-nordpool
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

The driver is `build/libvscpl2drv-nordpool.so`. Then:

* install it in /var/lib/vscp/drivers/level2 with `sudo cmake --install build`;
* or make packages (deb, rpm, tar.gz, zip) in the build folder with `cd build && cpack`.

pandoc makes the man page; without pandoc, the build leaves out the man page.

### Tests

```bash
ctest --test-dir build --output-on-failure
```

There are two tests. Neither needs the network.

* **prices** checks the Nord Pool and ENTSO-E parsers, market time (CET/CEST, days of 23 and 25 hours), hourly averages and the coding of the events.
* **driver** loads the driver and runs it against `test/fake-server.py`, a local stand-in for both price services (python3 3.9 or newer). It checks the events at start, the event when the next period starts, Level II and Level I register reads, and ENTSO-E with hourly prices.

### Cross-compiling for the Raspberry Pi

On Debian or Ubuntu, for 64-bit Raspberry Pi OS (use `armhf` and `arm-linux-gnueabihf` for 32-bit):

```bash
sudo dpkg --add-architecture arm64
sudo apt update
sudo apt install g++-aarch64-linux-gnu libcurl4-openssl-dev:arm64 libssl-dev:arm64 libexpat1-dev:arm64
cmake -S . -B build-arm64 -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc -DCMAKE_CXX_COMPILER=aarch64-linux-gnu-g++ \
  -DCPACK_DEBIAN_PACKAGE_ARCHITECTURE=arm64 -DBUILD_TESTING=OFF
cmake --build build-arm64 -j
cd build-arm64 && cpack -G DEB
```

Build on the Debian release the package is for (bookworm or trixie): the package's dependencies are those of the build system (`libcurl4` or `libcurl4t64`, `libssl3` or `libssl3t64`).

## macOS

Install the Xcode command line tools (`xcode-select --install`) and [Homebrew](https://brew.sh), then:

```bash
brew install cmake pandoc openssl@3 expat
git clone https://github.com/grodansparadis/vscpl2drv-nordpool.git
cd vscpl2drv-nordpool
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$(brew --prefix openssl@3);$(brew --prefix expat)"
cmake --build build -j
ctest --test-dir build --output-on-failure
```

The driver is `build/libvscpl2drv-nordpool.dylib`. `cpack` makes tar.gz and zip archives. The driver uses the libcurl of macOS.

## Windows

You need Visual Studio 2022 or newer, with "Desktop development with C++" (it includes CMake), and [vcpkg](https://vcpkg.io) for the libraries.

In a *Developer PowerShell for VS*:

```powershell
git clone https://github.com/microsoft/vcpkg.git C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat
C:\vcpkg\vcpkg install curl:x64-windows openssl:x64-windows expat:x64-windows pthreads:x64-windows

git clone https://github.com/grodansparadis/vscpl2drv-nordpool.git
cd vscpl2drv-nordpool
cmake -S . -B build -A x64 `
  -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake `
  -DVCPKG_TARGET_TRIPLET=x64-windows
cmake --build build --config Release
```

The driver is `build\Release\vscpl2drv-nordpool.dll`. vcpkg copies the DLLs it needs next to it, and they must stay together.

* To make a zip archive with the driver, its DLLs, the license and a sample configuration, run `cpack --config build/CPackConfig.cmake -G ZIP -C Release`.
* With [NSIS](https://nsis.sourceforge.io) installed, `-G NSIS` makes an installer.

## Build artifacts from CI

Every push builds and tests the driver on GitHub Actions for:

* Linux;
* Windows;
* macOS;
* Raspberry Pi, 32-bit and 64-bit, for bookworm and trixie.

Each platform has its own workflow and status badge. To download the newest packages of a branch, with their checksums checked, run:

```bash
scripts/download-artifacts.sh
```

It needs the [GitHub CLI](https://cli.github.com), signed in with `gh auth login`.

[filename](./bottom-copyright.md ':include')
