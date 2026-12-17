// prices.h
//
// Day-ahead prices: market time (CET/CEST), the Nord Pool and ENTSO-E
// parsers and the coding of prices in CLASS1.ENERGY_STATUS events and
// registers. Nothing here does any I/O, so it can be tested on its own.
//
// This file is part of the VSCP (https://www.vscp.org)
//
// The MIT License (MIT)
//
// Copyright (C) 2000-2026 Ake Hedman and contributors,
// the VSCP project <info@vscp.org>
//

#ifndef VSCPL2DRV_NORDPOOL_PRICES_H
#define VSCPL2DRV_NORDPOOL_PRICES_H

#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

namespace prices {

/// A calendar date
struct Date {
  int year  = 0;
  int month = 0;
  int day   = 0;

  bool isSet(void) const { return year > 0; }
  bool operator==(const Date &o) const { return year == o.year && month == o.month && day == o.day; }
  bool operator!=(const Date &o) const { return !(*this == o); }
  /// "YYYY-MM-DD"
  std::string str(void) const;
};

/// The price of one period
struct Period {
  int64_t start = 0; // Start, seconds since 1970 UTC
  int length    = 0; // Length in seconds (900 or 3600)
  double price  = 0; // Currency per MWh, as the market gives it
};

/// The prices of one delivery day
struct Day {
  Date date;                   // The delivery day (CET/CEST)
  bool bValid = false;         // Prices are there
  bool bFinal = false;         // The market says they are final
  std::string currency;        // "SEK", "EUR", ...
  std::vector<Period> periods; // In time order
  int64_t fetched = 0;         // When they were fetched (seconds since 1970 UTC)

  void clear(void) { *this = Day(); }
  /// The period that holds the time t, or nullptr
  const Period *at(int64_t t) const;
};

// ---------------------------------------------------------------------------
// Time. The day-ahead markets (Nord Pool, ENTSO-E) use Central European
// Time: CET (UTC+1), and CEST (UTC+2) from 01:00 UTC on the last Sunday of
// March to 01:00 UTC on the last Sunday of October.
// ---------------------------------------------------------------------------

/// Seconds since 1970 UTC of a UTC date and time (like timegm)
int64_t utcToEpoch(int year, int month, int day, int hour = 0, int minute = 0, int second = 0);

/// The UTC date and time of t
void epochToUtc(int64_t t, int &year, int &month, int &day, int &hour, int &minute, int &second);

/// Market time offset from UTC at t, in seconds (3600 or 7200)
int marketOffset(int64_t t);

/// The market date (CET/CEST) at t
Date marketDate(int64_t t);

/// Minutes since midnight, market time, at t
int marketMinuteOfDay(int64_t t);

/// The UTC time when a market day starts (00:00 CET/CEST)
int64_t marketDayStart(const Date &d);

/// The day after d
Date nextDay(const Date &d);

/// Read "YYYY-MM-DDTHH:MM:SS[.fff]Z" or "YYYY-MM-DDTHH:MMZ" (UTC). Returns -1 when not valid
int64_t parseIsoUtc(const std::string &s);

// ---------------------------------------------------------------------------
// Sources
// ---------------------------------------------------------------------------

/*!
    Read a Nord Pool data portal answer (api/DayAheadPrices).
    @param body The JSON
    @param area The delivery area ("SE3", "FI", ...)
    @param day Gets the prices
    @param err Gets an explanation when the answer can not be used
    @return true when the prices of the area were read
*/
bool parseNordPool(const std::string &body, const std::string &area, Day &day, std::string &err);

/*!
    Read an ENTSO-E Transparency Platform answer (document type A44,
    day-ahead prices), an XML Publication_MarketDocument. Positions that
    are left out (curve type A03) get the price of the position before.
    Only the periods of the market day day.date are kept.
    @param body The XML
    @param day Gets the prices; day.date must be set
    @param err Gets the reason when the answer has no prices
    @return true when prices were read
*/
bool parseEntsoe(const std::string &body, Day &day, std::string &err);

/// The ENTSO-E area code (EIC) of an area name ("SE3", "DE-LU", ...), or the
/// name itself if it already is a code. Empty if not known.
std::string entsoeArea(const std::string &area);

/// Average the periods of a day to 60 minutes (the hourly price is the mean
/// of its quarter hours, as the markets compute it). Hourly days stay.
void toHourly(Day &day);

// ---------------------------------------------------------------------------
// Coding
// ---------------------------------------------------------------------------

/// The numeric ISO 4217 code of a currency ("SEK" -> 752), 0 if not known
int currencyCode(const std::string &currency);

/// How prices are given in events and registers
struct Coding {
  bool bPerKWh   = true; // Per kWh, else per MWh
  int decimals   = 5;    // 0-7
  double factor  = 1;    // price * factor + offset, after the unit
  double offset  = 0;
};

/// The price in the coded unit, with factor and offset
double codedPrice(double perMWh, const Coding &c);

/// The price as an integer with c.decimals decimals (registers, 32-bit)
int32_t scaledPrice(double perMWh, const Coding &c);

/*!
    The 8 data bytes of CLASS1.ENERGY_STATUS, Type=1 (Energy price).
    When the price does not fit in 24 bits with the configured decimals,
    fewer decimals are used.
    @param index Data byte 0
    @param perMWh The market price
    @param currency The numeric ISO 4217 code
    @param start Start of the period (seconds since 1970 UTC)
    @param length Length of the period in seconds (900 or 3600)
*/
std::vector<uint8_t> priceEventData(uint8_t index,
                                    double perMWh,
                                    const Coding &c,
                                    int currency,
                                    int64_t start,
                                    int length);

/// The 7 data bytes of CLASS1.ENERGY_STATUS, Type=2 (Energy prices published)
std::vector<uint8_t> publishedEventData(uint8_t index, const Day &day);

} // namespace prices

#endif
