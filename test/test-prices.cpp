// test-prices.cpp
//
// Unit tests of src/prices.cpp: market time, the Nord Pool and ENTSO-E
// parsers, hourly averages and the coding of CLASS1.ENERGY_STATUS events.
//
// This file is part of the VSCP (https://www.vscp.org)
//
// The MIT License (MIT)
//
// Copyright (C) 2000-2026 Ake Hedman and contributors,
// the VSCP project <info@vscp.org>
//

#include <algorithm>
#include <cmath>
#include <vector>
#include <cstdio>
#include <string>

#include "prices.h"

using namespace prices;

static int g_failures = 0;

#define CHECK(cond, msg)                                                                                               \
  do {                                                                                                                 \
    if (cond) {                                                                                                        \
      printf("  ok   %s\n", msg);                                                                                      \
    }                                                                                                                  \
    else {                                                                                                             \
      printf("  FAIL %s (line %d)\n", msg, __LINE__);                                                                  \
      g_failures++;                                                                                                    \
    }                                                                                                                  \
  } while (0)

static Date
date(int y, int m, int d)
{
  Date dt;
  dt.year  = y;
  dt.month = m;
  dt.day   = d;
  return dt;
}

static void
testTime(void)
{
  printf("Market time\n");
  CHECK(utcToEpoch(1970, 1, 1) == 0, "epoch 0");
  CHECK(utcToEpoch(2026, 12, 17, 12, 15) == 1797509700, "2026-12-17 12:15 UTC");
  CHECK(parseIsoUtc("2026-12-16T23:00:00Z") == utcToEpoch(2026, 12, 16, 23), "ISO with seconds");
  CHECK(parseIsoUtc("2026-12-16T23:00:00.000Z") == utcToEpoch(2026, 12, 16, 23), "ISO with milliseconds");
  CHECK(parseIsoUtc("2026-12-16T23:00Z") == utcToEpoch(2026, 12, 16, 23), "ISO without seconds (ENTSO-E)");
  CHECK(parseIsoUtc("2026-12-16T23:00:00") == -1, "ISO without Z refused");

  // DST 2026: 29 March 01:00 UTC to 25 October 01:00 UTC
  CHECK(marketOffset(utcToEpoch(2026, 3, 29, 0, 59, 59)) == 3600, "CET before the change in March");
  CHECK(marketOffset(utcToEpoch(2026, 3, 29, 1)) == 7200, "CEST after the change in March");
  CHECK(marketOffset(utcToEpoch(2026, 10, 25, 0, 59, 59)) == 7200, "CEST before the change in October");
  CHECK(marketOffset(utcToEpoch(2026, 10, 25, 1)) == 3600, "CET after the change in October");

  CHECK(marketDayStart(date(2026, 12, 17)) == utcToEpoch(2026, 12, 16, 23), "winter day starts 23:00 UTC");
  CHECK(marketDayStart(date(2026, 7, 1)) == utcToEpoch(2026, 6, 30, 22), "summer day starts 22:00 UTC");
  CHECK(marketDayStart(nextDay(date(2026, 3, 29))) - marketDayStart(date(2026, 3, 29)) == 23 * 3600,
        "29 March 2026 has 23 hours");
  CHECK(marketDayStart(nextDay(date(2026, 10, 25))) - marketDayStart(date(2026, 10, 25)) == 25 * 3600,
        "25 October 2026 has 25 hours");
  CHECK(marketDate(utcToEpoch(2026, 12, 16, 23, 30)) == date(2026, 12, 17), "23:30 UTC is the next market day");
  CHECK(marketDate(utcToEpoch(2026, 12, 16, 22, 59)) == date(2026, 12, 16), "22:59 UTC is still the market day");
  CHECK(marketMinuteOfDay(utcToEpoch(2026, 12, 17, 12)) == 13 * 60, "12:00 UTC is 13:00 CET");
  CHECK(nextDay(date(2026, 12, 31)) == date(2027, 1, 1), "next day after new year's eve");
  CHECK(nextDay(date(2028, 2, 28)) == date(2028, 2, 29), "leap day");
}

static const char *NORDPOOL = R"({
  "deliveryDateCET": "2026-12-17", "version": 3, "market": "DayAhead",
  "deliveryAreas": ["SE3"], "currency": "SEK",
  "multiAreaEntries": [
    { "deliveryStart": "2026-12-16T23:00:00Z", "deliveryEnd": "2026-12-16T23:15:00Z", "entryPerArea": { "SE3": 1134.54 } },
    { "deliveryStart": "2026-12-16T23:30:00Z", "deliveryEnd": "2026-12-16T23:45:00Z", "entryPerArea": { "SE3": -5.5 } },
    { "deliveryStart": "2026-12-16T23:15:00Z", "deliveryEnd": "2026-12-16T23:30:00Z", "entryPerArea": { "SE3": 1000.0 } },
    { "deliveryStart": "2026-12-16T23:45:00Z", "deliveryEnd": "2026-12-17T00:00:00Z", "entryPerArea": { "SE4": 1.0 } }
  ],
  "areaStates": [ { "state": "Final", "areas": [ "SE3" ] } ]
})";

static void
testNordPool(void)
{
  printf("Nord Pool\n");
  Day day;
  std::string err;
  CHECK(parseNordPool(NORDPOOL, "SE3", day, err), "parse");
  CHECK(day.bValid && day.bFinal, "valid and final");
  CHECK(day.date == date(2026, 12, 17), "delivery date");
  CHECK(day.currency == "SEK", "currency");
  CHECK(day.periods.size() == 3, "three periods of SE3");
  CHECK(day.periods[0].start == utcToEpoch(2026, 12, 16, 23) && day.periods[0].length == 900, "first period");
  CHECK(day.periods[1].price == 1000.0 && day.periods[2].price == -5.5, "sorted by time");
  CHECK(day.at(utcToEpoch(2026, 12, 16, 23, 20))->price == 1000.0, "period at a time");
  CHECK(day.at(utcToEpoch(2026, 12, 16, 22, 59)) == nullptr, "no period before the day");

  Day other;
  other.date = date(2026, 12, 18);
  CHECK(!parseNordPool(NORDPOOL, "SE3", other, err), "answer for another day refused");
  Day none;
  CHECK(!parseNordPool(NORDPOOL, "NO1", none, err), "area not in the answer");
  CHECK(!parseNordPool("{]", "SE3", none, err), "not JSON");
}

static const char *ENTSOE = R"(<?xml version="1.0" encoding="UTF-8"?>
<Publication_MarketDocument xmlns="urn:iec62325.351:tc57wg16:451-3:publicationdocument:7:3">
  <TimeSeries>
    <classificationSequence_AttributeInstanceComponent.position>2</classificationSequence_AttributeInstanceComponent.position>
    <currency_Unit.name>EUR</currency_Unit.name>
    <Period>
      <timeInterval><start>2026-12-16T23:00Z</start><end>2026-12-17T23:00Z</end></timeInterval>
      <resolution>PT60M</resolution>
      <Point><position>1</position><price.amount>9999</price.amount></Point>
    </Period>
  </TimeSeries>
  <TimeSeries>
    <classificationSequence_AttributeInstanceComponent.position>1</classificationSequence_AttributeInstanceComponent.position>
    <currency_Unit.name>EUR</currency_Unit.name>
    <curveType>A03</curveType>
    <Period>
      <timeInterval><start>2026-12-16T23:00Z</start><end>2026-12-17T23:00Z</end></timeInterval>
      <resolution>PT15M</resolution>
      <Point><position>1</position><price.amount>99.47</price.amount></Point>
      <Point><position>2</position><price.amount>101.5</price.amount></Point>
      <Point><position>5</position><price.amount>-3.01</price.amount></Point>
      <Point><position>96</position><price.amount>80</price.amount></Point>
    </Period>
  </TimeSeries>
</Publication_MarketDocument>)";

static void
testEntsoe(void)
{
  printf("ENTSO-E\n");
  Day day;
  day.date = date(2026, 12, 17);
  std::string err;
  CHECK(parseEntsoe(ENTSOE, day, err), "parse");
  CHECK(day.periods.size() == 96, "96 quarter hours");
  CHECK(day.currency == "EUR", "currency");
  CHECK(day.periods[0].price == 99.47, "position 1");
  CHECK(day.periods[2].price == 101.5 && day.periods[3].price == 101.5, "left out positions 3-4 repeat 2 (A03)");
  CHECK(day.periods[4].price == -3.01 && day.periods[94].price == -3.01, "negative price, repeated to 95");
  CHECK(day.periods[95].price == 80, "position 96");
  CHECK(day.periods[95].start == utcToEpoch(2026, 12, 17, 22, 45), "last start");

  const char *ack = R"(<?xml version="1.0" encoding="UTF-8"?>
<Acknowledgement_MarketDocument xmlns="urn:iec62325.351:tc57wg16:451-1:acknowledgementdocument:7:0">
  <Reason><code>999</code><text>No matching data found</text></Reason>
</Acknowledgement_MarketDocument>)";
  Day none;
  none.date = date(2026, 12, 18);
  CHECK(!parseEntsoe(ack, none, err) && err == "No matching data found", "acknowledgement gives the reason");
  CHECK(!parseEntsoe("<a><b></a>", none, err), "not XML");

  CHECK(entsoeArea("SE3") == "10Y1001A1001A46L", "area SE3");
  CHECK(entsoeArea("10YFI-1--------U") == "10YFI-1--------U", "EIC code as it is");
  CHECK(entsoeArea("XX").empty(), "unknown area");
}

static void
testHourly(void)
{
  printf("Hourly\n");
  Day day;
  day.date = date(2026, 12, 17);
  std::string err;
  parseEntsoe(ENTSOE, day, err);
  toHourly(day);
  CHECK(day.periods.size() == 24, "24 hours");
  CHECK(std::fabs(day.periods[0].price - (99.47 + 101.5 * 3) / 4) < 1e-9, "first hour is the mean");
  CHECK(day.periods[0].length == 3600 && day.periods[1].start == utcToEpoch(2026, 12, 17), "hour boundaries");
}

static void
testCoding(void)
{
  printf("Coding\n");
  CHECK(currencyCode("SEK") == 752 && currencyCode("EUR") == 978 && currencyCode("XYZ") == 0, "ISO 4217 codes");

  Coding c; // kWh, 5 decimals
  // The example of CLASS1.ENERGY_STATUS, Type=1: 1.13454 SEK/kWh, 12:15-12:30 UTC
  std::vector<uint8_t> d = priceEventData(0, 1134.54, c, 752, utcToEpoch(2026, 12, 17, 12, 15), 900);
  const uint8_t expect[8] = { 0x00, 0x05, 0x01, 0xBB, 0x2E, 0x02, 0xF0, 0x31 };
  CHECK(d.size() == 8 && std::equal(d.begin(), d.end(), expect), "the example in the specification");

  d = priceEventData(3, -5.5, c, 978, utcToEpoch(2026, 12, 17, 23), 3600);
  // -0.0055 * 1e5 = -550 = 0xFFFDDA
  CHECK(d[0] == 3 && d[2] == 0xFF && d[3] == 0xFD && d[4] == 0xDA, "negative price");
  CHECK(d[7] == (0x80 | 23), "hourly period 23");

  // 120 EUR/kWh does not fit with 5 decimals: 4 decimals are used
  d = priceEventData(0, 120000, c, 978, 0, 900);
  CHECK((d[1] & 7) == 4, "fewer decimals when the price does not fit");
  CHECK(((d[2] << 16) | (d[3] << 8) | d[4]) == 1200000, "value with 4 decimals");

  Coding m;
  m.bPerKWh  = false;
  m.decimals = 2;
  d          = priceEventData(0, 1134.54, m, 752, 0, 900);
  CHECK(d[1] == 0x42 && ((d[2] << 16) | (d[3] << 8) | d[4]) == 113454, "per MWh, 2 decimals");

  Coding vat; // 25 % VAT and 0.5 per kWh
  vat.factor = 1.25;
  vat.offset = 0.5;
  CHECK(std::fabs(codedPrice(1000, vat) - 1.75) < 1e-12, "factor and offset");
  CHECK(scaledPrice(1000, vat) == 175000, "scaled register value");

  Day day;
  day.date = date(2026, 12, 18);
  day.periods.resize(96);
  day.periods[0].length = 900;
  d                     = publishedEventData(1, day);
  const uint8_t pub[7]  = { 1, 0x07, 0xEA, 12, 18, 96, 0x00 };
  CHECK(d.size() == 7 && std::equal(d.begin(), d.end(), pub), "prices published");
}

int
main(void)
{
  testTime();
  testNordPool();
  testEntsoe();
  testHourly();
  testCoding();
  printf("%s: %d failure(s)\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
