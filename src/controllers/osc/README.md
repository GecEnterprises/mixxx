# Mixxx OSC controller protocol

Mixxx's OSC controller is a generic, versioned interface for external controller
applications. It is not coupled to any particular client or live-coding
environment.

The controller is disabled by default. When enabled, it listens on
`127.0.0.1:7000` by default. The listen address and port are configurable in
Preferences > Controllers > OSC. Only numeric IP addresses are accepted.

## Version 1 write operations

All strings are OSC strings and values are OSC 32-bit floats. Argument counts
and types must match exactly.

### Set a control

```text
/mixxx/v1/control/set
    string group
    string key
    float value
```

This writes the raw value of an existing Mixxx `ControlObject`. For example,
start Deck 1 with group `[Channel1]`, key `play`, and value `1.0`; stop it by
setting the same control to `0.0`.

### Trigger a momentary control

```text
/mixxx/v1/control/trigger
    string group
    string key
```

This sends a `1.0` then `0.0` pulse. It is intended for momentary controls such
as beat jumps, hotcue activation, and cue setting. Do not use it for state
controls such as `play`: the trailing zero would immediately clear the state.

## Packets and bundles

Messages may be sent individually or in OSC bundles with the immediate
timetag. Bundle elements are processed in their encoded order. Nested immediate
bundles are supported.

Future timetags are rejected. The OSC controller does not provide musical,
quantized, or sample-accurate scheduling. A future Mixxx-side scheduler should
be designed separately from this basic control transport.

## Validation and limits

Mixxx logs and drops invalid input. It does not send an OSC error reply.
Rejected input includes:

- malformed OSC packets or unsupported type tags;
- unknown protocol paths;
- incorrect argument counts or types;
- empty or unknown control groups and keys;
- non-finite float values; and
- non-immediate bundle timetags.

Packet size, string size, bundle depth, and bundle element counts are bounded.
UDP processing is performed on a dedicated normal-priority Qt thread, never on
the real-time audio engine thread. Each event-loop turn processes a bounded
number of datagrams before yielding.

The Preferences page keeps a rolling in-memory activity log of the latest 500
accepted and rejected operations. Application warnings are rate limited.

## Deferred operations

Control reads, responses, subscriptions, and feedback are intentionally
deferred until they can be developed alongside real OSC clients. Library
access, track loading, metadata, and musical scheduling are also outside this
initial protocol.
