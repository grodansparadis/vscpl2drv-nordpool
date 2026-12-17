# Registers

The prices, and the state of the driver, can be read from its registers. The register space is that of a Level II node: 32-bit addresses, with the standard registers at 0xFFFFFF80-0xFFFFFFFF. Only the user id and the page select registers can be written.

A price is a 32-bit signed integer, MSB first, in the currency of registers 0x02-0x03 per the unit of register 0x04, with the decimals of register 0x04. 0x80000000 means that there is no price. With per kWh and 5 decimals, 113454 is 1.13454 per kWh.

## The state and the current price

| Register | Description |
| --- | --- |
| 0x00 | Status. Bit 0: today's prices are there. Bit 1: tomorrow's prices are there. Bit 2: today's are final. Bit 3: tomorrow's are final. Bit 7: the last fetch failed. |
| 0x01 | Source: 0 = Nord Pool, 1 = ENTSO-E. |
| 0x02-0x03 | The currency, ISO 4217 numeric code, MSB first (752 = SEK, 978 = EUR). |
| 0x04 | Coding. Bits 7-6: the unit, 0 = per kWh, 1 = per MWh. Bits 2-0: the number of decimals. |
| 0x05 | The period length in minutes: 15 or 60. |
| 0x06 | Index (`index` in the configuration). |
| 0x07 | The nickname for Level I register access. |
| 0x08-0x0F | The price area, ASCII, zero padded, such as `SE3`. |
| 0x10-0x13 | **The current price.** |
| 0x14 | The number of the current period in today's prices, from 0. 0xFF when there is none. |
| 0x18-0x1B | Today's delivery day: year (MSB, LSB), month, day. 0 when there are no prices. |
| 0x1C | The number of today's price periods. |
| 0x20-0x23 | Tomorrow's delivery day: year (MSB, LSB), month, day. 0 until the prices are published. |
| 0x24 | The number of tomorrow's price periods. |
| 0x28-0x2B | Today's lowest price. |
| 0x2C-0x2F | Today's highest price. |
| 0x30-0x33 | Today's average price. |
| 0x34-0x37 | Tomorrow's lowest price. |
| 0x38-0x3B | Tomorrow's highest price. |
| 0x3C-0x3F | Tomorrow's average price. |
| 0x40-0x43 | The time of the last successful fetch, seconds since 1970-01-01 UTC, MSB first. |

## The prices of the day

| Register | Description |
| --- | --- |
| 0x1000 + 4 × n | Today's price of period n. |
| 0x1200 + 4 × n | Tomorrow's price of period n. |

Period 0 starts at midnight CET/CEST, the start of the delivery day. With quarter hours there are 96 periods, 0x1000-0x117F (92 or 100 on the days summer time starts and ends); with hourly prices 24, 0x1000-0x105F. Registers past the last period read 0x80000000.

All of today's quarter-hour prices are one Level II read of 384 registers from 0x1000.

## Standard registers

| Register | Description |
| --- | --- |
| 0xFFFFFF80 | Alarm status: 0. |
| 0xFFFFFF81-0xFFFFFF82 | VSCP specification version: 1.6. |
| 0xFFFFFF84-0xFFFFFF88 | User id, read and write. |
| 0xFFFFFF91 | Nickname. |
| 0xFFFFFF92-0xFFFFFF93 | Page select (Level I), read and write. |
| 0xFFFFFF94-0xFFFFFF96 | Driver version: major (year), minor (month), release. |
| 0xFFFFFFD0-0xFFFFFFDF | The driver's GUID. |
| 0xFFFFFFE0-0xFFFFFFFF | The MDF URL (`mdf-url`). |

The module description file (MDF), [mdf/vscpl2drv-nordpool.json](https://github.com/grodansparadis/vscpl2drv-nordpool/blob/main/mdf/vscpl2drv-nordpool.json), describes the registers and has every price as a remote variable.

## Level II

A read is CLASS2.PROTOCOL, Type=1 (READ_REGISTER), to the driver:

| Byte | Description |
| --- | --- |
| 0-15 | The driver's GUID. |
| 16-19 | The first register, MSB first. |
| 20-21 | The number of registers, MSB first, at most 508. |

The answer is CLASS2.PROTOCOL, Type=3 (READ_WRITE_RESPONSE): the register in bytes 0-3, then the values.

A write is CLASS2.PROTOCOL, Type=2 (WRITE_REGISTER): the GUID, the register in bytes 16-19, the values from byte 20. The answer is Type=3 with the values the registers have after the write.

## Level I

Level I tools reach the registers in pages of 128 registers: Level II register = page × 0x80 + offset, for offsets 0x00-0x7F. Offsets 0x80-0xFF are the standard registers on every page.

* Page 0: the state and the current price (0x00-0x43).
* Pages 0x20-0x23: today's prices (0x1000-0x11FF).
* Pages 0x24-0x27: tomorrow's prices (0x1200-0x13FF).

The driver answers:

* CLASS1.PROTOCOL, Type=9 (read register) and Type=11 (write register) with its nickname, on the page set in the page select registers;
* Type=37 (extended page read) and Type=38 (extended page write), which carry the page.

They can also come as CLASS2.LEVEL1.PROTOCOL, with the driver's GUID in bytes 0-15 and the Level I data after it. The answers are CLASS1.PROTOCOL.

[filename](./bottom-copyright.md ':include')
