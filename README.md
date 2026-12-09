# Velune Ambient

> **Independent project:** Velune Ambient is part of the [Velune](https://github.com/Plasma-Bigscreen-Suite), an unofficial, independent project for Linux television setups. It is not affiliated with or endorsed by KDE. Existing repository, release, package, command and service identifiers remain unchanged during the naming transition.

A screensaver and photo frame for KDE Plasma Bigscreen televisions. When nobody has touched the
remote for a while, and no video is playing, it shows large pictures that never stand still
(panoramas travel end to end, other pictures drift and zoom slowly): scenic photographs from
Wikimedia Commons and NASA, or your own photos from an Immich server. A clock, the date and the
song that is playing move from corner to corner and change colour, so nothing burns into the
screen ([burn-in protection](docs/settings.md#burn-in-protection)). Any key brings the television
back.

Part of the [Velune](https://github.com/Plasma-Bigscreen-Suite/plasma-bigscreen-suite).
It implements section 3 of that repository's `docs/contracts.md` (`org.bigscreen.Ambient` on the
session bus).

## Install

On the television, as the desktop user (not root):

```sh
curl -fsSL https://github.com/Plasma-Bigscreen-Suite/plasma-ambient/releases/latest/download/get.sh | sh
```

It needs Qt 6.8 or newer, which Plasma Bigscreen already has. Details, options, updates and
uninstalling: [docs/install.md](docs/install.md).

## Use

Ambient starts by itself after five minutes without input, unless a video is playing, Glance shows
something interactive or fullscreen, or Assist is busy. Music does not stop it. Locking the
session stops it, and it does not start while the session is locked. Any key ends it.

To change what it shows, open **Ambient Settings** from the application list. It is made for the
remote (arrows, OK and Back): a status card on top, the sections on the left, every setting with a
one-line explanation, a preview, the Immich connection with a test, and clearing the cache. All
settings: [docs/settings.md](docs/settings.md).

From a terminal or a script:

```
plasma-ambient start [--reason REASON]   show Ambient now (not while the session is locked)
plasma-ambient stop                      stop showing Ambient
plasma-ambient next                      show the next picture
plasma-ambient state                     print the state as JSON
plasma-ambient configure KEY=VALUE...    for example interval=60 show_music=false
plasma-ambient settings                  open the settings on the television
plasma-ambient update                    install a newer release if there is one
plasma-ambient --version
plasma-ambient plasma-ambient://configure?interval=60    a link: start, stop, next, configure
```

`state`, `start`, `stop`, `next` and `configure` print the service's JSON reply. The exit status
is 0 when it succeeded, 1 when the service refused (for example `locked`), 2 for a wrong command
line and 3 when the service is not running.

## Pictures

- **Scenic** (the default): featured pictures from Wikimedia Commons and pictures from NASA's
  image library, in the collections Everything, Mountains & national parks, Cities &
  architecture, Oceans & coastlines, Forests, Earth & space, Landmarks and Seasonal. Only freely
  licensed pictures are used, each with its credit on screen: [docs/licences.md](docs/licences.md).
- **Immich**: your own photos, filtered by albums, people, favourites, tags and dates:
  [docs/immich.md](docs/immich.md).

Pictures are downloaded ahead and kept in a cache (1 GB by default), so Ambient keeps playing when
the network is down. With an empty cache and no network it shows a slow colour gradient.

## More

- What leaves the television: [docs/privacy.md](docs/privacy.md)
- Home Assistant: [docs/home-assistant.md](docs/home-assistant.md)
- What it does not do: [docs/limits.md](docs/limits.md)

## Licence

MIT, see [LICENSE](LICENSE). `protocols/ext-idle-notify-v1.xml` is the Wayland protocol's own
text under its MIT licence.

### Shared Qt settings controls

Settings text entry uses Qt Quick Controls Basic TextField, matching the editor migration in
Glance. Qt provides placeholder rendering and the accessible editable-text interface; the
existing settings controller still owns remote keys, validation, Save/Cancel, focus return and
on-screen-keyboard policy. The application keeps its TV focus outline, sizing and overscan.
QuickControls2 is required explicitly at configure/link time. Password masking and write-only
secret handling stay in place; accessible labels use the field title, never its secret value.
This advances audit finding LRS-12 without introducing a shared service or changing settings.
Physical remote, deployed input-method and screen-reader checks remain rollout validation.
