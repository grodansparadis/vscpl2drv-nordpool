// test-driver.cpp
//
// Loads the built driver with dlopen and checks it against test/fake-server.py,
// a local stand-in for the Nord Pool and ENTSO-E APIs:
//
//   - the events at start: prices published (today, tomorrow) and the price
//     of the current period
//   - the event when the next period starts
//   - Level II register reads (CLASS2.PROTOCOL) and Level I register reads
//     (CLASS1.PROTOCOL and CLASS2.LEVEL1.PROTOCOL)
//   - the same prices from the ENTSO-E stand-in
//
// Usage: test-driver <driver> <fake-server.py>
//
// This file is part of the VSCP (https://www.vscp.org)
//
// The MIT License (MIT)
//
// Copyright (C) 2000-2026 Ake Hedman and contributors,
// the VSCP project <info@vscp.org>
//

#include <dlfcn.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cmath>
#include <deque>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <thread>
#include <vector>

#include <canal.h>
#include <vscp-class.h>
#include <vscp-type.h>
#include <vscp.h>

#include "prices.h"

typedef long (*fnOpen)(const char *, const char *);
typedef int (*fnClose)(long);
typedef int (*fnWrite)(long, const vscpEvent *, unsigned long);
typedef int (*fnRead)(long, vscpEvent *, unsigned long);

static fnOpen pOpen;
static fnClose pClose;
static fnWrite pWrite;
static fnRead pRead;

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

static const uint8_t GUID[16] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xF5,
                                  0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x2A };

// The price of period n (from 0) of a day, as fake-server.py makes it
static double
serverPrice(int n, int day)
{
  if (n == 5) {
    return -12.34;
  }
  if (n == 21 || n == 22) {
    n = 20;
  }
  return 100 + 10 * n + day;
}

struct Event {
  uint16_t vclass = 0;
  uint16_t vtype  = 0;
  std::vector<uint8_t> data;
  bool bGuidOk = false;
};

static bool
readEvent(long h, Event &ev, unsigned long timeout)
{
  vscpEvent e;
  memset(&e, 0, sizeof(e));
  if (CANAL_ERROR_SUCCESS != pRead(h, &e, timeout)) {
    return false;
  }
  ev.vclass  = e.vscp_class;
  ev.vtype   = e.vscp_type;
  ev.data.assign(e.pdata, e.pdata + e.sizeData);
  ev.bGuidOk = (0 == memcmp(e.GUID, GUID, 16));
  delete[] e.pdata;
  return true;
}

// Events read while waiting for others, in the order they came
static std::deque<Event> g_pending;

// Wait for an event of a class and type. Other events are kept for later.
static bool
waitFor(long h, uint16_t vclass, uint16_t vtype, Event &ev, int seconds)
{
  for (auto it = g_pending.begin(); it != g_pending.end(); ++it) {
    if (it->vclass == vclass && it->vtype == vtype) {
      ev = *it;
      g_pending.erase(it);
      return true;
    }
  }
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
  while (std::chrono::steady_clock::now() < end) {
    Event e;
    if (readEvent(h, e, 200)) {
      if (e.vclass == vclass && e.vtype == vtype) {
        ev = e;
        return true;
      }
      g_pending.push_back(e);
    }
  }
  return false;
}

static void
send(long h, uint16_t vclass, uint16_t vtype, const std::vector<uint8_t> &data)
{
  vscpEvent e;
  memset(&e, 0, sizeof(e));
  e.vscp_class = vclass;
  e.vscp_type  = vtype;
  e.sizeData   = static_cast<uint16_t>(data.size());
  e.pdata      = const_cast<uint8_t *>(data.data());
  pWrite(h, &e, 0);
}

// Read Level II registers
static std::vector<uint8_t>
readRegs(long h, uint32_t reg, uint16_t count)
{
  std::vector<uint8_t> d(GUID, GUID + 16);
  d.push_back(static_cast<uint8_t>(reg >> 24));
  d.push_back(static_cast<uint8_t>(reg >> 16));
  d.push_back(static_cast<uint8_t>(reg >> 8));
  d.push_back(static_cast<uint8_t>(reg));
  d.push_back(static_cast<uint8_t>(count >> 8));
  d.push_back(static_cast<uint8_t>(count));
  send(h, VSCP_CLASS2_PROTOCOL, VSCP2_TYPE_PROTOCOL_READ_REGISTER, d);
  Event ev;
  if (!waitFor(h, VSCP_CLASS2_PROTOCOL, VSCP2_TYPE_PROTOCOL_READ_WRITE_RESPONSE, ev, 3) || ev.data.size() < 4) {
    return {};
  }
  return std::vector<uint8_t>(ev.data.begin() + 4, ev.data.end());
}

static int32_t
int32At(const std::vector<uint8_t> &v, size_t i)
{
  if (v.size() < i + 4) {
    return 0;
  }
  return static_cast<int32_t>((static_cast<uint32_t>(v[i]) << 24) | (v[i + 1] << 16) | (v[i + 2] << 8) | v[i + 3]);
}

static int32_t
price24(const std::vector<uint8_t> &d)
{
  int32_t v = (d[2] << 16) | (d[3] << 8) | d[4];
  if (v & 0x800000) {
    v -= 0x1000000;
  }
  return v;
}

// Start the fake server; returns its port
static int
startServer(const char *script, pid_t &pid)
{
  int fds[2];
  if (pipe(fds) != 0) {
    return 0;
  }
  pid = fork();
  if (0 == pid) {
    dup2(fds[1], 1);
    close(fds[0]);
    execlp("python3", "python3", "-I", script, (char *) nullptr);
    _exit(127);
  }
  close(fds[1]);
  char buf[32] = { 0 };
  ssize_t n    = read(fds[0], buf, sizeof(buf) - 1);
  close(fds[0]);
  return (n > 0) ? atoi(buf) : 0;
}

static long
openDriver(const std::string &config)
{
  return pOpen(config.c_str(), reinterpret_cast<const char *>(GUID));
}

static void
testNordPool(int port)
{
  printf("Nord Pool\n");
  const int64_t now          = static_cast<int64_t>(time(nullptr));
  const prices::Date today   = prices::marketDate(now);
  const int64_t dayStart     = prices::marketDayStart(today);
  const int n                = static_cast<int>((now - dayStart) / 900);
  const prices::Date tomorrow = prices::nextDay(today);

  const std::string config = "{\"source\": \"nordpool\", \"area\": \"SE3\", \"currency\": \"SEK\", "
                             "\"url\": \"http://127.0.0.1:" +
                             std::to_string(port) +
                             "/api/DayAheadPrices\", \"fetch-time\": \"00:00\", \"nickname\": 42, "
                             "\"logging\": {\"console-enable-log\": true, \"console-log-level\": \"debug\"}}";
  long h = openDriver(config);
  CHECK(h != 0, "open");
  if (!h) {
    return;
  }

  Event ev;
  CHECK(waitFor(h, VSCP_CLASS1_ENERGY_STATUS, VSCP_TYPE_ENERGY_STATUS_PRICES_PUBLISHED, ev, 10),
        "prices published (today)");
  CHECK(ev.bGuidOk, "event has the driver's GUID");
  CHECK(ev.data.size() == 7 && ((ev.data[1] << 8) | ev.data[2]) == today.year && ev.data[3] == today.month &&
          ev.data[4] == today.day,
        "date of today");
  CHECK(ev.data[5] >= 92 && ev.data[6] == 0, "number of quarter hours");

  CHECK(waitFor(h, VSCP_CLASS1_ENERGY_STATUS, VSCP_TYPE_ENERGY_STATUS_PRICE, ev, 10), "price of the current period");
  const double expect = serverPrice(n, today.day) / 1000.0; // per kWh
  CHECK(ev.data.size() == 8 && ev.data[1] == 0x05, "per kWh, 5 decimals");
  CHECK(std::lround(expect * 1e5) == price24(ev.data), "the price");
  CHECK(((ev.data[5] << 8) | ev.data[6]) == 752, "currency SEK (752)");
  const int64_t start = dayStart + n * 900;
  CHECK(ev.data[7] == (((start % 86400) / 900) & 0x7f), "the period");

  CHECK(waitFor(h, VSCP_CLASS1_ENERGY_STATUS, VSCP_TYPE_ENERGY_STATUS_PRICES_PUBLISHED, ev, 10) &&
          ev.data[4] == tomorrow.day,
        "prices published (tomorrow, fetch time passed)");

  // Level II registers
  std::vector<uint8_t> r = readRegs(h, 0, 0x44);
  CHECK(r.size() == 0x44, "read registers 0x00-0x43");
  if (r.size() == 0x44) {
    CHECK(r[0] == 0x0F, "status: both days, final");
    CHECK(r[1] == 0 && ((r[2] << 8) | r[3]) == 752 && r[4] == 0x05 && r[5] == 15, "source, currency, coding, length");
    CHECK(r[7] == 42, "nickname");
    CHECK(std::string(r.begin() + 8, r.begin() + 11) == "SE3" && r[11] == 0, "area");
    CHECK(int32At(r, 0x10) == std::lround(expect * 1e5), "current price");
    CHECK(r[0x14] == n, "current period number");
    CHECK(((r[0x18] << 8) | r[0x19]) == today.year && r[0x1A] == today.month && r[0x1B] == today.day, "today");
    CHECK(r[0x22] == tomorrow.month && r[0x23] == tomorrow.day, "tomorrow");
    CHECK(int32At(r, 0x28) == std::lround(-12.34 / 1000 * 1e5), "lowest price today");
    CHECK(r[0x40] != 0 || r[0x41] != 0, "time of the last fetch");
  }
  r = readRegs(h, 0x1000, 4 * 8);
  bool bOk = (r.size() == 32);
  for (int i = 0; bOk && i < 8; i++) {
    bOk = (int32At(r, 4 * i) == std::lround(serverPrice(i, today.day) / 1000.0 * 1e5));
  }
  CHECK(bOk, "today's prices 0-7 at 0x1000");
  r = readRegs(h, 0x1200 + 4 * 21, 4);
  CHECK(int32At(r, 0) == std::lround(serverPrice(21, tomorrow.day) / 1000.0 * 1e5), "tomorrow's price 21 at 0x1254");
  r = readRegs(h, 0x1200 + 4 * 120, 4);
  CHECK(r.size() == 4 && static_cast<uint32_t>(int32At(r, 0)) == 0x80000000u, "no price past the day");
  r = readRegs(h, 0xFFFFFFD0, 16);
  CHECK(r.size() == 16 && std::equal(r.begin(), r.end(), GUID), "GUID in the standard registers");

  // Level I: register 0x91 (nickname) by nickname, and extended page read of
  // page 0x20 (0x1000) through CLASS2.LEVEL1.PROTOCOL
  send(h, VSCP_CLASS1_PROTOCOL, VSCP_TYPE_PROTOCOL_READ_REGISTER, { 42, 0x91 });
  CHECK(waitFor(h, VSCP_CLASS1_PROTOCOL, VSCP_TYPE_PROTOCOL_RW_RESPONSE, ev, 3) && ev.data.size() == 2 &&
          ev.data[0] == 0x91 && ev.data[1] == 42,
        "Level I read of the nickname");
  send(h, VSCP_CLASS1_PROTOCOL, VSCP_TYPE_PROTOCOL_READ_REGISTER, { 7, 0x91 });
  CHECK(!waitFor(h, VSCP_CLASS1_PROTOCOL, VSCP_TYPE_PROTOCOL_RW_RESPONSE, ev, 1), "other nicknames not answered");
  std::vector<uint8_t> d(GUID, GUID + 16);
  d.insert(d.end(), { 42, 0x00, 0x20, 0x00, 4 });
  send(h, VSCP_CLASS2_LEVEL1_PROTOCOL, VSCP_TYPE_PROTOCOL_EXTENDED_PAGE_READ, d);
  CHECK(waitFor(h, VSCP_CLASS1_PROTOCOL, VSCP_TYPE_PROTOCOL_EXTENDED_PAGE_RESPONSE, ev, 3) && ev.data.size() == 8 &&
          ev.data[1] == 0x00 && ev.data[2] == 0x20 && int32At(ev.data, 4) == std::lround(serverPrice(0, today.day) / 1000.0 * 1e5),
        "Level I page 0x20 is today's prices");

  pClose(h);
  g_pending.clear();
}

static void
testNextPeriod(int port)
{
  printf("Next period\n");
  // Move the driver's clock to 3 seconds before the next quarter hour
  const int64_t now    = static_cast<int64_t>(time(nullptr));
  const int64_t next   = (now / 900 + 1) * 900;
  const int64_t offset = next - 3 - now;
  const prices::Date d = prices::marketDate(next);
  const int n          = static_cast<int>((next - prices::marketDayStart(d)) / 900);

  const std::string config = "{\"area\": \"SE3\", \"currency\": \"EUR\", \"unit\": \"MWh\", \"url\": "
                             "\"http://127.0.0.1:" +
                             std::to_string(port) +
                             "/api/DayAheadPrices\", \"send-published\": false, \"index\": 9, \"time-offset\": " +
                             std::to_string(offset) + "}";
  long h = openDriver(config);
  CHECK(h != 0, "open");
  if (!h) {
    return;
  }
  Event ev;
  CHECK(waitFor(h, VSCP_CLASS1_ENERGY_STATUS, VSCP_TYPE_ENERGY_STATUS_PRICE, ev, 10), "price at start");
  const auto t0 = std::chrono::steady_clock::now();
  CHECK(waitFor(h, VSCP_CLASS1_ENERGY_STATUS, VSCP_TYPE_ENERGY_STATUS_PRICE, ev, 10), "price when the period starts");
  const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  CHECK(waited < 6, "within seconds of the start");
  CHECK(ev.data[0] == 9 && ev.data[1] == 0x42 && ((ev.data[5] << 8) | ev.data[6]) == 978, "index, MWh, EUR");
  CHECK(price24(ev.data) == std::lround(serverPrice(n, d.day) * 100), "price of the new period");
  CHECK(ev.data[7] == ((next % 86400) / 900), "number of the new period");
  pClose(h);
  g_pending.clear();
}

static void
testEntsoe(int port)
{
  printf("ENTSO-E\n");
  const int64_t now        = static_cast<int64_t>(time(nullptr));
  const prices::Date today = prices::marketDate(now);
  const std::string base   = "{\"source\": \"entsoe\", \"area\": \"SE3\", \"url\": \"http://127.0.0.1:" +
                           std::to_string(port) + "/api\", \"fetch-time\": \"00:00\", \"resolution\": 60, ";

  CHECK(openDriver(base + "\"token\": \"\"}") == 0, "no token refused");

  long h = openDriver(base + "\"token\": \"test-token\"}");
  CHECK(h != 0, "open");
  if (!h) {
    return;
  }
  Event ev;
  CHECK(waitFor(h, VSCP_CLASS1_ENERGY_STATUS, VSCP_TYPE_ENERGY_STATUS_PRICES_PUBLISHED, ev, 10) && ev.data[6] == 0x80,
        "prices published, hourly");
  CHECK(waitFor(h, VSCP_CLASS1_ENERGY_STATUS, VSCP_TYPE_ENERGY_STATUS_PRICE, ev, 10), "price of the current hour");
  CHECK(((ev.data[5] << 8) | ev.data[6]) == 978 && (ev.data[7] & 0x80), "EUR, hourly period");

  // Hour 1 (quarters 4-7) holds -12.34 at quarter 5; hour 5 (20-23) the left out positions 21, 22
  std::vector<uint8_t> r = readRegs(h, 0x1000, 4 * 24);
  const double h1        = (serverPrice(4, today.day) + serverPrice(5, today.day) + serverPrice(6, today.day) +
                     serverPrice(7, today.day)) /
                    4;
  const double h5 = (serverPrice(20, today.day) * 3 + serverPrice(23, today.day)) / 4;
  CHECK(r.size() == 96 && int32At(r, 4) == std::lround(h1 / 1000 * 1e5), "hour 1 is the mean of its quarters");
  CHECK(r.size() == 96 && int32At(r, 20) == std::lround(h5 / 1000 * 1e5), "left out positions (A03) filled");
  pClose(h);
  g_pending.clear();
}

int
main(int argc, char **argv)
{
  if (argc < 3) {
    fprintf(stderr, "Usage: %s <driver> <fake-server.py>\n", argv[0]);
    return 2;
  }

  void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!lib) {
    fprintf(stderr, "dlopen: %s\n", dlerror());
    return 1;
  }
  pOpen  = reinterpret_cast<fnOpen>(dlsym(lib, "VSCPOpen"));
  pClose = reinterpret_cast<fnClose>(dlsym(lib, "VSCPClose"));
  pWrite = reinterpret_cast<fnWrite>(dlsym(lib, "VSCPWrite"));
  pRead  = reinterpret_cast<fnRead>(dlsym(lib, "VSCPRead"));
  if (!pOpen || !pClose || !pWrite || !pRead) {
    fprintf(stderr, "The driver API is not complete\n");
    return 1;
  }

  pid_t server = 0;
  const int port = startServer(argv[2], server);
  if (!port) {
    fprintf(stderr, "Could not start %s (python3 3.9 or later is needed)\n", argv[2]);
    if (server > 0) {
      kill(server, SIGTERM);
      waitpid(server, nullptr, 0);
    }
    return 77; // Skipped
  }

  testNordPool(port);
  testNextPeriod(port);
  testEntsoe(port);

  kill(server, SIGTERM);
  waitpid(server, nullptr, 0);

  printf("%s: %d failure(s)\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
