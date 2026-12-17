// prices.cpp
//
// Day-ahead prices: market time, the Nord Pool and ENTSO-E parsers and the
// coding of prices in events and registers.
//
// This file is part of the VSCP (https://www.vscp.org)
//
// The MIT License (MIT)
//
// Copyright (C) 2000-2026 Ake Hedman and contributors,
// the VSCP project <info@vscp.org>
//

#ifdef WIN32
#include <pch.h>
#endif

#include "prices.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

#include <expat.h>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

namespace prices {

std::string
Date::str(void) const
{
  char buf[16];
  snprintf(buf, sizeof(buf), "%04d-%02d-%02d", year, month, day);
  return buf;
}

const Period *
Day::at(int64_t t) const
{
  for (const auto &p : periods) {
    if ((t >= p.start) && (t < p.start + p.length)) {
      return &p;
    }
  }
  return nullptr;
}

///////////////////////////////////////////////////////////////////////////////
// Time
//

// Days since 1970-01-01 of a civil date (Howard Hinnant's algorithm)
static int64_t
daysFromCivil(int y, int m, int d)
{
  y -= (m <= 2) ? 1 : 0;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

static void
civilFromDays(int64_t z, int &y, int &m, int &d)
{
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp  = (5 * doy + 2) / 153;
  d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
  m = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
  y = static_cast<int>(yoe + era * 400 + (m <= 2 ? 1 : 0));
}

int64_t
utcToEpoch(int year, int month, int day, int hour, int minute, int second)
{
  return daysFromCivil(year, month, day) * 86400 + hour * 3600 + minute * 60 + second;
}

void
epochToUtc(int64_t t, int &year, int &month, int &day, int &hour, int &minute, int &second)
{
  int64_t days = t / 86400;
  int64_t rest = t % 86400;
  if (rest < 0) {
    rest += 86400;
    days--;
  }
  civilFromDays(days, year, month, day);
  hour   = static_cast<int>(rest / 3600);
  minute = static_cast<int>((rest % 3600) / 60);
  second = static_cast<int>(rest % 60);
}

// The last Sunday of a month, 01:00 UTC
static int64_t
lastSunday0100(int year, int month)
{
  const int64_t firstOfNext = (month == 12) ? daysFromCivil(year + 1, 1, 1) : daysFromCivil(year, month + 1, 1);
  int64_t last              = firstOfNext - 1;
  // 1970-01-01 was a Thursday (weekday 4, Sunday = 0)
  const int64_t weekday = ((last % 7) + 7 + 4) % 7;
  last -= weekday;
  return last * 86400 + 3600;
}

int
marketOffset(int64_t t)
{
  int y, m, d, hh, mm, ss;
  epochToUtc(t, y, m, d, hh, mm, ss);
  return ((t >= lastSunday0100(y, 3)) && (t < lastSunday0100(y, 10))) ? 7200 : 3600;
}

Date
marketDate(int64_t t)
{
  Date date;
  int hh, mm, ss;
  epochToUtc(t + marketOffset(t), date.year, date.month, date.day, hh, mm, ss);
  return date;
}

int
marketMinuteOfDay(int64_t t)
{
  int y, m, d, hh, mm, ss;
  epochToUtc(t + marketOffset(t), y, m, d, hh, mm, ss);
  return hh * 60 + mm;
}

int64_t
marketDayStart(const Date &d)
{
  const int64_t midnight = utcToEpoch(d.year, d.month, d.day);
  // Midnight is never in a change of offset (they happen at 01:00 UTC)
  if (7200 == marketOffset(midnight - 7200)) {
    return midnight - 7200;
  }
  return midnight - 3600;
}

Date
nextDay(const Date &d)
{
  Date n;
  civilFromDays(daysFromCivil(d.year, d.month, d.day) + 1, n.year, n.month, n.day);
  return n;
}

int64_t
parseIsoUtc(const std::string &s)
{
  int y = 0, mo = 0, d = 0, h = 0, mi = 0, sec = 0;
  char z1 = 0;
  // 2026-12-16T23:00:00Z, 2026-12-16T23:00:00.000Z, 2026-12-16T23:00Z
  if (sscanf(s.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &sec) == 6) {
    if (s.find('Z') == std::string::npos && s.find("+00:00") == std::string::npos) {
      return -1;
    }
  }
  else if (sscanf(s.c_str(), "%d-%d-%dT%d:%d%c", &y, &mo, &d, &h, &mi, &z1) == 6 && z1 == 'Z') {
    sec = 0;
  }
  else {
    return -1;
  }
  if (y < 1970 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || sec > 60) {
    return -1;
  }
  return utcToEpoch(y, mo, d, h, mi, sec);
}

///////////////////////////////////////////////////////////////////////////////
// Nord Pool
//
// GET https://dataportal-api.nordpoolgroup.com/api/DayAheadPrices
//       ?date=2026-12-17&market=DayAhead&deliveryArea=SE3&currency=SEK
//
// { "deliveryDateCET": "2026-12-17", "currency": "SEK",
//   "multiAreaEntries": [ { "deliveryStart": "2026-12-16T23:00:00Z",
//                           "deliveryEnd": "2026-12-16T23:15:00Z",
//                           "entryPerArea": { "SE3": 1134.54 } }, ... ],
//   "areaStates": [ { "state": "Final", "areas": [ "SE3" ] } ], ... }
//
// Prices are in the currency per MWh. Before the prices of a day are
// published the answer is 204 (no content).
//

bool
parseNordPool(const std::string &body, const std::string &area, Day &day, std::string &err)
{
  day.periods.clear();
  day.bValid = false;
  day.bFinal = false;

  json j;
  try {
    j = json::parse(body);
  }
  catch (const std::exception &ex) {
    err = std::string("not valid JSON: ") + ex.what();
    return false;
  }

  if (!j.is_object() || !j.contains("multiAreaEntries") || !j["multiAreaEntries"].is_array()) {
    err = "no multiAreaEntries in the answer";
    return false;
  }

  if (j.contains("deliveryDateCET") && j["deliveryDateCET"].is_string()) {
    Date d;
    if (sscanf(j["deliveryDateCET"].get<std::string>().c_str(), "%d-%d-%d", &d.year, &d.month, &d.day) == 3) {
      if (day.date.isSet() && (d != day.date)) {
        err = "the answer is for " + d.str() + ", not " + day.date.str();
        return false;
      }
      day.date = d;
    }
  }

  if (j.contains("currency") && j["currency"].is_string()) {
    day.currency = j["currency"].get<std::string>();
  }

  for (const auto &e : j["multiAreaEntries"]) {
    if (!e.is_object() || !e.contains("entryPerArea") || !e["entryPerArea"].is_object()) {
      continue;
    }
    const json &per = e["entryPerArea"];
    if (!per.contains(area) || !per[area].is_number()) {
      continue;
    }
    const int64_t start = parseIsoUtc(e.value("deliveryStart", std::string()));
    const int64_t end   = parseIsoUtc(e.value("deliveryEnd", std::string()));
    if (start < 0 || end <= start) {
      continue;
    }
    Period p;
    p.start  = start;
    p.length = static_cast<int>(end - start);
    p.price  = per[area].get<double>();
    day.periods.push_back(p);
  }

  if (day.periods.empty()) {
    err = "no prices for area " + area + " in the answer";
    return false;
  }

  std::sort(day.periods.begin(), day.periods.end(), [](const Period &a, const Period &b) { return a.start < b.start; });

  if (j.contains("areaStates") && j["areaStates"].is_array()) {
    for (const auto &s : j["areaStates"]) {
      if (!s.is_object() || !s.contains("areas") || !s["areas"].is_array()) {
        continue;
      }
      for (const auto &a : s["areas"]) {
        if (a.is_string() && a.get<std::string>() == area) {
          day.bFinal = (s.value("state", std::string()) == "Final");
        }
      }
    }
  }

  day.bValid = true;
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// ENTSO-E
//
// GET https://web-api.tp.entsoe.eu/api?securityToken=...&documentType=A44
//       &in_Domain=10Y1001A1001A46L&out_Domain=10Y1001A1001A46L
//       &periodStart=202612162300&periodEnd=202612172300
//
// <Publication_MarketDocument>
//   <TimeSeries>
//     <currency_Unit.name>EUR</currency_Unit.name>
//     <Period>
//       <timeInterval><start>2026-12-16T23:00Z</start><end>2026-12-17T23:00Z</end></timeInterval>
//       <resolution>PT15M</resolution>
//       <Point><position>1</position><price.amount>99.47</price.amount></Point>
//       ...
//
// Without data the answer is an Acknowledgement_MarketDocument with a
// Reason/text.
//

namespace {

struct EntsoePeriod {
  int64_t start = -1;
  int64_t end   = -1;
  int resolution = 0; // Seconds
  std::map<int, double> points;
};

struct EntsoeSeries {
  int sequence = 0; // classificationSequence_AttributeInstanceComponent.position, 0 if not there
  std::string currency;
  std::vector<EntsoePeriod> periods;
};

struct EntsoeParser {
  std::vector<std::string> stack;
  std::string text;
  std::vector<EntsoeSeries> series;
  bool bAck = false;
  std::string reason;
  // Current point
  int position = 0;
  double amount = 0;
  bool bAmount  = false;
};

const char *
localName(const char *name)
{
  // Names may come with a namespace prefix
  const char *p = strrchr(name, ':');
  return p ? p + 1 : name;
}

void XMLCALL
startElement(void *pdata, const char *name, const char ** /*attrs*/)
{
  EntsoeParser *p = static_cast<EntsoeParser *>(pdata);
  const std::string n = localName(name);
  p->stack.push_back(n);
  p->text.clear();

  if (n == "Acknowledgement_MarketDocument") {
    p->bAck = true;
  }
  else if (n == "TimeSeries") {
    p->series.emplace_back();
  }
  else if (n == "Period" && !p->series.empty()) {
    p->series.back().periods.emplace_back();
  }
  else if (n == "Point") {
    p->position = 0;
    p->amount   = 0;
    p->bAmount  = false;
  }
}

void XMLCALL
endElement(void *pdata, const char * /*name*/)
{
  EntsoeParser *p = static_cast<EntsoeParser *>(pdata);
  if (p->stack.empty()) {
    return;
  }
  const std::string n      = p->stack.back();
  const std::string parent = (p->stack.size() >= 2) ? p->stack[p->stack.size() - 2] : std::string();
  std::string t            = p->text;
  // Trim
  t.erase(0, t.find_first_not_of(" \t\r\n"));
  t.erase(t.find_last_not_of(" \t\r\n") + 1);

  EntsoeSeries *ps  = p->series.empty() ? nullptr : &p->series.back();
  EntsoePeriod *pp  = (ps && !ps->periods.empty()) ? &ps->periods.back() : nullptr;

  if (n == "text" && parent == "Reason") {
    p->reason += (p->reason.empty() ? "" : "; ") + t;
  }
  else if (ps && n == "currency_Unit.name") {
    ps->currency = t;
  }
  else if (ps && n == "classificationSequence_AttributeInstanceComponent.position") {
    ps->sequence = atoi(t.c_str());
  }
  else if (pp && n == "start" && parent == "timeInterval") {
    pp->start = parseIsoUtc(t);
  }
  else if (pp && n == "end" && parent == "timeInterval") {
    pp->end = parseIsoUtc(t);
  }
  else if (pp && n == "resolution") {
    // PT15M, PT30M, PT60M, PT1H
    int v = 0;
    if (sscanf(t.c_str(), "PT%dM", &v) == 1) {
      pp->resolution = v * 60;
    }
    else if (sscanf(t.c_str(), "PT%dH", &v) == 1) {
      pp->resolution = v * 3600;
    }
  }
  else if (n == "position" && parent == "Point") {
    p->position = atoi(t.c_str());
  }
  else if (n == "price.amount" && parent == "Point") {
    char *pend = nullptr;
    p->amount  = strtod(t.c_str(), &pend);
    p->bAmount = (pend != t.c_str());
  }
  else if (pp && n == "Point") {
    if (p->position > 0 && p->bAmount) {
      pp->points[p->position] = p->amount;
    }
  }

  p->stack.pop_back();
  p->text.clear();
}

void XMLCALL
characterData(void *pdata, const char *s, int len)
{
  static_cast<EntsoeParser *>(pdata)->text.append(s, static_cast<size_t>(len));
}

} // namespace

bool
parseEntsoe(const std::string &body, Day &day, std::string &err)
{
  day.periods.clear();
  day.bValid = false;
  day.bFinal = false;

  if (!day.date.isSet()) {
    err = "no delivery date given";
    return false;
  }

  EntsoeParser parser;
  XML_Parser xp = XML_ParserCreate("UTF-8");
  if (nullptr == xp) {
    err = "out of memory";
    return false;
  }
  XML_SetUserData(xp, &parser);
  XML_SetElementHandler(xp, startElement, endElement);
  XML_SetCharacterDataHandler(xp, characterData);
  const bool bOk = (XML_STATUS_OK == XML_Parse(xp, body.c_str(), static_cast<int>(body.length()), 1));
  if (!bOk) {
    err = std::string("not valid XML: ") + XML_ErrorString(XML_GetErrorCode(xp));
  }
  XML_ParserFree(xp);
  if (!bOk) {
    return false;
  }

  if (parser.bAck) {
    err = parser.reason.empty() ? std::string("no data") : parser.reason;
    return false;
  }

  // When there are several series for the same prices (different
  // classification sequences), the first sequence is the one to use
  int bestSequence = 0;
  for (const auto &s : parser.series) {
    if (s.sequence > 0 && (bestSequence == 0 || s.sequence < bestSequence)) {
      bestSequence = s.sequence;
    }
  }

  const int64_t dayStart = marketDayStart(day.date);
  const int64_t dayEnd   = marketDayStart(nextDay(day.date));
  std::map<int64_t, Period> found;

  for (const auto &s : parser.series) {
    if (bestSequence && s.sequence && s.sequence != bestSequence) {
      continue;
    }
    if (!s.currency.empty()) {
      day.currency = s.currency;
    }
    for (const auto &per : s.periods) {
      if (per.start < 0 || per.end <= per.start || per.resolution <= 0 || per.points.empty()) {
        continue;
      }
      const int count = static_cast<int>((per.end - per.start) / per.resolution);
      double last     = per.points.begin()->second;
      for (int pos = 1; pos <= count; pos++) {
        auto it = per.points.find(pos);
        if (it != per.points.end()) {
          last = it->second;
        }
        Period p;
        p.start  = per.start + static_cast<int64_t>(pos - 1) * per.resolution;
        p.length = per.resolution;
        p.price  = last;
        if (p.start >= dayStart && p.start < dayEnd && found.find(p.start) == found.end()) {
          found[p.start] = p;
        }
      }
    }
  }

  if (found.empty()) {
    err = "no prices for " + day.date.str() + " in the answer";
    return false;
  }

  for (const auto &item : found) {
    day.periods.push_back(item.second);
  }
  if (day.currency.empty()) {
    day.currency = "EUR";
  }
  day.bValid = true;
  day.bFinal = true; // ENTSO-E publishes the market result
  return true;
}

std::string
entsoeArea(const std::string &area)
{
  static const std::map<std::string, std::string> areas = {
    { "SE1", "10Y1001A1001A44P" },  { "SE2", "10Y1001A1001A45N" },  { "SE3", "10Y1001A1001A46L" },
    { "SE4", "10Y1001A1001A47J" },  { "NO1", "10YNO-1--------2" },  { "NO2", "10YNO-2--------T" },
    { "NO3", "10YNO-3--------J" },  { "NO4", "10YNO-4--------9" },  { "NO5", "10Y1001A1001A48H" },
    { "DK1", "10YDK-1--------W" },  { "DK2", "10YDK-2--------M" },  { "FI", "10YFI-1--------U" },
    { "EE", "10Y1001A1001A39I" },   { "LV", "10YLV-1001A00074" },   { "LT", "10YLT-1001A0008Q" },
    { "DE-LU", "10Y1001A1001A82H" }, { "DE", "10Y1001A1001A82H" }, { "GER", "10Y1001A1001A82H" }, { "NL", "10YNL----------L" },
    { "BE", "10YBE----------2" },   { "FR", "10YFR-RTE------C" },   { "AT", "10YAT-APG------L" },
    { "PL", "10YPL-AREA-----S" },
  };
  auto it = areas.find(area);
  if (it != areas.end()) {
    return it->second;
  }
  // An EIC code is 16 characters
  if (area.length() == 16 && area.compare(0, 2, "10") == 0) {
    return area;
  }
  return std::string();
}

void
toHourly(Day &day)
{
  if (day.periods.empty() || day.periods.front().length >= 3600) {
    return;
  }
  std::vector<Period> hours;
  for (const auto &p : day.periods) {
    const int64_t hourStart = p.start - (((p.start % 3600) + 3600) % 3600);
    if (hours.empty() || hours.back().start != hourStart) {
      Period h;
      h.start  = hourStart;
      h.length = 3600;
      h.price  = 0;
      hours.push_back(h);
    }
  }
  for (auto &h : hours) {
    double sum = 0;
    int n      = 0;
    for (const auto &p : day.periods) {
      if (p.start >= h.start && p.start < h.start + 3600) {
        sum += p.price;
        n++;
      }
    }
    h.price = n ? sum / n : 0;
  }
  day.periods = hours;
}

///////////////////////////////////////////////////////////////////////////////
// Coding
//

int
currencyCode(const std::string &currency)
{
  static const std::map<std::string, int> codes = {
    { "EUR", 978 }, { "SEK", 752 }, { "NOK", 578 }, { "DKK", 208 }, { "PLN", 985 }, { "GBP", 826 },
    { "RON", 946 }, { "BGN", 975 }, { "HUF", 348 }, { "CZK", 203 }, { "CHF", 756 }, { "USD", 840 },
    { "ISK", 352 },
  };
  auto it = codes.find(currency);
  return (it == codes.end()) ? 0 : it->second;
}

double
codedPrice(double perMWh, const Coding &c)
{
  const double v = c.bPerKWh ? perMWh / 1000.0 : perMWh;
  return v * c.factor + c.offset;
}

int32_t
scaledPrice(double perMWh, const Coding &c)
{
  const double v = std::round(codedPrice(perMWh, c) * std::pow(10.0, c.decimals));
  if (v > 2147483647.0) {
    return 2147483647;
  }
  if (v < -2147483647.0) {
    return -2147483647;
  }
  return static_cast<int32_t>(v);
}

std::vector<uint8_t>
priceEventData(uint8_t index, double perMWh, const Coding &c, int currency, int64_t start, int length)
{
  const double price = codedPrice(perMWh, c);
  int decimals       = (std::min)((std::max)(c.decimals, 0), 7);
  int64_t value      = static_cast<int64_t>(std::llround(price * std::pow(10.0, decimals)));
  while ((value > 8388607 || value < -8388608) && decimals > 0) {
    decimals--;
    value = static_cast<int64_t>(std::llround(price * std::pow(10.0, decimals)));
  }
  value = (std::min<int64_t>)((std::max<int64_t>)(value, -8388608), 8388607);
  const uint32_t v24 = static_cast<uint32_t>(value) & 0xffffff;

  const int64_t secondOfDay = ((start % 86400) + 86400) % 86400;
  const bool bHour          = (length >= 3600);
  const int number          = static_cast<int>(secondOfDay / (bHour ? 3600 : 900));

  std::vector<uint8_t> data(8);
  data[0] = index;
  data[1] = static_cast<uint8_t>(((c.bPerKWh ? 0 : 1) << 6) | (decimals & 7));
  data[2] = static_cast<uint8_t>((v24 >> 16) & 0xff);
  data[3] = static_cast<uint8_t>((v24 >> 8) & 0xff);
  data[4] = static_cast<uint8_t>(v24 & 0xff);
  data[5] = static_cast<uint8_t>((currency >> 8) & 0xff);
  data[6] = static_cast<uint8_t>(currency & 0xff);
  data[7] = static_cast<uint8_t>((bHour ? 0x80 : 0) | (number & 0x7f));
  return data;
}

std::vector<uint8_t>
publishedEventData(uint8_t index, const Day &day)
{
  const int length = day.periods.empty() ? 900 : day.periods.front().length;
  std::vector<uint8_t> data(7);
  data[0] = index;
  data[1] = static_cast<uint8_t>((day.date.year >> 8) & 0xff);
  data[2] = static_cast<uint8_t>(day.date.year & 0xff);
  data[3] = static_cast<uint8_t>(day.date.month);
  data[4] = static_cast<uint8_t>(day.date.day);
  data[5] = static_cast<uint8_t>((std::min<size_t>)(day.periods.size(), 255));
  data[6] = static_cast<uint8_t>((length >= 3600) ? 0x80 : 0);
  return data;
}

} // namespace prices
