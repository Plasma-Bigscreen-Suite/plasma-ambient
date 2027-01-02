# Install, update, uninstall

Everything installs into your home folder as the desktop user. Nothing runs as root, and the
scripts refuse to run as root.

## Install

```sh
curl -fsSL https://github.com/Plasma-Bigscreen-Suite/plasma-ambient/releases/latest/download/get.sh | sh
```

`get.sh` needs `curl`, `tar` and `sha256sum` (GNU's or busybox's) or `shasum`. It finds the latest
release, downloads its `SHA256SUMS` and checks every file against it before unpacking anything. The whole script is one function called on its last line, so a
download that stops halfway runs nothing.

On an x86_64 television it uses the prebuilt programs when they fit: the release was built with
Qt 6.8.3, and the television's Qt must be that or newer. Before any of them is run, the files are
read and compared with the system: processor, C library, loader, every library they need and every
version they need from it (`packaging/fits.awk`; it needs `awk` and `od`, no Python). Only then are
they started once (`plasma-ambient-service --self-check`). When they do not fit, and on other
machines, the release's source is built instead. That needs CMake, make or Ninja, a C++ compiler and
the development files of Qt 6 (Base, Declarative, Wayland) and Wayland. On KDE neon:

```sh
sudo apt install cmake g++ make qt6-base-dev qt6-declarative-dev qt6-wayland-dev libwayland-dev
```

If they are missing, or the build fails, the installer says so and changes nothing that was
installed before. It prints this command in the words of the package manager it finds (apt, DNF,
Zypper, apk, pacman, XBPS, Portage, Nix), or the projects' addresses when it finds none. It never
runs it.

Options, passed to `get.sh` after `sh -s --`:

| Option | Effect |
| --- | --- |
| `--no-auto-update` | Turn the nightly update off. Without it, only a first installation turns it on: a second one, by hand or by the suite, leaves a nightly update that is switched off as it is. Where nothing can run the update yet, it is remembered (`no-auto-update` in the data folder) for an installation that finds something that can. |
| `--stage-only` | Download and check a release, but keep running the current one. A build from source is as gentle as an update's (see [Updates](#updates)). |
| `--uninstall` | Remove Plasma Ambient (see below). |

`PLASMA_AMBIENT_VERSION=v1.2.3` installs that release instead of the latest.

```sh
curl -fsSL https://github.com/Plasma-Bigscreen-Suite/plasma-ambient/releases/latest/download/get.sh | sh -s -- --no-auto-update
```

### Without systemd

Ambient's services are run by systemd's user manager where one answers. Where none does, the suite's
command runs them if it is installed (`bigscreen-suite service`). Install the suite first, or let it
install Ambient:

```sh
curl -fsSL https://github.com/Plasma-Bigscreen-Suite/plasma-bigscreen-suite/releases/latest/download/get.sh | sh
```

Without either, Ambient is installed without its services, and the installer says so and how to start
and update it by hand. An installation keeps what it has: one that systemd runs is never taken from it
because a shell (in a container, over ssh) does not reach the user manager.

How the installer decides, in this order:

1. `~/.config/systemd/user/plasma-ambient.service` exists: systemd, whatever the suite found out.
   When the suite names something else in `BIGSCREEN_SERVICE_BACKEND`, the installer refuses and
   changes nothing, unless you asked for the move (below).
2. `BIGSCREEN_SERVICE_BACKEND`, which the suite sets when it runs the installer: `systemd-user`,
   `none`, or anything else for "the suite does it".
3. `services.json` exists and the suite knows the service: the suite.
4. `systemctl --user show-environment` succeeds: systemd.
5. `bigscreen-suite service status` gives an answer: the suite.
6. Otherwise nothing runs the services.

A switch to another release (`--activate`, which the updater uses) does not decide again: unit files
mean systemd, and else `services.json` says in `backend` whether the suite runs the services (`suite`)
or nobody does (`none`).

To take the services from systemd on purpose, say so to the suite:
`BIGSCREEN_SUITE_SERVICE_BACKEND=auto bigscreen-suite install`, or the exact name of what shall run
them instead of `auto` (`none` only by its name). The units are disabled before they are removed.

Off systemd no unit and no D-Bus activation file is written. `~/.local/share/plasma-ambient/services.json`
describes the services instead (the suite's `docs/contracts.md`, section 19); it is also how the
programs know that systemd does not run them. The suite may name a prebuilt archive it has checked in
`BIGSCREEN_ARTIFACT`; `get.sh` checks it against `SHA256SUMS` again and uses it instead of a download.

## What goes where

```
~/.local/share/plasma-ambient/releases/<version>/   the programs; the current and the previous release
~/.local/share/plasma-ambient/current               link to the release in use
~/.local/bin/plasma-ambient                         the command line
~/.local/share/plasma-ambient/requirements.json     what this release needs, for the suite's doctor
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

Where the released programs do not fit the system and the tools to build it are installed, the update
builds the release from source by itself, at night too, after checking the source against
`SHA256SUMS`. It uses half of the processors (four at most) at the lowest priority (`nice -n 19`) and
gives up after two hours. A release that was built here says so as long as it is installed: in the
settings window ("built here"), in the record of every check, with the reason, and as `built_here` in
`plasma-ambient state`.

Without the tools nothing is switched, and the record says what to install; the next night looks
again, once. With them, a build that fails is not tried again every night: the reason stays in the
record (and in `build-failed` beside it; the settings window shows what fits on its card) until a
newer release comes, or until you choose "Update now" or run `plasma-ambient update` in a terminal.

While a release waits, the service also starts the update when the computer wakes from suspend and
when something that was asked for stops showing (at most once in ten minutes), so it is switched to
at the first of these moments. A failed try because the network is not up is made again, up to four
times in the hour; one that found that the release cannot be used here is not.

What the last run did is kept in `~/.local/share/plasma-ambient/update-state.json` (when it ran,
what it found, and the release waiting and why). The settings window's Advanced section shows it,
turns the nightly update on and off, and has "Update now".

`plasma-ambient update` does the same at once. `--no-auto-update` leaves the timer off, and with it
every automatic update (the session start, the wake and the end of a session too). Switched off, there
or in the settings window or with `systemctl --user disable --now plasma-ambient-update.timer`, it stays
off: no update, no way back from one and no second installation turns it on. Turn it on
in the settings window or with `systemctl --user enable --now plasma-ambient-update.timer` (without
systemd: `bigscreen-suite service auto-update plasma-ambient-update.timer on`).

Without systemd the update is the same, and the suite runs it at the same times. A release that is
installed while nobody is logged in starts at the next login; until then it cannot be checked, so it
is kept. That takes the suite's word: when the suite does not answer, the release has to, or the
previous one comes back.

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
