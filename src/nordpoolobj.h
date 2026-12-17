// nordpoolobj.h
//
// The driver object: fetches day-ahead electricity prices from Nord Pool or
// ENTSO-E, sends CLASS1.ENERGY_STATUS events when a price period starts
// and when new prices are published, and keeps the prices in registers.
//
// This file is part of the VSCP (https://www.vscp.org)
//
// The MIT License (MIT)
//
// Copyright (C) 2000-2026 Ake Hedman and contributors,
// the VSCP project <info@vscp.org>
//

#ifndef VSCPL2DRV_NORDPOOL_NORDPOOLOBJ_H
#define VSCPL2DRV_NORDPOOL_NORDPOOLOBJ_H

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <guid.h>
#include <vscp.h>

#include <nlohmann/json.hpp>

#include "prices.h"

class CNordPoolObj {
public:
  CNordPoolObj();
  ~CNordPoolObj();

  /*!
      Read the configuration and start fetching prices.
      @param path Path to the JSON configuration file, or the JSON itself
      @param pguid The 16 byte GUID the daemon gave the driver
      @return VSCP_ERROR_SUCCESS or an error code
  */
  int open(const std::string &path, const uint8_t *pguid);

  /// Stop
  void close(void);

  /*!
      An event from the daemon. Register reads and writes addressed to the
      driver are answered; other events are ignored.
      @return true
  */
  bool addEvent2SendQueue(const vscpEvent *pEvent);

  /*!
      Wait for an event for the daemon.
      @return CANAL_ERROR_SUCCESS, CANAL_ERROR_FIFO_EMPTY or CANAL_ERROR_TIMEOUT
  */
  int readEvent(vscpEvent *pEvent, unsigned long timeout);

  /// Read the configuration (a file path or a JSON string)
  int doLoadConfig(const std::string &path);

  /// Read a Level II register (32-bit address)
  uint8_t readRegister(uint32_t reg);

  /// Write a Level II register. Returns the value it has after the write
  uint8_t writeRegister(uint32_t reg, uint8_t value);

private:
  void setupLogging(const nlohmann::json &j);
  void fetchThread(void);
  void tickThread(void);
  bool fetchDay(prices::Day &day);
  bool httpGet(const std::string &url, long &status, std::string &body, std::string &err);
  void sendPrice(const prices::Period &p, int currency);
  void sendPublished(const prices::Day &day);
  void queueEvent(uint16_t vscpClass, uint16_t vscpType, const std::vector<uint8_t> &data);
  void handleLevel1Protocol(uint16_t vscpType, const uint8_t *pdata, uint16_t size);
  void handleLevel2Protocol(uint16_t vscpType, const uint8_t *pdata, uint16_t size);
  uint8_t readLevel1Register(uint16_t page, uint8_t offset);
  uint8_t writeLevel1Register(uint16_t page, uint8_t offset, uint8_t value);
  int64_t now(void) const;

public:
  // Configuration
  bool m_bDebug;
  std::string m_path;
  cguid m_guid;
  nlohmann::json m_j_config;

  std::string m_source;   // "nordpool" or "entsoe"
  std::string m_area;     // Delivery area ("SE3", "FI", "DE-LU", ...)
  std::string m_currency; // Nord Pool currency ("SEK", "EUR", ...)
  std::string m_token;    // ENTSO-E security token
  std::string m_url;      // Base URL of the source (to test against a local server)
  std::string m_caFile;   // CA certificates for https (empty: the system's)
  int m_resolution;       // Minutes per period: 15 (as the market) or 60
  prices::Coding m_coding;
  uint8_t m_index;        // Data byte 0 of the events
  uint8_t m_nickname;     // Level I node address for register access
  int m_fetchMinute;      // Market time (minutes after midnight CET/CEST) to fetch tomorrow's prices from
  int m_retry;            // Seconds between attempts when prices are not there
  int m_timeout;          // Seconds for an HTTP request
  bool m_bSendPublished;  // Send "Energy prices published"
  bool m_bSendAtStart;    // Send the current price when the driver starts
  std::string m_mdfUrl;   // For the standard registers (max 32 characters)
  int64_t m_timeOffset;   // Seconds added to the clock (testing)
  size_t m_maxInQueue;

private:
  std::atomic<bool> m_bQuit;
  std::thread m_fetcher;
  std::thread m_ticker;
  std::mutex m_mutexWait;
  std::condition_variable m_cvWait;

  // Prices
  std::mutex m_mutexPrices;
  prices::Day m_today;
  prices::Day m_tomorrow;
  int m_currencyCode;
  int64_t m_lastPeriodSent;
  int64_t m_lastFetch;
  bool m_bLastFetchFailed;

  // Standard register state
  uint8_t m_userId[5];
  uint16_t m_pageSelect;

  std::deque<vscpEvent *> m_receiveQueue;
  std::mutex m_mutexReceiveQueue;
  std::condition_variable m_cvReceiveQueue;
};

#endif
