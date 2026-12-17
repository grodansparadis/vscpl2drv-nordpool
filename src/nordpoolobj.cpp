// nordpoolobj.cpp
//
// The driver object: fetches day-ahead electricity prices, sends
// CLASS1.ENERGY_STATUS events and keeps the prices in registers.
//
// Register map (Level II, 32-bit addresses; Level I page p, offset o < 0x80
// is address p * 0x80 + o, offsets 0x80-0xFF are the standard registers):
//
//   0x0000       Status: bit 0 today's prices, bit 1 tomorrow's prices,
//                bit 2 today's are final, bit 3 tomorrow's are final,
//                bit 7 the last fetch failed
//   0x0001       Source: 0 Nord Pool, 1 ENTSO-E
//   0x0002-0x03  Currency, numeric ISO 4217 (MSB first)
//   0x0004       Coding: bits 7-6 unit (0 kWh, 1 MWh), bits 2-0 decimals
//   0x0005       Period length in minutes (15 or 60)
//   0x0006       Index (data byte 0 of the events)
//   0x0007       Nickname (Level I register access)
//   0x0008-0x0F  Area, ASCII, zero padded
//   0x0010-0x13  Current price, 32-bit signed, MSB first
//   0x0014       Number of the current period in today's prices (0xFF none)
//   0x0018-0x1B  Today: year MSB, year LSB, month, day
//   0x001C       Today: number of periods
//   0x0020-0x23  Tomorrow: year MSB, year LSB, month, day
//   0x0024       Tomorrow: number of periods
//   0x0028-0x33  Today: lowest, highest, average price (32-bit signed each)
//   0x0034-0x3F  Tomorrow: lowest, highest, average price
//   0x0040-0x43  Time of the last successful fetch (seconds since 1970 UTC)
//   0x1000 + 4n  Today: price of period n (32-bit signed, MSB first)
//   0x1200 + 4n  Tomorrow: price of period n
//   0xFFFFFF80-  Standard registers
//
// A price is an integer with the decimals of register 0x0004, in the
// currency of 0x0002 per the unit of 0x0004. 0x80000000 = no price.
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

#include "nordpoolobj.h"
#include "version.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>

#include <curl/curl.h>

#include <canal.h>
#include <vscp-class.h>
#include <vscp-type.h>
#include <vscphelper.h>

#include <nlohmann/json.hpp>

#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

using json = nlohmann::json;

// Name of the driver's logger
#define DRIVER_LOGGER "vscpl2drv-nordpool"

#define NORDPOOL_URL "https://dataportal-api.nordpoolgroup.com/api/DayAheadPrices"
#define ENTSOE_URL   "https://web-api.tp.entsoe.eu/api"

#define REG_TODAY_PRICES    0x1000
#define REG_TOMORROW_PRICES 0x1200
#define REG_PRICES_SIZE     0x0200
#define NO_PRICE            0x80000000u

///////////////////////////////////////////////////////////////////////////////
// Helpers
//

static vscpEvent *
newEvent(void)
{
  vscpEvent *pev = new vscpEvent;
  memset(pev, 0, sizeof(vscpEvent));
  return pev;
}

static void
deleteEvent(vscpEvent *pev)
{
  if (nullptr != pev) {
    vscp_deleteEvent_v2(&pev);
  }
}

static uint8_t
byteOf(uint32_t v, int n) // n = 0 is the MSB
{
  return static_cast<uint8_t>((v >> (8 * (3 - n))) & 0xff);
}

static size_t
curlWrite(char *ptr, size_t size, size_t nmemb, void *userdata)
{
  std::string *body = static_cast<std::string *>(userdata);
  body->append(ptr, size * nmemb);
  // Day-ahead answers are small; stop a runaway answer
  if (body->size() > 4 * 1024 * 1024) {
    return 0;
  }
  return size * nmemb;
}

// "202612162300", UTC
static std::string
entsoeTime(int64_t t)
{
  int y, mo, d, h, mi, s;
  prices::epochToUtc(t, y, mo, d, h, mi, s);
  char buf[32];
  snprintf(buf, sizeof(buf), "%04d%02d%02d%02d%02d", y, mo, d, h, mi);
  return buf;
}

// The lowest, highest and average price of a day
static void
dayStats(const prices::Day &day, double &lo, double &hi, double &avg)
{
  lo = hi = avg = 0;
  if (day.periods.empty()) {
    return;
  }
  lo = hi = day.periods.front().price;
  double sum = 0;
  for (const auto &p : day.periods) {
    lo = (std::min)(lo, p.price);
    hi = (std::max)(hi, p.price);
    sum += p.price;
  }
  avg = sum / static_cast<double>(day.periods.size());
}

///////////////////////////////////////////////////////////////////////////////
// CNordPoolObj
//

CNordPoolObj::CNordPoolObj()
  : m_bDebug(false)
  , m_source("nordpool")
  , m_area("SE3")
  , m_currency("EUR")
  , m_resolution(15)
  , m_index(0)
  , m_nickname(0)
  , m_fetchMinute(13 * 60)
  , m_retry(600)
  , m_timeout(30)
  , m_bSendPublished(true)
  , m_bSendAtStart(true)
  , m_timeOffset(0)
  , m_maxInQueue(32000)
  , m_bQuit(true)
  , m_currencyCode(0)
  , m_lastPeriodSent(0)
  , m_lastFetch(0)
  , m_bLastFetchFailed(false)
  , m_pageSelect(0)
{
  memset(m_userId, 0, sizeof(m_userId));
}

CNordPoolObj::~CNordPoolObj()
{
  close();
  for (auto pev : m_receiveQueue) {
    deleteEvent(pev);
  }
  m_receiveQueue.clear();
}

int64_t
CNordPoolObj::now(void) const
{
  return static_cast<int64_t>(time(nullptr)) + m_timeOffset;
}

///////////////////////////////////////////////////////////////////////////////
// open / close
//

int
CNordPoolObj::open(const std::string &path, const uint8_t *pguid)
{
  if (nullptr == pguid) {
    return VSCP_ERROR_PARAMETER;
  }

  m_guid.getFromArray(pguid);
  m_nickname = pguid[15];
  m_path     = path;

  int rv = doLoadConfig(path);
  if (VSCP_ERROR_SUCCESS != rv) {
    spdlog::critical("Failed to load the configuration. The driver will not start.");
    return rv;
  }

  spdlog::info("vscpl2drv-nordpool {} started. GUID {}. {} prices for {} from {}",
               VSCPL2DRV_NORDPOOL_DISPLAY_VERSION,
               m_guid.getAsString(),
               (m_resolution == 60) ? "Hourly" : "Quarter hour",
               m_area,
               (m_source == "entsoe") ? "ENTSO-E" : "Nord Pool");

  m_bQuit   = false;
  m_fetcher = std::thread(&CNordPoolObj::fetchThread, this);
  m_ticker  = std::thread(&CNordPoolObj::tickThread, this);

  return VSCP_ERROR_SUCCESS;
}

void
CNordPoolObj::close(void)
{
  if (m_bQuit && !m_fetcher.joinable() && !m_ticker.joinable()) {
    return;
  }

  m_bQuit = true;
  m_cvWait.notify_all();
  m_cvReceiveQueue.notify_all();

  if (m_fetcher.joinable()) {
    m_fetcher.join();
  }
  if (m_ticker.joinable()) {
    m_ticker.join();
  }

  spdlog::info("vscpl2drv-nordpool stopped.");
  spdlog::default_logger()->flush();
}

///////////////////////////////////////////////////////////////////////////////
// setupLogging
//

void
CNordPoolObj::setupLogging(const json &jlog)
{
  bool bFile                 = false;
  std::string fileLevel      = "info";
  std::string filePattern    = "[vscpl2drv-nordpool %c] [%^%l%$] %v";
  std::string filePath       = "/var/log/vscp/vscpl2drv-nordpool.log";
  size_t fileMaxSize         = 5 * 1024 * 1024;
  size_t fileMaxFiles        = 7;
  bool bConsole              = false;
  std::string consoleLevel   = "info";
  std::string consolePattern = "[vscpl2drv-nordpool %c] [%^%l%$] %v";

  if (jlog.is_object()) {
    bFile          = jlog.value("file-enable-log", bFile);
    fileLevel      = jlog.value("file-log-level", fileLevel);
    filePattern    = jlog.value("file-pattern", filePattern);
    filePath       = jlog.value("file-path", filePath);
    fileMaxSize    = jlog.value("file-max-size", fileMaxSize);
    fileMaxFiles   = jlog.value("file-max-files", fileMaxFiles);
    bConsole       = jlog.value("console-enable-log", bConsole);
    consoleLevel   = jlog.value("console-log-level", consoleLevel);
    consolePattern = jlog.value("console-pattern", consolePattern);
  }

  std::vector<spdlog::sink_ptr> sinks;

  if (bConsole) {
    auto console = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    console->set_level(spdlog::level::from_str(consoleLevel));
    console->set_pattern(consolePattern);
    sinks.push_back(console);
  }

  if (bFile) {
    try {
      auto file = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(filePath, fileMaxSize, fileMaxFiles);
      file->set_level(spdlog::level::from_str(fileLevel));
      file->set_pattern(filePattern);
      sinks.push_back(file);
    }
    catch (const spdlog::spdlog_ex &ex) {
      fprintf(stderr, "vscpl2drv-nordpool: Can not open log file %s: %s\n", filePath.c_str(), ex.what());
    }
  }

  // The driver is built so that this logger is its own and not the
  // daemon's (see cmake/driver-exports.map)
  auto logger = std::make_shared<spdlog::logger>(DRIVER_LOGGER, sinks.begin(), sinks.end());
  logger->set_level(spdlog::level::trace); // The sinks decide
  logger->flush_on(spdlog::level::info);
  spdlog::drop(DRIVER_LOGGER);
  spdlog::set_default_logger(logger);
}

///////////////////////////////////////////////////////////////////////////////
// doLoadConfig
//

int
CNordPoolObj::doLoadConfig(const std::string &pathArg)
{
  std::string path = pathArg;
  vscp_trim(path);

  if (path.empty()) {
    fprintf(stderr, "vscpl2drv-nordpool: No configuration file given.\n");
    return VSCP_ERROR_PARAMETER;
  }

  try {
    if ('{' == path.at(0)) {
      m_j_config = json::parse(path);
    }
    else {
      std::ifstream in(path, std::ifstream::in);
      if (!in.is_open()) {
        fprintf(stderr, "vscpl2drv-nordpool: Can not open configuration file %s\n", path.c_str());
        return VSCP_ERROR_PARAMETER;
      }
      in >> m_j_config;
    }
  }
  catch (const std::exception &ex) {
    fprintf(stderr, "vscpl2drv-nordpool: Configuration %s is not valid JSON: %s\n", path.c_str(), ex.what());
    return VSCP_ERROR_PARSING;
  }

  if (!m_j_config.is_object()) {
    fprintf(stderr, "vscpl2drv-nordpool: Configuration %s is not a JSON object\n", path.c_str());
    return VSCP_ERROR_PARSING;
  }

  setupLogging(m_j_config.contains("logging") ? m_j_config["logging"] : json());

  try {
    m_bDebug     = m_j_config.value("debug", false);
    m_maxInQueue = m_j_config.value("max-in-queue", m_maxInQueue);

    m_source = m_j_config.value("source", m_source);
    std::transform(m_source.begin(), m_source.end(), m_source.begin(), ::tolower);
    if (m_source == "entso-e") {
      m_source = "entsoe";
    }
    if (m_source != "nordpool" && m_source != "entsoe") {
      spdlog::critical("Configuration: 'source' must be \"nordpool\" or \"entsoe\", not \"{}\".", m_source);
      return VSCP_ERROR_PARSING;
    }

    m_area     = m_j_config.value("area", m_area);
    m_currency = m_j_config.value("currency", m_currency);
    m_token    = m_j_config.value("token", m_token);
    m_url      = m_j_config.value("url", std::string());
    m_caFile   = m_j_config.value("ca-file", m_caFile);
    if (m_url.empty()) {
      m_url = (m_source == "entsoe") ? ENTSOE_URL : NORDPOOL_URL;
    }

    if (m_source == "entsoe") {
      if (m_token.empty()) {
        spdlog::critical("Configuration: ENTSO-E needs a security token ('token').");
        return VSCP_ERROR_PARSING;
      }
      if (prices::entsoeArea(m_area).empty()) {
        spdlog::critical("Configuration: '{}' is not an ENTSO-E area. Use a name like SE3 or DE-LU, or an EIC code.",
                         m_area);
        return VSCP_ERROR_PARSING;
      }
      m_currency = "EUR"; // ENTSO-E prices are in euro
    }

    m_resolution = m_j_config.value("resolution", m_resolution);
    if (m_resolution != 15 && m_resolution != 60) {
      spdlog::critical("Configuration: 'resolution' must be 15 or 60 (minutes).");
      return VSCP_ERROR_PARSING;
    }

    std::string unit = m_j_config.value("unit", std::string("kWh"));
    std::transform(unit.begin(), unit.end(), unit.begin(), ::tolower);
    if (unit != "kwh" && unit != "mwh") {
      spdlog::critical("Configuration: 'unit' must be \"kWh\" or \"MWh\".");
      return VSCP_ERROR_PARSING;
    }
    m_coding.bPerKWh  = (unit == "kwh");
    m_coding.decimals = m_j_config.value("decimals", m_coding.bPerKWh ? 5 : 2);
    if (m_coding.decimals < 0 || m_coding.decimals > 7) {
      spdlog::critical("Configuration: 'decimals' must be 0-7.");
      return VSCP_ERROR_PARSING;
    }
    m_coding.factor = m_j_config.value("price-factor", 1.0);
    m_coding.offset = m_j_config.value("price-offset", 0.0);

    m_currencyCode = m_j_config.value("currency-code", prices::currencyCode(m_currency));
    if (0 == m_currencyCode) {
      spdlog::warn("Configuration: No ISO 4217 code known for currency {}. Set 'currency-code'.", m_currency);
    }

    m_index    = static_cast<uint8_t>(m_j_config.value("index", 0));
    m_nickname = static_cast<uint8_t>(m_j_config.value("nickname", static_cast<int>(m_nickname)));

    std::string fetchTime = m_j_config.value("fetch-time", std::string("13:00"));
    int hh = 0, mm = 0;
    if (sscanf(fetchTime.c_str(), "%d:%d", &hh, &mm) != 2 || hh < 0 || hh > 23 || mm < 0 || mm > 59) {
      spdlog::critical("Configuration: 'fetch-time' must be HH:MM (market time, CET/CEST).");
      return VSCP_ERROR_PARSING;
    }
    m_fetchMinute = hh * 60 + mm;

    m_retry          = (std::max)(10, m_j_config.value("retry-interval", m_retry));
    m_timeout        = (std::max)(5, m_j_config.value("timeout", m_timeout));
    m_bSendPublished = m_j_config.value("send-published", m_bSendPublished);
    m_bSendAtStart   = m_j_config.value("send-at-start", m_bSendAtStart);
    m_mdfUrl         = m_j_config.value("mdf-url", std::string());
    if (m_mdfUrl.length() > 32) {
      spdlog::warn("Configuration: 'mdf-url' is longer than 32 characters and is cut.");
      m_mdfUrl.resize(32);
    }
    m_timeOffset = m_j_config.value("time-offset", static_cast<int64_t>(0));
  }
  catch (const std::exception &ex) {
    spdlog::critical("Configuration: {}", ex.what());
    return VSCP_ERROR_PARSING;
  }

  return VSCP_ERROR_SUCCESS;
}

///////////////////////////////////////////////////////////////////////////////
// httpGet
//

bool
CNordPoolObj::httpGet(const std::string &url, long &status, std::string &body, std::string &err)
{
  CURL *curl = curl_easy_init();
  if (nullptr == curl) {
    err = "curl_easy_init failed";
    return false;
  }

  char errbuf[CURL_ERROR_SIZE] = { 0 };
  const std::string agent      = std::string("vscpl2drv-nordpool/") + VSCPL2DRV_NORDPOOL_DISPLAY_VERSION;

  body.clear();
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWrite);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
  curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, static_cast<long>(m_timeout));
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl, CURLOPT_USERAGENT, agent.c_str());
  curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
  if (!m_caFile.empty()) {
    curl_easy_setopt(curl, CURLOPT_CAINFO, m_caFile.c_str());
  }

  const CURLcode rc = curl_easy_perform(curl);
  status            = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
  curl_easy_cleanup(curl);

  if (CURLE_OK != rc) {
    err = errbuf[0] ? errbuf : curl_easy_strerror(rc);
    return false;
  }
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// fetchDay
//

bool
CNordPoolObj::fetchDay(prices::Day &day)
{
  std::string url;
  std::string logUrl;

  if (m_source == "entsoe") {
    const std::string eic = prices::entsoeArea(m_area);
    const std::string q   = "?documentType=A44&in_Domain=" + eic + "&out_Domain=" + eic +
                          "&periodStart=" + entsoeTime(prices::marketDayStart(day.date)) +
                          "&periodEnd=" + entsoeTime(prices::marketDayStart(prices::nextDay(day.date))) +
                          "&contract_MarketAgreement.type=A01";
    url    = m_url + q + "&securityToken=" + m_token;
    logUrl = m_url + q + "&securityToken=...";
  }
  else {
    url = m_url + "?date=" + day.date.str() + "&market=DayAhead&deliveryArea=" + m_area + "&currency=" + m_currency;
    logUrl = url;
  }

  spdlog::debug("Fetching prices for {}: {}", day.date.str(), logUrl);

  long status = 0;
  std::string body, err;
  if (!httpGet(url, status, body, err)) {
    spdlog::warn("Prices for {}: request failed: {}", day.date.str(), err);
    return false;
  }

  if (204 == status) {
    spdlog::info("Prices for {} are not published yet.", day.date.str());
    return false;
  }

  if (200 != status) {
    // ENTSO-E explains in an XML answer
    std::string why;
    if (m_source == "entsoe") {
      prices::Day tmp = day;
      prices::parseEntsoe(body, tmp, why);
    }
    spdlog::warn("Prices for {}: HTTP status {}{}{}",
                 day.date.str(),
                 status,
                 why.empty() ? "" : ": ",
                 why);
    return false;
  }

  bool bOk = (m_source == "entsoe") ? prices::parseEntsoe(body, day, err) : prices::parseNordPool(body, m_area, day, err);
  if (!bOk) {
    spdlog::info("Prices for {}: {}", day.date.str(), err);
    return false;
  }

  if (60 == m_resolution) {
    prices::toHourly(day);
  }
  day.fetched = now();

  double lo, hi, avg;
  dayStats(day, lo, hi, avg);
  spdlog::info("Prices for {} ({}): {} periods of {} minutes, {:.2f}-{:.2f} {}/MWh, average {:.2f}{}",
               day.date.str(),
               m_area,
               day.periods.size(),
               day.periods.front().length / 60,
               lo,
               hi,
               day.currency,
               avg,
               day.bFinal ? "" : " (preliminary)");
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// fetchThread
//
// Keeps today's prices and, from the fetch time on, tomorrow's. Days roll
// over at midnight market time.
//

void
CNordPoolObj::fetchThread(void)
{
  int64_t nextToday    = 0;
  int64_t nextTomorrow = 0;

  while (!m_bQuit) {
    const int64_t t           = now();
    const prices::Date dToday = prices::marketDate(t);

    // Midnight: tomorrow's prices are today's
    {
      std::lock_guard<std::mutex> lock(m_mutexPrices);
      if (m_today.date != dToday) {
        if (m_tomorrow.date == dToday && m_tomorrow.bValid) {
          m_today = m_tomorrow;
        }
        else {
          m_today.clear();
          m_today.date = dToday;
        }
        m_tomorrow.clear();
        m_tomorrow.date = prices::nextDay(dToday);
        nextToday       = 0;
        nextTomorrow    = 0;
      }
    }

    // What to fetch
    prices::Day want;
    int64_t *pNext  = nullptr;
    bool bWasValid  = false;
    {
      std::lock_guard<std::mutex> lock(m_mutexPrices);
      if ((!m_today.bValid || !m_today.bFinal) && t >= nextToday) {
        want      = m_today;
        pNext     = &nextToday;
        bWasValid = m_today.bValid;
      }
      else if ((!m_tomorrow.bValid || !m_tomorrow.bFinal) && t >= nextTomorrow &&
               prices::marketMinuteOfDay(t) >= m_fetchMinute) {
        want      = m_tomorrow;
        pNext     = &nextTomorrow;
        bWasValid = m_tomorrow.bValid;
      }
    }

    if (nullptr != pNext) {
      prices::Day got;
      got.date   = want.date;
      bool bOk   = fetchDay(got);
      bool bSend = false;
      {
        std::lock_guard<std::mutex> lock(m_mutexPrices);
        m_bLastFetchFailed = !bOk;
        if (bOk) {
          m_lastFetch = got.fetched;
          if (m_today.date == got.date) {
            m_today = got;
          }
          else if (m_tomorrow.date == got.date) {
            m_tomorrow = got;
          }
          if (m_j_config.value("currency-code", 0) == 0 && prices::currencyCode(got.currency)) {
            m_currencyCode = prices::currencyCode(got.currency);
          }
          bSend = !bWasValid;
        }
        // Not there yet, or preliminary: try again later
        *pNext = (bOk && got.bFinal) ? 0 : now() + m_retry;
      }
      if (bSend && m_bSendPublished) {
        sendPublished(got);
      }
    }

    std::unique_lock<std::mutex> lock(m_mutexWait);
    m_cvWait.wait_for(lock, std::chrono::seconds(1), [this] { return m_bQuit.load(); });
  }
}

///////////////////////////////////////////////////////////////////////////////
// tickThread
//
// Sends the price when a period starts.
//

void
CNordPoolObj::tickThread(void)
{
  while (!m_bQuit) {
    const int64_t t = now();
    prices::Period period;
    bool bSend   = false;
    int currency = 0;
    {
      std::lock_guard<std::mutex> lock(m_mutexPrices);
      const prices::Period *p = m_today.at(t);
      if (nullptr == p) {
        p = m_tomorrow.at(t);
      }
      if (nullptr != p && p->start != m_lastPeriodSent) {
        bSend            = (0 != m_lastPeriodSent) || m_bSendAtStart;
        m_lastPeriodSent = p->start;
        period           = *p;
        currency         = m_currencyCode;
      }
    }
    if (bSend) {
      sendPrice(period, currency);
    }

    std::unique_lock<std::mutex> lock(m_mutexWait);
    m_cvWait.wait_for(lock, std::chrono::milliseconds(250), [this] { return m_bQuit.load(); });
  }
}

///////////////////////////////////////////////////////////////////////////////
// Events
//

void
CNordPoolObj::queueEvent(uint16_t vscpClass, uint16_t vscpType, const std::vector<uint8_t> &data)
{
  vscpEvent *pev  = newEvent();
  pev->vscp_class = vscpClass;
  pev->vscp_type  = vscpType;
  pev->head       = VSCP_PRIORITY_NORMAL;
  pev->timestamp  = vscp_makeTimeStamp();
  vscp_setEventDateTimeBlockToNow(pev);
  m_guid.writeGUID(pev->GUID);
  pev->sizeData = static_cast<uint16_t>(data.size());
  if (pev->sizeData) {
    pev->pdata = new uint8_t[pev->sizeData];
    memcpy(pev->pdata, data.data(), pev->sizeData);
  }

  {
    std::lock_guard<std::mutex> lock(m_mutexReceiveQueue);
    if (m_receiveQueue.size() >= m_maxInQueue) {
      deleteEvent(pev);
      spdlog::warn("The receive queue is full. Event dropped.");
      return;
    }
    m_receiveQueue.push_back(pev);
  }
  m_cvReceiveQueue.notify_one();
}

void
CNordPoolObj::sendPrice(const prices::Period &p, int currency)
{
  const std::vector<uint8_t> data = prices::priceEventData(m_index, p.price, m_coding, currency, p.start, p.length);
  int y, mo, d, h, mi, s;
  prices::epochToUtc(p.start, y, mo, d, h, mi, s);
  spdlog::info("Price from {:02d}:{:02d} UTC ({} minutes): {:.{}f} per {} ({:.2f} per MWh)",
               h,
               mi,
               p.length / 60,
               prices::codedPrice(p.price, m_coding),
               m_coding.decimals,
               m_coding.bPerKWh ? "kWh" : "MWh",
               p.price);
  queueEvent(VSCP_CLASS1_ENERGY_STATUS, VSCP_TYPE_ENERGY_STATUS_PRICE, data);
}

void
CNordPoolObj::sendPublished(const prices::Day &day)
{
  queueEvent(VSCP_CLASS1_ENERGY_STATUS, VSCP_TYPE_ENERGY_STATUS_PRICES_PUBLISHED, prices::publishedEventData(m_index, day));
}

///////////////////////////////////////////////////////////////////////////////
// readEvent
//

int
CNordPoolObj::readEvent(vscpEvent *pEvent, unsigned long timeout)
{
  vscpEvent *pev = nullptr;
  {
    std::unique_lock<std::mutex> lock(m_mutexReceiveQueue);
    if (m_receiveQueue.empty()) {
      if (0 == timeout) {
        return CANAL_ERROR_FIFO_EMPTY;
      }
      if (!m_cvReceiveQueue.wait_for(lock, std::chrono::milliseconds(timeout), [this] {
            return m_bQuit || !m_receiveQueue.empty();
          }) ||
          m_receiveQueue.empty()) {
        return CANAL_ERROR_TIMEOUT;
      }
    }
    pev = m_receiveQueue.front();
    m_receiveQueue.pop_front();
  }

  bool bOk = vscp_copyEvent(pEvent, pev);
  deleteEvent(pev);

  return bOk ? CANAL_ERROR_SUCCESS : CANAL_ERROR_MEMORY;
}

///////////////////////////////////////////////////////////////////////////////
// addEvent2SendQueue
//
// Events from the daemon: only register access to the driver is answered.
//

bool
CNordPoolObj::addEvent2SendQueue(const vscpEvent *pEvent)
{
  if (nullptr == pEvent) {
    return false;
  }

  if (VSCP_CLASS1_PROTOCOL == pEvent->vscp_class) {
    handleLevel1Protocol(pEvent->vscp_type, pEvent->pdata, pEvent->sizeData);
  }
  else if (VSCP_CLASS2_LEVEL1_PROTOCOL == pEvent->vscp_class) {
    // The interface GUID in bytes 0-15, then the Level I data
    if (pEvent->sizeData >= 16 && nullptr != pEvent->pdata &&
        0 == memcmp(pEvent->pdata, m_guid.getGUID(), 15)) {
      handleLevel1Protocol(pEvent->vscp_type, pEvent->pdata + 16, pEvent->sizeData - 16);
    }
  }
  else if (VSCP_CLASS2_PROTOCOL == pEvent->vscp_class) {
    handleLevel2Protocol(pEvent->vscp_type, pEvent->pdata, pEvent->sizeData);
  }

  return true;
}

void
CNordPoolObj::handleLevel2Protocol(uint16_t vscpType, const uint8_t *pdata, uint16_t size)
{
  if (nullptr == pdata || size < 20 || 0 != memcmp(pdata, m_guid.getGUID(), 16)) {
    return; // Not for this driver
  }
  const uint32_t reg = (static_cast<uint32_t>(pdata[16]) << 24) | (static_cast<uint32_t>(pdata[17]) << 16) |
                       (static_cast<uint32_t>(pdata[18]) << 8) | pdata[19];

  std::vector<uint8_t> data = { byteOf(reg, 0), byteOf(reg, 1), byteOf(reg, 2), byteOf(reg, 3) };

  if (VSCP2_TYPE_PROTOCOL_READ_REGISTER == vscpType) {
    unsigned count = (size >= 22) ? ((pdata[20] << 8) | pdata[21]) : 1;
    count          = (std::min)((std::max)(count, 1u), 508u);
    for (unsigned i = 0; i < count; i++) {
      data.push_back(readRegister(reg + i));
    }
    queueEvent(VSCP_CLASS2_PROTOCOL, VSCP2_TYPE_PROTOCOL_READ_WRITE_RESPONSE, data);
  }
  else if (VSCP2_TYPE_PROTOCOL_WRITE_REGISTER == vscpType) {
    for (unsigned i = 20; i < size && data.size() < 512; i++) {
      data.push_back(writeRegister(reg + (i - 20), pdata[i]));
    }
    queueEvent(VSCP_CLASS2_PROTOCOL, VSCP2_TYPE_PROTOCOL_READ_WRITE_RESPONSE, data);
  }
}

void
CNordPoolObj::handleLevel1Protocol(uint16_t vscpType, const uint8_t *pdata, uint16_t size)
{
  if (nullptr == pdata || size < 2 || pdata[0] != m_nickname) {
    return; // Not for this driver
  }

  switch (vscpType) {
    case VSCP_TYPE_PROTOCOL_READ_REGISTER: {
      const uint8_t offset = pdata[1];
      queueEvent(VSCP_CLASS1_PROTOCOL, VSCP_TYPE_PROTOCOL_RW_RESPONSE,
                 { offset, readLevel1Register(m_pageSelect, offset) });
      break;
    }

    case VSCP_TYPE_PROTOCOL_WRITE_REGISTER: {
      if (size < 3) {
        return;
      }
      const uint8_t offset = pdata[1];
      queueEvent(VSCP_CLASS1_PROTOCOL, VSCP_TYPE_PROTOCOL_RW_RESPONSE,
                 { offset, writeLevel1Register(m_pageSelect, offset, pdata[2]) });
      break;
    }

    case VSCP_TYPE_PROTOCOL_EXTENDED_PAGE_READ: {
      // nickname, page MSB, page LSB, offset, (count, 0 = 256)
      if (size < 4) {
        return;
      }
      const uint16_t page  = static_cast<uint16_t>((pdata[1] << 8) | pdata[2]);
      const uint8_t offset = pdata[3];
      unsigned count       = (size >= 5) ? ((0 == pdata[4]) ? 256 : pdata[4]) : 1;
      if (offset + count > 256) {
        count = 256 - offset;
      }
      uint8_t seq = 0;
      for (unsigned i = 0; i < count; i += 4, seq++) {
        std::vector<uint8_t> data = { seq,
                                      static_cast<uint8_t>(page >> 8),
                                      static_cast<uint8_t>(page & 0xff),
                                      static_cast<uint8_t>(offset + i) };
        for (unsigned k = i; (k < count) && (k < i + 4); k++) {
          data.push_back(readLevel1Register(page, static_cast<uint8_t>(offset + k)));
        }
        queueEvent(VSCP_CLASS1_PROTOCOL, VSCP_TYPE_PROTOCOL_EXTENDED_PAGE_RESPONSE, data);
      }
      break;
    }

    case VSCP_TYPE_PROTOCOL_EXTENDED_PAGE_WRITE: {
      // nickname, page MSB, page LSB, offset, value(s)
      if (size < 5) {
        return;
      }
      const uint16_t page       = static_cast<uint16_t>((pdata[1] << 8) | pdata[2]);
      const uint8_t offset      = pdata[3];
      const unsigned count      = (std::min)(static_cast<unsigned>(size) - 4u, 4u);
      std::vector<uint8_t> data = { 0, static_cast<uint8_t>(page >> 8), static_cast<uint8_t>(page & 0xff), offset };
      for (unsigned i = 0; i < count; i++) {
        data.push_back(writeLevel1Register(page, static_cast<uint8_t>(offset + i), pdata[4 + i]));
      }
      queueEvent(VSCP_CLASS1_PROTOCOL, VSCP_TYPE_PROTOCOL_EXTENDED_PAGE_RESPONSE, data);
      break;
    }

    default:
      break;
  }
}

uint8_t
CNordPoolObj::readLevel1Register(uint16_t page, uint8_t offset)
{
  if (offset >= 0x80) {
    return readRegister(0xFFFFFF00u | offset);
  }
  return readRegister(static_cast<uint32_t>(page) * 0x80 + offset);
}

uint8_t
CNordPoolObj::writeLevel1Register(uint16_t page, uint8_t offset, uint8_t value)
{
  if (offset >= 0x80) {
    return writeRegister(0xFFFFFF00u | offset, value);
  }
  return writeRegister(static_cast<uint32_t>(page) * 0x80 + offset, value);
}

///////////////////////////////////////////////////////////////////////////////
// Registers
//

uint8_t
CNordPoolObj::readRegister(uint32_t reg)
{
  // Standard registers
  if (reg >= 0xFFFFFF80u) {
    const uint8_t offset = static_cast<uint8_t>(reg & 0xff);
    switch (offset) {
      case 0x80: // Alarm status
      case 0x83: // Error counter
        return 0;
      case 0x81: // VSCP specification version
        return 1;
      case 0x82:
        return 6;
      case 0x84:
      case 0x85:
      case 0x86:
      case 0x87:
      case 0x88:
        return m_userId[offset - 0x84];
      case 0x91:
        return m_nickname;
      case 0x92:
        return static_cast<uint8_t>(m_pageSelect >> 8);
      case 0x93:
        return static_cast<uint8_t>(m_pageSelect & 0xff);
      case 0x94: // Driver version
        return MAJOR_VERSION % 100;
      case 0x95:
        return MINOR_VERSION;
      case 0x96:
        return RELEASE_VERSION % 256;
      case 0x97: // Boot loader: none
        return 0xff;
      case 0x98: // Buffer size
        return 0;
      default:
        break;
    }
    if (offset >= 0xD0 && offset <= 0xDF) {
      return m_guid.getAt(offset - 0xD0);
    }
    if (offset >= 0xE0) {
      const size_t i = offset - 0xE0;
      return (i < m_mdfUrl.length()) ? static_cast<uint8_t>(m_mdfUrl[i]) : 0;
    }
    return 0;
  }

  std::lock_guard<std::mutex> lock(m_mutexPrices);

  // Prices of the days
  if (reg >= REG_TODAY_PRICES && reg < REG_TOMORROW_PRICES + REG_PRICES_SIZE) {
    const prices::Day &day = (reg < REG_TOMORROW_PRICES) ? m_today : m_tomorrow;
    const uint32_t rel     = reg - ((reg < REG_TOMORROW_PRICES) ? REG_TODAY_PRICES : REG_TOMORROW_PRICES);
    const size_t n         = rel / 4;
    uint32_t v             = NO_PRICE;
    if (day.bValid && n < day.periods.size()) {
      v = static_cast<uint32_t>(prices::scaledPrice(day.periods[n].price, m_coding));
    }
    return byteOf(v, static_cast<int>(rel % 4));
  }

  const int64_t t = now();

  if (reg == 0x00) {
    return static_cast<uint8_t>((m_today.bValid ? 0x01 : 0) | (m_tomorrow.bValid ? 0x02 : 0) |
                                (m_today.bFinal ? 0x04 : 0) | (m_tomorrow.bFinal ? 0x08 : 0) |
                                (m_bLastFetchFailed ? 0x80 : 0));
  }
  if (reg == 0x01) {
    return (m_source == "entsoe") ? 1 : 0;
  }
  if (reg == 0x02 || reg == 0x03) {
    return static_cast<uint8_t>((reg == 0x02) ? (m_currencyCode >> 8) : (m_currencyCode & 0xff));
  }
  if (reg == 0x04) {
    return static_cast<uint8_t>(((m_coding.bPerKWh ? 0 : 1) << 6) | (m_coding.decimals & 7));
  }
  if (reg == 0x05) {
    return static_cast<uint8_t>(m_resolution);
  }
  if (reg == 0x06) {
    return m_index;
  }
  if (reg == 0x07) {
    return m_nickname;
  }
  if (reg >= 0x08 && reg <= 0x0F) {
    const size_t i = reg - 0x08;
    return (i < m_area.length()) ? static_cast<uint8_t>(m_area[i]) : 0;
  }
  if (reg >= 0x10 && reg <= 0x14) {
    const prices::Period *p = m_today.at(t);
    if (reg == 0x14) {
      return p ? static_cast<uint8_t>(p - m_today.periods.data()) : 0xff;
    }
    if (nullptr == p) {
      p = m_tomorrow.at(t);
    }
    const uint32_t v = p ? static_cast<uint32_t>(prices::scaledPrice(p->price, m_coding)) : NO_PRICE;
    return byteOf(v, static_cast<int>(reg - 0x10));
  }
  if ((reg >= 0x18 && reg <= 0x1C) || (reg >= 0x20 && reg <= 0x24)) {
    const prices::Day &day = (reg < 0x20) ? m_today : m_tomorrow;
    const uint32_t rel     = reg - ((reg < 0x20) ? 0x18 : 0x20);
    if (!day.bValid) {
      return 0;
    }
    switch (rel) {
      case 0:
        return static_cast<uint8_t>(day.date.year >> 8);
      case 1:
        return static_cast<uint8_t>(day.date.year & 0xff);
      case 2:
        return static_cast<uint8_t>(day.date.month);
      case 3:
        return static_cast<uint8_t>(day.date.day);
      default:
        return static_cast<uint8_t>((std::min<size_t>)(day.periods.size(), 255));
    }
  }
  if (reg >= 0x28 && reg <= 0x3F) {
    const prices::Day &day = (reg < 0x34) ? m_today : m_tomorrow;
    const uint32_t rel     = reg - ((reg < 0x34) ? 0x28 : 0x34);
    uint32_t v             = NO_PRICE;
    if (day.bValid) {
      double lo, hi, avg;
      dayStats(day, lo, hi, avg);
      const double which = (rel < 4) ? lo : ((rel < 8) ? hi : avg);
      v                  = static_cast<uint32_t>(prices::scaledPrice(which, m_coding));
    }
    return byteOf(v, static_cast<int>(rel % 4));
  }
  if (reg >= 0x40 && reg <= 0x43) {
    return byteOf(static_cast<uint32_t>(m_lastFetch), static_cast<int>(reg - 0x40));
  }

  return 0;
}

uint8_t
CNordPoolObj::writeRegister(uint32_t reg, uint8_t value)
{
  if (reg >= 0xFFFFFF80u) {
    const uint8_t offset = static_cast<uint8_t>(reg & 0xff);
    if (offset >= 0x84 && offset <= 0x88) {
      m_userId[offset - 0x84] = value;
    }
    else if (offset == 0x92) {
      m_pageSelect = static_cast<uint16_t>((value << 8) | (m_pageSelect & 0xff));
    }
    else if (offset == 0x93) {
      m_pageSelect = static_cast<uint16_t>((m_pageSelect & 0xff00) | value);
    }
  }
  // All other registers are read only
  return readRegister(reg);
}
