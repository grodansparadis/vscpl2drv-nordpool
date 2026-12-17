# Configure the driver

The configuration is a JSON file, normally `/etc/vscp/nordpool.json`. Its path is `path-config` in the daemon's driver entry. `path-config` can also hold the JSON itself, as a string that starts with `{`.

A configuration for the Nord Pool prices of Stockholm (SE3) in Swedish kronor per kWh:

```json
{
  "source": "nordpool",
  "area": "SE3",
  "currency": "SEK",
  "resolution": 15,
  "unit": "kWh",
  "decimals": 5,
  "fetch-time": "13:00",
  "logging": {
    "file-enable-log": true,
    "file-log-level": "info",
    "file-path": "/var/log/vscp/vscpl2drv-nordpool.log"
  }
}
```

The same prices from ENTSO-E, in euro per MWh, as hourly averages:

```json
{
  "source": "entsoe",
  "token": "01234567-89ab-cdef-0123-456789abcdef",
  "area": "SE3",
  "resolution": 60,
  "unit": "MWh"
}
```

## The prices

| Key | Default | |
| --- | --- | --- |
| **source** | `"nordpool"` | Where the prices come from: `"nordpool"` or `"entsoe"`. See [Price sources](./sources.md). |
| **area** | `"SE3"` | The price area (bidding zone), such as `SE1`-`SE4`, `NO1`-`NO5`, `DK1`, `DK2`, `FI`, `EE`, `LV`, `LT`. Nord Pool also has `DE-LU`, `NL`, `BE`, `FR`, `AT`, `PL` and more. For ENTSO-E the area can also be an EIC code, such as `10YFI-1--------U`. |
| **currency** | `"EUR"` | Nord Pool: the currency of the prices: `EUR`, `SEK`, `NOK`, `DKK`, `PLN`, `RON`, `BGN`. ENTSO-E prices are always in euro, and this key is ignored. |
| **token** | | The ENTSO-E security token. Needed for ENTSO-E. |
| **resolution** | `15` | `15`: the market's quarter hours. `60`: hourly prices, the average of the four quarter hours. |
| **fetch-time** | `"13:00"` | When to start fetching tomorrow's prices, in market time (CET, or CEST in summer). The prices are normally there at about 12:45-13:00 CET. Until they are, the driver tries again every `retry-interval` seconds. |
| **retry-interval** | `600` | Seconds between tries when a fetch fails or the prices are not there yet. Preliminary Nord Pool prices are fetched again until they are final. At least 10. |
| **timeout** | `30` | Seconds before an HTTP request is given up. |
| **url** | | Another address for the service, such as a proxy or a test server. Default: `https://dataportal-api.nordpoolgroup.com/api/DayAheadPrices` (Nord Pool) or `https://web-api.tp.entsoe.eu/api` (ENTSO-E). |
| **ca-file** | | A CA certificate bundle for HTTPS, when the system's is not to be used. |

## The price in events and registers

| Key | Default | |
| --- | --- | --- |
| **unit** | `"kWh"` | The prices sent are per `"kWh"` or per `"MWh"`. The services give prices per MWh; per kWh is the MWh price / 1000. |
| **decimals** | `5` (kWh), `2` (MWh) | The number of decimals of the prices, 0-7. A price is sent as an integer: 1.13454 SEK/kWh with 5 decimals is 113454. |
| **price-factor** | `1.0` | The price is multiplied by this, for example 1.25 to add 25 % VAT. |
| **price-offset** | `0.0` | Then this is added, in the currency per `unit`, for example the grid fee and energy tax: `0.8` for 0.80 SEK/kWh. |
| **currency-code** | | The ISO 4217 numeric currency code of the events, when the driver does not know the currency. Known: EUR 978, SEK 752, NOK 578, DKK 208, PLN 985, GBP 826, RON 946, BGN 975, HUF 348, CZK 203, CHF 756, USD 840, ISK 352. |

An event holds the price in 24 bits, -8388608 to 8388607. When a price does not fit with the decimals asked for, the event of that price has fewer decimals; the coding byte of the event tells how many. The registers have 32 bits and always use `decimals`.

## Events

| Key | Default | |
| --- | --- | --- |
| **index** | `0` | Data byte 0 of the events, to tell several price drivers apart. |
| **send-published** | `true` | Send *Energy prices published* when the prices of a day have been fetched. |
| **send-at-start** | `true` | Send the current price when the driver starts. Otherwise the first price is sent when the next period starts. |

## Registers

| Key | Default | |
| --- | --- | --- |
| **nickname** | The last byte of the GUID | The driver's nickname for Level I register access. |
| **mdf-url** | | The MDF location in the standard registers 0xE0-0xFF, without `https://`, at most 32 characters. |

## Other

| Key | Default | |
| --- | --- | --- |
| **max-in-queue** | `32000` | The most events waiting for the daemon. |
| **time-offset** | `0` | Seconds added to the clock of the driver. Only for tests. |

## Logging

The `logging` block is the same as for the other VSCP drivers:

| Key | Default | |
| --- | --- | --- |
| **file-enable-log** | `false` | Log to a file. |
| **file-log-level** | `"info"` | `trace`, `debug`, `info`, `warn`, `error`, `critical` or `off`. `debug` also logs every request URL (without the ENTSO-E token). |
| **file-path** | `"/var/log/vscp/vscpl2drv-nordpool.log"` | The log file. |
| **file-pattern** | `"[vscpl2drv-nordpool %c] [%^%l%$] %v"` | The [spdlog pattern](https://github.com/gabime/spdlog/wiki/3.-Custom-formatting) of a line. |
| **file-max-size** | `5242880` | The size at which the file is rotated. |
| **file-max-files** | `7` | Rotated files to keep. |
| **console-enable-log** | `false` | Log to the console (when the daemon runs in the foreground). |
| **console-log-level** | `"info"` | |
| **console-pattern** | `"[vscpl2drv-nordpool %c] [%^%l%$] %v"` | |

[filename](./bottom-copyright.md ':include')
