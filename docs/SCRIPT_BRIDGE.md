# Script bridge

A TCP port on `127.0.0.1` where a program on the same computer (a controller
in C, MATLAB, Python) reads live telemetry and sends commands to the devices
TraceView is connected to. TraceView stays the owner of the serial, BLE or
Wi-Fi link; the program only talks to TraceView.

Settings > Connections > Scripts: turn it on and pick the port (default
5170). It is off by default; on means reading **and** controlling. Only
`127.0.0.1` is ever listened on.

## Who can connect

There is no password: while the bridge is on, **any program running on this
computer** can connect, read the telemetry and send commands, including
programs of another user logged in to the same computer. Turn it on only on a
computer you trust, and off when you are done.

Other computers cannot connect. A web page open in a browser on this computer
can reach the port, so the first line of a connection must be a JSON object:
otherwise the connection is closed and nothing after that line is read. An
HTTP request is closed without an answer, anything else gets one error line.

Code: `lib/agent/scriptbridgeserver.h` (protocol), `lib/core/scriptbridgehost.h`
(devices, subscriptions, commands).

## Latency

Built for closed loops: every accepted socket has `TCP_NODELAY`, and every
line is written the moment it exists (one stream line per sample, no
batching). Clients must set `TCP_NODELAY` on their side too, or Nagle plus
delayed ACKs can hold a small write for tens of milliseconds.

## Framing

JSON Lines both ways: one JSON object per line, ended by `\n`, UTF-8. A
line longer than 64 KB is discarded with an error. A bad first line closes
the connection (see "Who can connect"); a bad line later only gets an error.

## Messages

On connect the server sends:

    {"hello":"traceview","protocol":1}

Requests carry an optional `"id"` (number or string), echoed in the answer.

| Request | Answer |
|---|---|
| `{"id":1,"op":"ping"}` | `{"id":1,"ok":true}` |
| `{"id":2,"op":"list"}` | `{"id":2,"ok":true,"devices":[{"name":"furuta","connected":true,"topics":[{"name":"controle","fields":["t","theta1",...]}]}]}` |
| `{"id":3,"op":"subscribe","device":"furuta","topic":"controle"}` | `{"id":3,"ok":true,"fields":["t","theta1",...]}` |
| `{"id":3,"op":"subscribe","device":"furuta","topic":"controle","rate":100}` | same, asking the robot for 100 Hz (default 1 kHz; an on-event topic is resent at this rate even with nothing new, so ask for what you need) |
| `{"id":4,"op":"unsubscribe"}` | `{"id":4,"ok":true}` (drops every subscription of this client) |
| `{"id":5,"op":"command","device":"furuta","text":"furuta -status","wait_ms":500}` | after `wait_ms`: `{"id":5,"ok":true,"output":"..."}` |
| `{"id":6,"op":"command","device":"furuta","text":"..."}` | right away: `{"id":6,"ok":true}` |
| `{"op":"command","device":"furuta","text":"..."}` | nothing (fire and forget) |

Errors: `{"id":N,"ok":false,"error":"..."}`, without `id` when the request
had none (a fire-and-forget command that could not be sent -- device gone,
no manifest yet, every command slot still waiting -- still gets one, so a
loop learns about it; a command the device ran and refused does not).

Device and topic are addressed by **name**: the device's name in the project
and the topic's name in its manifest. A topic can only be subscribed while
its device is connected and its manifest has arrived; a rebuilt connection is
picked up again within a second.

### Stream

One line per sample of every subscribed topic, sent as soon as the sample is
decoded:

    {"device":"furuta","topic":"controle","ts":123456789,"v":{"t":0.02,"theta1":0.1,...}}

`ts` is the device's own timestamp in microseconds. Fields with no value in
that sample are left out; of an array field only the first element is sent.

A client that falls more than 1 MB behind loses stream lines until it
catches up, then gets `{"dropped":N}` once. Answers are never skipped: a
client that keeps asking without reading is disconnected at 8 MB waiting. At
most 32 clients are served at a time.

### Commands

A command goes to the robot as a COMMAND request, exactly the text a
dashboard button would send. Through the bridge it adds no log line and no
status message, so a loop can send at its own rate. With `wait_ms` (up to
10000) the answer carries what came back in that time: the command's result,
terminal output and log lines.
