# Changes in vscpl2drv-nordpool

Every change that goes into a release is listed here, newest release first.
Add each change under **Unreleased** when it is made. When a release is
tagged, rename **Unreleased** to the version and date, and start a new
**Unreleased** section above it.

## Unreleased

- Docs: link to the documentation at the top of the README
- vscp library b77097bc: VSCP event dates read from JSON and XML were one month late, and the legacy JSON key `vscpObId` is read
- Docs: install with apt from the VSCP apt repository, https://apt.vscp.org
- Manual: the Windows archive holds the curl, expat and zlib DLLs and the C++ runtime (not OpenSSL or pthreads)

## v26.12.2 - 2026-12-17

The first version.

- Fetches the day-ahead electricity prices of a price area once a day, from Nord Pool (no key) or the ENTSO-E Transparency Platform (security token): today's prices at start, tomorrow's from the fetch time (default 13:00 CET) until they are published. Preliminary Nord Pool prices are fetched again until final
- Sends CLASS1.ENERGY_STATUS, Type=1 (Energy price) when each price period starts: the price (24 bits, per kWh or MWh, with decimals), the ISO 4217 currency and the period
- Sends CLASS1.ENERGY_STATUS, Type=2 (Energy prices published) when the prices of a day have been fetched
- Registers with today's and tomorrow's prices, the current price and each day's lowest, highest and average price, read with CLASS2.PROTOCOL or with Level I register events (CLASS1.PROTOCOL, CLASS2.LEVEL1.PROTOCOL), and an MDF
- Quarter-hour prices or hourly averages; price factor and offset for VAT and fees; market time (CET/CEST) without a time zone database
- Packages for Linux, Raspberry Pi (bookworm and trixie, 32- and 64-bit), macOS and Windows; the manual on GitHub Pages and as a PDF
