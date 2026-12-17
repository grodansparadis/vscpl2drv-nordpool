# vscpl2drv-nordpool

* **Available for**: Linux (also Raspberry Pi, 32- and 64-bit), Windows, macOS
* **Driver Linux**: libvscpl2drv-nordpool.so
* **Driver Windows**: vscpl2drv-nordpool.dll
* **Driver macOS**: libvscpl2drv-nordpool.dylib

vscpl2drv-nordpool is a VSCP Level II driver that brings the day-ahead electricity prices of the European power market into VSCP. The [VSCP daemon](https://github.com/grodansparadis/vscp-tcpip-daemon) (vscpd) and the [VSCP MQTT daemon](https://github.com/grodansparadis/vscp-mqtt-daemon) (mqttvscpd) can both load it.

The day-ahead market sets the price of electricity for every quarter hour of the next day. The prices are published around 13:00 CET. The driver:

* **fetches the prices once a day**, from [Nord Pool](https://data.nordpoolgroup.com/auction/day-ahead/prices) (no key needed) or from the [ENTSO-E Transparency Platform](https://transparency.entsoe.eu/) (with a free security token). It fetches today's prices when it starts, and tomorrow's as soon as they are published;
* **sends the price when a price period starts**, every quarter hour (or every hour), as a [CLASS1.ENERGY_STATUS](./events.md) event with the price, the currency and the period. The start of a period is also the end of the one before;
* **sends an event when the prices of a new day are there**, so that a controller can plan the next day;
* **keeps the prices of today and tomorrow in registers**, with the current price and the lowest, highest and average price of each day. They can be read with Level II register events, or with Level I register events by tools such as VSCP Works.

Electricity prices are good to know for anything that can wait for a cheaper hour: a water heater, an electric car, a heat pump, a battery, a washing machine. A VSCP node or a decision matrix can act on the price event directly.

The price can be sent per kWh or per MWh, with VAT and fees added (`price-factor` and `price-offset`), as quarter hours or as hourly averages.

* The source is [on GitHub](https://github.com/grodansparadis/vscpl2drv-nordpool).
* The manual is [here](https://grodansparadis.github.io/vscpl2drv-nordpool), and as [a PDF](https://github.com/grodansparadis/vscpl2drv-nordpool/releases/download/docs-latest/vscpl2drv-nordpool.pdf).
* The module description file (MDF) is [mdf/vscpl2drv-nordpool.json](https://github.com/grodansparadis/vscpl2drv-nordpool/blob/main/mdf/vscpl2drv-nordpool.json).
* The Level II driver interface is described in [the VSCP specification](https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_driver_interfaces).

[filename](./bottom-copyright.md ':include')
