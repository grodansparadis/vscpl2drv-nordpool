# Events

The driver sends two events of [CLASS1.ENERGY_STATUS](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.energy_status) (class 108). They have the driver's GUID.

## Energy price

**CLASS1.ENERGY_STATUS, Type=1** (VSCP_TYPE_ENERGY_STATUS_PRICE)

Sent when a price period starts: every 15 minutes, or every hour with `resolution` 60. The start of a period is also the end of the period before, so this event marks both. It is also sent when the driver starts (`send-at-start`).

| Byte | Description |
| --- | --- |
| 0 | Index (`index` in the configuration). |
| 1 | Coding. Bits 7-6: the unit, 0 = per kWh, 1 = per MWh. Bits 2-0: the number of decimals of the price. |
| 2-4 | The price, a 24-bit signed integer, MSB first. |
| 5-6 | The currency, ISO 4217 numeric code, MSB first. SEK = 752, EUR = 978, NOK = 578, DKK = 208. |
| 7 | The period. Bit 7: its length, 0 = 15 minutes, 1 = 60 minutes. Bits 6-0: the number of the period in the UTC day, from 0. |

The period starts at (bits 6-0) × 15 minutes after midnight UTC, or (bits 6-0) hours with 60-minute periods. The date is the date of the event (its date and time block).

**Example.** 1.13454 SEK/kWh from 12:15 to 12:30 UTC:

| 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 0x00 | 0x05 | 0x01 | 0xBB | 0x2E | 0x02 | 0xF0 | 0x31 |

* Coding 0x05: per kWh, 5 decimals.
* Price 0x01BB2E = 113454, which is 1.13454.
* Currency 0x02F0 = 752, SEK.
* Period 0x31: 15 minutes, number 49, 49 × 15 minutes = 12:15 UTC.

The price can be negative, which happens when there is more wind and sun than needed. -0.0055 EUR/kWh with 5 decimals is -550, 0xFFFDDA.

## Energy prices published

**CLASS1.ENERGY_STATUS, Type=2** (VSCP_TYPE_ENERGY_STATUS_PRICES_PUBLISHED)

Sent when the prices of a delivery day have been fetched: tomorrow's prices in the afternoon, and today's when the driver starts. The prices can then be read from the [registers](./registers.md). Turn it off with `send-published`.

| Byte | Description |
| --- | --- |
| 0 | Index. |
| 1-2 | The delivery day: year, MSB first. |
| 3 | Month, 1-12. |
| 4 | Day, 1-31. |
| 5 | The number of price periods of the day (96 quarter hours, or 92 and 100 when summer time starts and ends; 24, 23 or 25 hours). |
| 6 | Bit 7: the period length, 0 = 15 minutes, 1 = 60 minutes. |

## Register events

The driver answers register reads and writes addressed to it:

* CLASS2.PROTOCOL, Type=1 (read) and Type=2 (write), with the driver's GUID, are answered with CLASS2.PROTOCOL, Type=3;
* CLASS1.PROTOCOL, Type=9 (read), Type=11 (write), Type=37 (extended page read) and Type=38 (extended page write), with the driver's nickname, are answered with Type=10 and Type=39. They can also come as CLASS2.LEVEL1.PROTOCOL with the driver's GUID in the first 16 bytes.

See [Registers](./registers.md).

Other events from the daemon are ignored.

[filename](./bottom-copyright.md ':include')
