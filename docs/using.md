# Use the driver

## See the events

Log in to the VSCP daemon's tcp/ip interface and enter the receive loop:

```
$ telnet localhost 9598
user admin
pass secret
rcvloop
```

A minute after the daemon starts, the driver has fetched today's and tomorrow's prices and sent the current price:

```
352,108,1,1,,1797539701280471000,FF:FF:FF:FF:FF:FF:FF:F5:01:00:00:00:00:00:00:2A,0x00,0x05,0x02,0xFC,0xDF,0x02,0xF0,0x4F
352,108,2,1,,1797539702204033000,FF:FF:FF:FF:FF:FF:FF:F5:01:00:00:00:00:00:00:2A,0x00,0x07,0xEA,0x0C,0x12,0x60,0x00
```

* The first line is CLASS1.ENERGY_STATUS, Type=1, the price: coding 0x05 (per kWh, 5 decimals), price 0x02FCDF = 195807, which is 1.95807, currency 0x02F0 = 752 (SEK), period 0x4F = 79, a quarter hour from 79 × 15 minutes = 19:45 UTC.
* The second is Type=2: the prices of 2026-12-18 (0x07EA, 0x0C, 0x12) are there, 0x60 = 96 quarter hours.

A new price line comes every quarter hour.

## Read the registers

Send a Level II register read to the driver. The data is the driver's GUID, the register (0x00000010, the current price), and the number of registers (4):

```
send 0,1024,1,0,,0,-,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xF5,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x2A,0x00,0x00,0x00,0x10,0x00,0x04
```

The answer is CLASS2.PROTOCOL, Type=3: the register, then the four bytes. 0x000175D4 = 95700, 0.95700 SEK/kWh:

```
352,1024,3,1,,1797539899013846000,FF:FF:FF:FF:FF:FF:FF:F5:01:00:00:00:00:00:00:2A,0x00,0x00,0x00,0x10,0x00,0x01,0x75,0xD4
```

All of today's prices are 384 registers from 0x1000: `...,0x00,0x00,0x10,0x00,0x01,0x80`. See [Registers](./registers.md).

VSCP Works can read the registers too, with the driver's GUID or nickname and the [MDF](https://github.com/grodansparadis/vscpl2drv-nordpool/blob/main/mdf/vscpl2drv-nordpool.json), which names the registers and has every price as a remote variable.

## Read the prices in a program

A Python sketch with the tcp/ip interface, which prints the current price and today's prices:

```python
import socket

GUID = [0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xF5, 0x01, 0, 0, 0, 0, 0, 0, 0x2A]

s = socket.create_connection(("localhost", 9598))
f = s.makefile("rw", newline="\r\n")

def cmd(line):
    f.write(line + "\r\n"); f.flush()
    while True:
        answer = f.readline().strip()
        if answer.startswith(("+OK", "-OK")):
            return answer

def read(reg, count):
    data = GUID + list(reg.to_bytes(4, "big")) + list(count.to_bytes(2, "big"))
    cmd("send 0,1024,1,0,,0,-," + ",".join("0x%02X" % b for b in data))
    cmd("rcvloop")
    while True:
        e = f.readline().strip().split(",")
        if e[1:3] == ["1024", "3"] and int(e[7], 16) << 24 | int(e[8], 16) << 16 | int(e[9], 16) << 8 | int(e[10], 16) == reg:
            cmd("quitloop")
            return bytes(int(v, 16) for v in e[11:])

def price(b):
    v = int.from_bytes(b, "big", signed=True)
    return None if v == -0x80000000 else v

f.readline()
cmd("user admin"); cmd("pass secret")
state = read(0x00, 0x20)
decimals = state[4] & 7
print("Now:", price(state[0x10:0x14]) / 10 ** decimals)
prices = read(0x1000, 4 * state[0x1C])
for n in range(state[0x1C]):
    print(n, price(prices[4 * n:4 * n + 4]) / 10 ** decimals)
```

## Act on the price

Some ways to use the price events:

* A node with a decision matrix acts on CLASS1.ENERGY_STATUS, Type=1, for example to turn a water heater on when the price is below a level.
* A script that gets tomorrow's prices after the *prices published* event picks the cheapest hours to charge a car or a battery.
* The VSCP MQTT daemon publishes the events on MQTT, for Home Assistant, Node-RED and similar.

## When there are no prices

* The driver logs every fetch. A failed fetch is a warning, and status bit 7 is set. The driver tries again every `retry-interval` seconds.
* Until tomorrow's prices are published, Nord Pool answers with no data and ENTSO-E with "No matching data found". That is normal before about 13:00 CET.
* Without today's prices, no price events are sent. If the driver is started after a long stop, today's prices are fetched at once.
* The computer's clock must be right. The driver uses UTC and its own CET/CEST rules.

[filename](./bottom-copyright.md ':include')
