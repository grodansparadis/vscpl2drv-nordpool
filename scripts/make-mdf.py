#!/usr/bin/env python3
"""Writes mdf/vscpl2drv-nordpool.json, the module description of the driver.

Run from the repository root after a change of the register map
(src/nordpoolobj.cpp) or the events: python3 scripts/make-mdf.py
"""

import json
import re

version = {}
for line in open("src/version.h"):
    m = re.match(r"#define (MAJOR|MINOR|RELEASE)_VERSION (\d+)", line)
    if m:
        version[m.group(1)] = m.group(2)
VERSION = "%s.%s.%s" % (version["MAJOR"], version["MINOR"], version["RELEASE"])
DOCS = "https://grodansparadis.github.io/vscpl2drv-nordpool"
INFO = [{"en": DOCS + "/#/registers"}]
PRICE = ("A price is a 32-bit signed integer, MSB first, with the decimals of register 0x04 in the currency of "
         "registers 0x02-0x03 per the unit of register 0x04; 0x80000000 means no price.")


def en(text):
    return [{"en": text}]


def reg(name, offset, desc, access="r", span=1, default="0"):
    return {"name": name, "page": 0, "offset": offset, "span": span, "width": 8, "access": access,
            "type": "std", "default": default, "min": 0, "max": 255, "fgcolor": "0x0",
            "bgcolor": "0xF0F0F0" if access == "r" else "0x0", "description": en(desc), "infourl": INFO}


def var(name, typ, offset, desc):
    return {"name": name, "type": typ, "default": "0", "page": 0, "offset": offset, "access": "r",
            "fgcolor": "0x0", "bgcolor": "0xF0F0F0", "description": en(desc), "infourl": INFO}


registers = [
    reg("Status", 0x00, "Bit 0: today's prices are there. Bit 1: tomorrow's prices are there. Bit 2: today's are "
        "final. Bit 3: tomorrow's are final. Bit 7: the last fetch failed."),
    reg("Source", 0x01, "0 = Nord Pool, 1 = ENTSO-E."),
    reg("Currency MSB", 0x02, "Currency of the prices, ISO 4217 numeric code, MSB (752 = SEK, 978 = EUR)."),
    reg("Currency LSB", 0x03, "Currency of the prices, ISO 4217 numeric code, LSB."),
    reg("Coding", 0x04, "Bits 7-6: unit (0 = kWh, 1 = MWh). Bits 2-0: number of decimals of the prices."),
    reg("Period length", 0x05, "Length of a price period in minutes: 15 or 60."),
    reg("Index", 0x06, "Data byte 0 of the events (configuration 'index')."),
    reg("Nickname", 0x07, "Nickname for Level I register access (configuration 'nickname')."),
]
for i in range(8):
    registers.append(reg("Area %d" % i, 0x08 + i, "Price area, ASCII, zero padded, byte %d (e.g. SE3)." % i))
registers += [
    reg("Current period", 0x14, "Number of the current period in today's prices, from 0 (0xFF when there is none)."),
    reg("Today year MSB", 0x18, "Delivery day of today's prices: year, MSB."),
    reg("Today year LSB", 0x19, "Delivery day of today's prices: year, LSB."),
    reg("Today month", 0x1A, "Delivery day of today's prices: month (1-12)."),
    reg("Today day", 0x1B, "Delivery day of today's prices: day (1-31)."),
    reg("Today periods", 0x1C, "Number of today's price periods (92, 96 or 100 quarter hours; 23, 24 or 25 hours)."),
    reg("Tomorrow year MSB", 0x20, "Delivery day of tomorrow's prices: year, MSB."),
    reg("Tomorrow year LSB", 0x21, "Delivery day of tomorrow's prices: year, LSB."),
    reg("Tomorrow month", 0x22, "Delivery day of tomorrow's prices: month (1-12)."),
    reg("Tomorrow day", 0x23, "Delivery day of tomorrow's prices: day (1-31)."),
    reg("Tomorrow periods", 0x24, "Number of tomorrow's price periods (0 before they are published)."),
]

remotevars = [
    var("Current price", "int32_t", 0x10, "The price of the current period. " + PRICE),
    var("Today lowest", "int32_t", 0x28, "Lowest price today. " + PRICE),
    var("Today highest", "int32_t", 0x2C, "Highest price today. " + PRICE),
    var("Today average", "int32_t", 0x30, "Average price today. " + PRICE),
    var("Tomorrow lowest", "int32_t", 0x34, "Lowest price tomorrow. " + PRICE),
    var("Tomorrow highest", "int32_t", 0x38, "Highest price tomorrow. " + PRICE),
    var("Tomorrow average", "int32_t", 0x3C, "Average price tomorrow. " + PRICE),
    var("Last fetch", "uint32_t", 0x40, "Time of the last successful fetch, seconds since 1970-01-01 UTC."),
]
for day, base in (("Today", 0x1000), ("Tomorrow", 0x1200)):
    for n in range(100):
        remotevars.append(var("%s price %d" % (day, n), "int32_t", base + 4 * n,
                              "%s's price of period %d (from midnight CET/CEST). %s" % (day, n, PRICE)))

events = [
    {"name": "Energy price", "class": 108, "type": 1, "priority": 3, "dir": "out",
     "description": en("CLASS1.ENERGY_STATUS, Type=1. Sent when a price period starts, and when the driver starts."),
     "data": [
         {"name": "index", "offset": 0, "description": en("Index (configuration 'index').")},
         {"name": "coding", "offset": 1, "description": en("Bits 7-6: unit (0 = kWh, 1 = MWh). Bits 2-0: decimals.")},
         {"name": "price", "offset": 2, "description": en("Price, 24-bit signed integer, MSB first (bytes 2-4).")},
         {"name": "currency", "offset": 5, "description": en("ISO 4217 numeric currency code, MSB first (bytes 5-6).")},
         {"name": "period", "offset": 7, "description": en(
             "Bit 7: period length (0 = 15 minutes, 1 = 60 minutes). Bits 6-0: number of the period in the UTC day.")},
     ]},
    {"name": "Energy prices published", "class": 108, "type": 2, "priority": 3, "dir": "out",
     "description": en("CLASS1.ENERGY_STATUS, Type=2. Sent when the prices of a delivery day have been fetched."),
     "data": [
         {"name": "index", "offset": 0, "description": en("Index (configuration 'index').")},
         {"name": "year", "offset": 1, "description": en("Delivery day: year, MSB first (bytes 1-2).")},
         {"name": "month", "offset": 3, "description": en("Delivery day: month (1-12).")},
         {"name": "day", "offset": 4, "description": en("Delivery day: day (1-31).")},
         {"name": "periods", "offset": 5, "description": en("Number of price periods of the day.")},
         {"name": "length", "offset": 6, "description": en("Bit 7: period length (0 = 15 minutes, 1 = 60 minutes).")},
     ]},
    {"name": "Read/write response", "class": 1024, "type": 3, "priority": 3, "dir": "out",
     "description": en("CLASS2.PROTOCOL, Type=3. Answer to a Level II register read or write."), "data": []},
    {"name": "Read register", "class": 1024, "type": 1, "priority": 3, "dir": "in",
     "description": en("CLASS2.PROTOCOL, Type=1. Reads up to 508 registers."), "data": []},
    {"name": "Write register", "class": 1024, "type": 2, "priority": 3, "dir": "in",
     "description": en("CLASS2.PROTOCOL, Type=2. Writes registers (only the user id and page select can be written)."),
     "data": []},
]

mdf = {"module": {
    "name": "vscpl2drv-nordpool",
    "copyright": "(C) Ake Hedman, the VSCP project 2026",
    "level": 2,
    "model": "A",
    "version": VERSION,
    "changed": "2026-12-17",
    "buffersize": 512,
    "description": en("VSCP Level II driver that fetches day-ahead electricity prices from Nord Pool or ENTSO-E, "
                      "sends the price when each price period starts (CLASS1.ENERGY_STATUS) and keeps today's and "
                      "tomorrow's prices in registers."),
    "infourl": en(DOCS),
    "manufacturer": {
        "name": "the VSCP project",
        "address": {"street": "Brattbergavägen 17", "city": "Los", "town": "", "region": "", "postcode": "82770",
                    "state": "", "country": "Sweden"},
        "telephone": [],
        "email": [{"address": "info@vscp.org", "description": en("General email")}],
        "web": [{"address": "https://www.vscp.org", "description": en("VSCP")}],
    },
    "boot": {"algorithm": 0, "blocksize": 0, "blockcount": 0},
    "files": [{"picture": []}, {"video": []}, {"manual": [
        {"name": "Manual", "path": DOCS, "format": "html", "language": "en", "date": "2026-12-17",
         "description": en("Documentation")},
        {"name": "Manual (PDF)",
         "path": "https://github.com/grodansparadis/vscpl2drv-nordpool/releases/download/docs-latest/vscpl2drv-nordpool.pdf",
         "format": "pdf", "language": "en", "date": "2026-12-17", "description": en("The whole manual as a PDF")}]}],
    "registers": registers,
    "remotevars": remotevars,
    "dmatrix": {"level": 2, "start-page": 0, "start-offset": 0, "rowcount": 0, "rowsize": 0, "action": []},
    "events": events,
    "alarm": [],
}}

with open("mdf/vscpl2drv-nordpool.json", "w", encoding="utf-8") as f:
    json.dump(mdf, f, indent=2, ensure_ascii=False)
    f.write("\n")
print("mdf/vscpl2drv-nordpool.json: %d registers, %d remote variables" % (len(registers), len(remotevars)))
