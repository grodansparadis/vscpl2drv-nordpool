# Price sources

The driver fetches the prices from one of two sources, set with `source`. Both give the same day-ahead prices: they are the result of the same European market coupling (SDAC).

## Nord Pool

```json
"source": "nordpool", "area": "SE3", "currency": "SEK"
```

The driver uses the API behind Nord Pool's [day-ahead price page](https://data.nordpoolgroup.com/auction/day-ahead/prices):

```
https://dataportal-api.nordpoolgroup.com/api/DayAheadPrices?date=2026-12-18&market=DayAhead&deliveryArea=SE3&currency=SEK
```

* No account or key is needed.
* The prices can be had in EUR and in the currencies of the Nordic and Baltic areas.
* Until the prices of a day are published the answer is empty (HTTP 204). The driver tries again every `retry-interval` seconds.
* Prices that Nord Pool marks as preliminary are fetched again until they are final.

The API is not a documented, public API: Nord Pool can change it. Read Nord Pool's terms of use before you use its data for anything but your own home: commercial use needs a data subscription from Nord Pool. ENTSO-E data is free to use.

## ENTSO-E

```json
"source": "entsoe", "area": "SE3", "token": "..."
```

The [ENTSO-E Transparency Platform](https://transparency.entsoe.eu/) publishes the day-ahead prices of all European price areas, free of charge.

To get a security token:

1. Register an account on the Transparency Platform.
2. Send an email to transparency@entsoe.eu with the subject "Restful API access" and your account's email address in the text.
3. When access is given, make a token under *My Account Settings*.

The token is sent with every request. Keep the configuration file readable only for the daemon (`chmod 640`), and the token is not written to the log.

ENTSO-E prices are always in euro (EUR per MWh). Areas can be given by name or as an EIC code:

| Name | EIC code |
| --- | --- |
| SE1, SE2, SE3, SE4 | 10Y1001A1001A44P, 10Y1001A1001A45N, 10Y1001A1001A46L, 10Y1001A1001A47J |
| NO1, NO2, NO3, NO4, NO5 | 10YNO-1--------2, 10YNO-2--------T, 10YNO-3--------J, 10YNO-4--------9, 10Y1001A1001A48H |
| DK1, DK2 | 10YDK-1--------W, 10YDK-2--------M |
| FI | 10YFI-1--------U |
| EE, LV, LT | 10Y1001A1001A39I, 10YLV-1001A00074, 10YLT-1001A0008Q |
| DE-LU (also DE, GER) | 10Y1001A1001A82H |
| NL, BE, FR, AT, PL | 10YNL----------L, 10YBE----------2, 10YFR-RTE------C, 10YAT-APG------L, 10YPL-AREA-----S |

ENTSO-E leaves out a price that is the same as the one before (curve type A03). The driver fills it in.

## Market time

The day-ahead market works in CET, and in CEST in summer. A delivery day is midnight to midnight in that time: 23:00 to 23:00 UTC in winter, 22:00 to 22:00 UTC in summer. It has 96 quarter hours, but 92 on the last Sunday of March and 100 on the last Sunday of October.

The driver changes days at midnight CET/CEST: tomorrow's prices become today's. It knows the summer time rules of the EU and does not need a time zone database. The computer's clock must be right (NTP); its time zone does not matter.

[filename](./bottom-copyright.md ':include')
