# Install, update, uninstall

Everything installs into your home folder as the desktop user. Nothing runs as root, and the
scripts refuse to run as root.

## Install

```sh
curl -fsSL https://github.com/Plasma-Bigscreen-Suite/plasma-ambient/releases/latest/download/get.sh | sh
```

`get.sh` finds the latest release, downloads its `SHA256SUMS` and checks every file against it
before unpacking anything. The whole script is one function called on its last line, so a
download that stops halfway runs nothing.

On an x86_64 television it uses the prebuilt programs when they fit: the release was built with
Qt 6.8.3, the television's Qt must be that or newer, and the programs must start
(`plasma-ambient-service --self-check`). Otherwise, and on other machines, it builds the release's
source. That needs the build tools once:

```sh
sudo apt install cmake g++ qt6-base-dev qt6-declarative-dev qt6-wayland-dev libwayland-dev
```

If they are missing, or the build fails, the installer says so and changes nothing that was
installed before.

Options, passed to `get.sh` after `sh -s --`:

| Option | Effect |
| --- | --- |
| `--no-auto-update` | Do not turn on the daily update. |
| `--stage-only` | Download and check a release, but keep running the current one. |
| `--uninstall` | Remove Plasma Ambient (see below). |

`PLASMA_AMBIENT_VERSION=v1.2.3` installs that release instead of the latest.

```sh
curl -fsSL https://github.com/Plasma-Bigscreen-Suite/plasma-ambient/releases/latest/download/get.sh | sh -s -- --no-auto-update
```

## What goes where

```
~/.local/share/plasma-ambient/releases/<version>/   the programs; the current and the previous release
~/.local/share/plasma-ambient/current               link to the release in use
~/.local/bin/plasma-ambient                         the command line
~/.config/systemd/user/plasma-ambient.service       the service, started with the session
~/.config/systemd/user/plasma-ambient-update.{service,timer}   the update: nightly and at session start
~/.local/share/dbus-1/services/org.bigscreen.Ambient.service   starts the service through systemd
~/.local/share/applications/plasma-ambient.desktop        "Ambient Settings"
~/.local/share/applications/plasma-ambient-url.desktop    opens plasma-ambient:// links
~/.config/plasma-ambient/settings.json              your settings
~/.config/plasma-ambient/secrets.json               the Immich address and key (readable by you only)
~/.cache/plasma-ambient/                            downloaded pictures
```

## Updates

`plasma-ambient update` runs once a day at 04:50 plus up to half an hour (or when the computer is
next on, if it was off or asleep then), and two minutes after every start of the session (boot or
login). It:

1. switches to a release an earlier run staged and could not switch to yet, without asking GitHub
   (the network may not be up yet); otherwise
2. asks GitHub for the latest release and stops if it is not newer than the installed one or
   failed here before;
3. downloads and checks it with the installed `get.sh` and puts it beside the running release;
4. switches to it only while Ambient shows nothing that was asked for. Pictures Ambient shows by
   itself because the television is idle (as it is at night) do not stop it: the service restarts
   with the new release and the pictures come back when the television is idle again. Pictures
   started from the remote, by voice, by Home Assistant or with `plasma-ambient start` are never
   interrupted; the release stays staged and waits;
5. checks that the new service answers with the new version within 30 seconds, and if it does not,
   switches back to the previous release and does not try that version again.

While a release waits, the service also starts the update when the computer wakes from suspend and
when something that was asked for stops showing (at most once in ten minutes), so it is switched to
at the first of these moments. A failed try because the network is not up is made again, up to four
times in the hour.

What the last run did is kept in `~/.local/share/plasma-ambient/update-state.json` (when it ran,
what it found, and the release waiting and why). The settings window's Advanced section shows it,
turns the nightly update on and off, and has "Update now".

`plasma-ambient update` does the same at once. `--no-auto-update` leaves the timer off, and with it
every automatic update (the session start, the wake and the end of a session too); turn it on later
in the settings window or with `systemctl --user enable --now plasma-ambient-update.timer`.

## Uninstall

```sh
curl -fsSL https://github.com/Plasma-Bigscreen-Suite/plasma-ambient/releases/latest/download/get.sh | sh -s -- --uninstall
```

This stops and removes the service, the timer, the programs, the command line and the menu
entries. Your settings and the picture cache stay; the uninstaller prints how to remove them
(`rm -rf ~/.config/plasma-ambient ~/.cache/plasma-ambient`).
If stopping an installed service or timer fails, the uninstaller reports the unit and keeps
the installed files. Correct the user-service error and run the same command again.

## Building it yourself

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DAMBIENT_TESTS=OFF
cmake --build build -j"$(nproc)"
build/src/service/plasma-ambient-service --self-check
```

Video playback needs the Qt Multimedia QML module at run time (package `qt6-multimedia` on KDE
neon); without it Ambient shows photos only.
