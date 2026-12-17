% VSCPL2DRV-NORDPOOL(1) VSCP Level II driver
% Åke Hedman, the VSCP project
% December 2026

# NAME

vscpl2drv-nordpool - day-ahead electricity prices as VSCP events

# SYNOPSIS

**libvscpl2drv-nordpool.so** (Linux), **vscpl2drv-nordpool.dll** (Windows), **libvscpl2drv-nordpool.dylib** (macOS)

A VSCP Level II driver, loaded by the VSCP daemon (**vscpd**(8)) or the VSCP MQTT daemon (**mqttvscpd**(8)). It is configured with a JSON file. The path of that file, or the JSON itself, is **path-config** in the daemon's driver entry.

# DESCRIPTION

The driver fetches the day-ahead electricity prices of a price area from Nord Pool (no key needed) or from the ENTSO-E Transparency Platform (with a security token): today's prices when it starts, and tomorrow's once a day after they are published, around 13:00 CET.

* When a price period starts (every 15 minutes, or every hour with **resolution** 60) it sends **CLASS1.ENERGY_STATUS, Type=1 (Energy price)**: the price, its currency (ISO 4217), and the period.
* When the prices of a new day are there it sends **CLASS1.ENERGY_STATUS, Type=2 (Energy prices published)**.
* The prices of today and tomorrow, the current price and the lowest, highest and average price of each day can be read from the driver's registers, with Level II register events (**CLASS2.PROTOCOL**) or Level I register events (**CLASS1.PROTOCOL**, or **CLASS2.LEVEL1.PROTOCOL** with the driver's GUID).

# DAEMON CONFIGURATION

In */etc/vscp/vscpd.json* (or */etc/vscp/mqttvscpd.json*), in the **level2** list of **drivers**:

```
{
  "enable": true,
  "name": "nordpool",
  "path-driver": "/var/lib/vscp/drivers/level2/libvscpl2drv-nordpool.so",
  "path-config": "/etc/vscp/nordpool.json",
  "guid": "FF:FF:FF:FF:FF:FF:FF:F5:01:00:00:00:00:00:00:01"
}
```

# DRIVER CONFIGURATION

**source**
: "nordpool" (default) or "entsoe".

**area**
: The price area: SE1-SE4, NO1-NO5, DK1, DK2, FI, EE, LV, LT, and for ENTSO-E also DE-LU, NL, BE, FR, AT, PL or an EIC area code.

**currency**
: Nord Pool: the currency of the prices (EUR, SEK, NOK, DKK, ...). ENTSO-E prices are always in EUR.

**token**
: The ENTSO-E security token.

**resolution**
: 15 (default, the market's quarter hours) or 60 (hourly averages).

**unit**, **decimals**
: The prices in events and registers: per "kWh" (default, 5 decimals) or "MWh" (2 decimals).

**price-factor**, **price-offset**
: The price sent is price * factor + offset, in the unit, for example to add VAT and fees.

**fetch-time**
: When to start fetching tomorrow's prices, market time (CET/CEST), default "13:00". The driver tries again every **retry-interval** seconds (600) until they are there.

**index**
: Data byte 0 of the events. **nickname**: the Level I node address for register access (default the last byte of the GUID). **mdf-url**: the MDF location in the standard registers.

**send-published**, **send-at-start**
: Send Type=2 when new prices are fetched, and the current price when the driver starts (both true).

**logging**
: As for the other VSCP drivers: **file-enable-log**, **file-log-level**, **file-path**, **console-enable-log**, ...

# FILES

*/var/lib/vscp/drivers/level2/libvscpl2drv-nordpool.so*
: The driver.

*/usr/share/vscpl2drv-nordpool/nordpool.json*
: A sample configuration.

# SEE ALSO

**vscpd**(8), **mqttvscpd**(8)

The manual: <https://grodansparadis.github.io/vscpl2drv-nordpool>

# NOTES

Nord Pool's data portal API is the API behind Nord Pool's web site. Nord Pool's terms limit how its data may be used commercially; for that, use ENTSO-E or a Nord Pool subscription.
