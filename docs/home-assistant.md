# Home Assistant

Home Assistant reaches Ambient through the suite's bridge on the television (`bigscreen-bridge`)
and its Home Assistant integration (`ha-bigscreen-bridge`). The bridge forwards `ambient_start`,
`ambient_stop`, `ambient_next` and `ambient_configure` to Ambient and reports Ambient's state.

**The Ambient actions and entities below arrive with the integration's suite extension** (contract
sections 6 and 7). They are not in a released integration yet; until then, use the command line
on the television ([README](../README.md)).

## Actions (domain `bigscreen_bridge`)

```yaml
# Show Ambient now, for example when everyone leaves the room.
action: bigscreen_bridge.start_ambient
target:
  device_id: <your television>

# Stop it.
action: bigscreen_bridge.stop_ambient
target:
  device_id: <your television>

# Change what it shows; the keys are those of docs/settings.md.
action: bigscreen_bridge.configure_ambient
target:
  device_id: <your television>
data:
  source: scenic
  collection: seasonal
  interval: 60
```

`start_ambient` pauses what plays, and it goes on when Ambient ends. An idle start pauses nothing.
A Dolby Vision film that has the whole display gives it back first and stays paused when Ambient ends.
`get_state` says under `sound` whether the players let go of the
television's sound output meanwhile (`free`, `busy`, `unknown`; `null` when nothing is held).

`start_ambient` fails with `locked` while the session is locked. `configure_ambient` cannot set the
Immich address or key.

## Entities

For each television where Ambient runs: a switch for **Ambient enabled** (start when idle),
selects for **source**, **collection** and **style**, buttons **start**, **stop** and **next**,
and a binary sensor **Ambient active**. The events `ambient_started` and `ambient_stopped` are
fired as `bigscreen_bridge_event`.

```yaml
# Dim the lights when Ambient starts.
triggers:
  - trigger: event
    event_type: bigscreen_bridge_event
    event_data:
      event: ambient_started
actions:
  - action: light.turn_on
    target:
      entity_id: light.living_room
    data:
      brightness_pct: 20
```
