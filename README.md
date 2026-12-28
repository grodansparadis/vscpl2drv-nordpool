# vscpl2drv-nordpool

[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Linux](https://github.com/grodansparadis/vscpl2drv-nordpool/actions/workflows/build-linux.yml/badge.svg?branch=main)](https://github.com/grodansparadis/vscpl2drv-nordpool/actions/workflows/build-linux.yml?query=branch%3Amain)
[![Windows](https://github.com/grodansparadis/vscpl2drv-nordpool/actions/workflows/build-windows.yml/badge.svg?branch=main)](https://github.com/grodansparadis/vscpl2drv-nordpool/actions/workflows/build-windows.yml?query=branch%3Amain)
[![macOS](https://github.com/grodansparadis/vscpl2drv-nordpool/actions/workflows/build-macos.yml/badge.svg?branch=main)](https://github.com/grodansparadis/vscpl2drv-nordpool/actions/workflows/build-macos.yml?query=branch%3Amain)
[![Raspberry Pi 64-bit](https://github.com/grodansparadis/vscpl2drv-nordpool/actions/workflows/build-raspberry-pi-arm64.yml/badge.svg?branch=main)](https://github.com/grodansparadis/vscpl2drv-nordpool/actions/workflows/build-raspberry-pi-arm64.yml?query=branch%3Amain)
[![Raspberry Pi 32-bit](https://github.com/grodansparadis/vscpl2drv-nordpool/actions/workflows/build-raspberry-pi-armhf.yml/badge.svg?branch=main)](https://github.com/grodansparadis/vscpl2drv-nordpool/actions/workflows/build-raspberry-pi-armhf.yml?query=branch%3Amain)
[![PDF manual](https://github.com/grodansparadis/vscpl2drv-nordpool/actions/workflows/docs-pdf.yml/badge.svg?branch=main)](https://github.com/grodansparadis/vscpl2drv-nordpool/actions/workflows/docs-pdf.yml?query=branch%3Amain)

<img src="./logo.png" width="100">

**Documentation:** <https://grodansparadis.github.io/vscpl2drv-nordpool/>

* **Available for**: Linux (also Raspberry Pi, 32- and 64-bit), Windows, macOS
* **Driver Linux**: libvscpl2drv-nordpool.so
* **Driver Windows**: vscpl2drv-nordpool.dll
* **Driver macOS**: libvscpl2drv-nordpool.dylib

A VSCP Level II driver for the day-ahead electricity prices of the European power market. The [VSCP daemon](https://github.com/grodansparadis/vscp-tcpip-daemon) and the [VSCP MQTT daemon](https://github.com/grodansparadis/vscp-mqtt-daemon) can load it. The driver:

* fetches the prices once a day, from [Nord Pool](https://data.nordpoolgroup.com/auction/day-ahead/prices) (no key needed) or from the [ENTSO-E Transparency Platform](https://transparency.entsoe.eu/) (with a free token): today's prices when it starts, tomorrow's when they are published around 13:00 CET;
* sends the price when each price period starts (every quarter hour, or every hour) as a `CLASS1.ENERGY_STATUS` event, with the price, the currency (ISO 4217) and the period;
* sends an event when the prices of a new day are there;
* keeps the prices of today and tomorrow in registers, with the current price and each day's lowest, highest and average price. They can be read with Level II or Level I register events.

Prices can be per kWh or per MWh, with VAT and fees added, and as quarter hours or hourly averages. Price areas: SE1-SE4, NO1-NO5, DK1, DK2, FI, the Baltic areas, and with ENTSO-E most of Europe.

## Documentation

* **The manual:** <https://grodansparadis.github.io/vscpl2drv-nordpool>
* **As a PDF:** [vscpl2drv-nordpool.pdf](https://github.com/grodansparadis/vscpl2drv-nordpool/releases/download/docs-latest/vscpl2drv-nordpool.pdf). Every release also has the PDF of its own version.
* **Man page:** `man vscpl2drv-nordpool`
* **MDF:** [mdf/vscpl2drv-nordpool.json](mdf/vscpl2drv-nordpool.json)
* **The events:** CLASS1.ENERGY_STATUS (108), Type=1 *Energy price* and Type=2 *Energy prices published*, in [the VSCP specification](https://grodansparadis.github.io/vscp-doc-spec)

## Install

[Releases](https://github.com/grodansparadis/vscpl2drv-nordpool/releases) have packages for Linux (deb, rpm, tar.gz), Raspberry Pi (arm64 and armhf deb, for Raspberry Pi OS bookworm and trixie), macOS and Windows, with SHA256 checksums. See [Install the driver](https://grodansparadis.github.io/vscpl2drv-nordpool/#/install).

## Build

The VSCP sources are fetched with CMake's FetchContent, at the commit named in `cmake/vscp-sources.cmake`.

**Linux** (also on a Raspberry Pi):

```bash
sudo apt install build-essential cmake pandoc python3 libcurl4-openssl-dev libssl-dev libexpat1-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

macOS, Windows and cross-compiling for the Raspberry Pi are described in [Build the driver from source](https://grodansparadis.github.io/vscpl2drv-nordpool/#/build).

## Configure

```json
{
  "source": "nordpool",
  "area": "SE3",
  "currency": "SEK",
  "unit": "kWh",
  "decimals": 5
}
```

See [Configure the driver](https://grodansparadis.github.io/vscpl2drv-nordpool/#/configure).

## License

MIT, see [LICENSE](LICENSE). Copyright (C) 2000-2026 Ake Hedman, the VSCP project.
