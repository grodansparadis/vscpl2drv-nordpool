#!/usr/bin/env python3
"""A stand-in for the Nord Pool and ENTSO-E day-ahead price APIs, for tests.

Serves made-up prices for any day, in the formats of the real services:

  GET /api/DayAheadPrices?date=YYYY-MM-DD&deliveryArea=SE3&currency=SEK   (Nord Pool, JSON)
  GET /api?documentType=A44&periodStart=...&securityToken=...            (ENTSO-E, XML)

The price of period n (from 0) of a delivery day is
  100 + 10 * n + (day of month)   per MWh, and -12.34 for n = 5.
ENTSO-E answers leave out every position whose price equals the one before
(curve type A03); positions 21 and 22 have the price of 20.

Days more than one day after today (CET) answer 204 (Nord Pool) or an
Acknowledgement_MarketDocument (ENTSO-E). The port is printed on stdout.
"""

import datetime
import json
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer
from urllib.parse import parse_qs, urlparse
from zoneinfo import ZoneInfo

CET = ZoneInfo("Europe/Stockholm")
UTC = datetime.timezone.utc


def price(n, day):
    if n == 5:
        return -12.34
    if n in (21, 22):
        n = 20
    return round(100 + 10 * n + day, 2)


def day_periods(date, minutes):
    start = datetime.datetime(date.year, date.month, date.day, tzinfo=CET).astimezone(UTC)
    nxt = date + datetime.timedelta(days=1)
    end = datetime.datetime(nxt.year, nxt.month, nxt.day, tzinfo=CET).astimezone(UTC)
    t = start
    n = 0
    out = []
    while t < end:
        out.append((n, t, t + datetime.timedelta(minutes=minutes)))
        t += datetime.timedelta(minutes=minutes)
        n += 1
    return start, end, out


def iso(t):
    return t.strftime("%Y-%m-%dT%H:%M:%SZ")


def available(date):
    today = datetime.datetime.now(CET).date()
    return date <= today + datetime.timedelta(days=1)


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        sys.stderr.write("fake-server: " + (fmt % args) + "\n")

    def send(self, code, body, ctype):
        data = body.encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        url = urlparse(self.path)
        q = {k: v[0] for k, v in parse_qs(url.query).items()}
        if url.path.endswith("/DayAheadPrices"):
            return self.nordpool(q)
        if url.path.endswith("/api") and q.get("documentType") == "A44":
            return self.entsoe(q)
        self.send(404, "not found", "text/plain")

    def nordpool(self, q):
        date = datetime.date.fromisoformat(q["date"])
        area = q.get("deliveryArea", "SE3")
        if not available(date):
            self.send_response(204)
            self.end_headers()
            return
        _, _, periods = day_periods(date, 15)
        body = {
            "deliveryDateCET": date.isoformat(),
            "version": 1,
            "market": "DayAhead",
            "deliveryAreas": [area],
            "currency": q.get("currency", "EUR"),
            "multiAreaEntries": [
                {"deliveryStart": iso(s), "deliveryEnd": iso(e), "entryPerArea": {area: price(n, date.day)}}
                for n, s, e in periods
            ],
            "areaStates": [{"state": "Final", "areas": [area]}],
        }
        self.send(200, json.dumps(body), "application/json")

    def entsoe(self, q):
        if q.get("securityToken") != "test-token":
            return self.send(401, "<html>Unauthorized</html>", "text/html")
        start = datetime.datetime.strptime(q["periodStart"], "%Y%m%d%H%M").replace(tzinfo=UTC)
        date = start.astimezone(CET).date()
        if start.astimezone(CET).hour != 0:
            date = (start + datetime.timedelta(hours=2)).astimezone(CET).date()
        if not available(date):
            body = ('<?xml version="1.0" encoding="UTF-8"?>'
                    '<Acknowledgement_MarketDocument xmlns="urn:iec62325.351:tc57wg16:451-1:acknowledgementdocument:7:0">'
                    '<Reason><code>999</code><text>No matching data found for Data item Energy Prices</text></Reason>'
                    '</Acknowledgement_MarketDocument>')
            return self.send(200, body, "text/xml")
        s, e, periods = day_periods(date, 15)
        points = []
        last = None
        for n, _, _ in periods:
            p = price(n, date.day)
            if p != last:
                points.append("<Point><position>%d</position><price.amount>%.2f</price.amount></Point>" % (n + 1, p))
            last = p
        fmt = "%Y-%m-%dT%H:%MZ"
        body = ('<?xml version="1.0" encoding="UTF-8"?>'
                '<Publication_MarketDocument xmlns="urn:iec62325.351:tc57wg16:451-3:publicationdocument:7:3">'
                '<TimeSeries><mRID>1</mRID><auction.type>A01</auction.type>'
                '<classificationSequence_AttributeInstanceComponent.position>1</classificationSequence_AttributeInstanceComponent.position>'
                '<currency_Unit.name>EUR</currency_Unit.name><price_Measure_Unit.name>MWH</price_Measure_Unit.name>'
                '<curveType>A03</curveType><Period><timeInterval><start>%s</start><end>%s</end></timeInterval>'
                '<resolution>PT15M</resolution>%s</Period></TimeSeries>'
                '<TimeSeries><mRID>2</mRID>'
                '<classificationSequence_AttributeInstanceComponent.position>2</classificationSequence_AttributeInstanceComponent.position>'
                '<currency_Unit.name>EUR</currency_Unit.name><curveType>A03</curveType>'
                '<Period><timeInterval><start>%s</start><end>%s</end></timeInterval><resolution>PT60M</resolution>'
                '<Point><position>1</position><price.amount>9999</price.amount></Point></Period></TimeSeries>'
                '</Publication_MarketDocument>') % (s.strftime(fmt), e.strftime(fmt), "".join(points),
                                                    s.strftime(fmt), e.strftime(fmt))
        self.send(200, body, "text/xml")


def main():
    server = HTTPServer(("127.0.0.1", 0), Handler)
    print(server.server_address[1], flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
