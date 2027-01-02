# Plasma Ambient: notes for agents

A screensaver and photo frame for Plasma Bigscreen televisions: scenic pictures (Wikimedia
Commons, NASA) or Immich photos with a clock and the playing song, started when the user is idle.
It is driven over D-Bus (`org.bigscreen.Ambient`), the `plasma-ambient` command line and
`plasma-ambient://` links. The interface is the suite's contract (`plasma-bigscreen-suite`,
`docs/contracts.md`, sections 1, 3 and 9).

## Rules

- Use conventional commit messages (`feat:`, `fix:`, `docs:` ...); they drive releases.
- Never name the tools or assistants used to write the code in commits, pull requests, code or
  docs. Do not add `Co-Authored-By` lines or "Generated with" lines.
- Third-party actions are pinned to a full commit SHA and run on node24.
- Reporting stays read-only: report jobs read and comment, they never change the repository.
- Build and test in the television's build directory (`~/src/bigscreen-suite/plasma-ambient`,
  synced from a checkout), never on a development Mac. Never run the service, the command line or
  the installer against the live desktop session: tests use `dbus-run-session`,
  `QT_QPA_PLATFORM=offscreen` and private `HOME` and XDG folders.
- C++20 and Qt >= 6.8 (the televisions run KDE neon's Qt, 6.12 today). No KDE Frameworks, no
  private Qt API (`ci/package.sh` checks), no `QNativeInterface` lookups whose revision differs
  between Qt minors (the release is built with Qt 6.8.3 and runs on newer Qt).
- Wayland is spoken only in `src/service/waylandidlenotifier.cpp`, through
  `QWaylandClientExtensionTemplate`.
- No logic in QML: views show what `ViewBridge` and `SettingsController` expose.
- Nothing spawns a process except the updater (`src/cli/updater.cpp`), the installer scripts, and,
  only where systemd does not run the services, `src/service/updateunits.cpp` (`bigscreen-suite
  service`). What runs the services is behind `UpdateUnits`; nothing else asks systemd or the suite.
- On systemd the installer writes and calls what release 0.8.0 did (`tests/fixtures/systemd-0.8.0.json`,
  recorded from it; `tests/portable/test_systemd_unchanged.py`, which also lists what is different on purpose).
  Change that on purpose only.
- What runs the services of an installation stays: unit files mean systemd, whatever the suite or the
  environment says, until the person asks for the move. What nobody could find out is never good news
  (`startsLater` in `updater.cpp`).
- Only an installation from nothing turns the nightly update on (`switched_off` in `install.sh`). A
  release that fails to build is recorded in `build-failed` and left alone by the nightly runs; missing
  tools are no failed build. An update builds with `nice` and at most half of the processors.
- A prebuilt program is run only after `packaging/fits.awk` has read it and found that it fits.
  `get.sh`, `install.sh` and `fits.awk` need a POSIX shell, awk and od, curl, tar and sha256sum or
  shasum, with the options busybox has; no Python. No script asks for a distribution's name.
- The Immich key is never logged, never returned over D-Bus and never settable from D-Bus, the
  command line or a link. URLs are redacted in logs (`redactUrl`). TLS verification stays on.
- Scenic pictures come only from Commons and NASA with a licence on the allow-list
  (`src/core/licence.cpp`) and a visible credit. No Unsplash, no Pexels, no bundled pictures.
- Motion scenery comes only from the catalogue `data/scenery.json` (Commons files, checked on
  their pages, with the date in `verified`). It is streamed through memory (`StreamRelay`) and
  never written to disk, except as an offline copy the viewer asks for in the settings window
  (`OfflineStore`, its own folder and limits, apart from the cache). Nothing from D-Bus, the
  command line or a link downloads footage or picks the scene.
- Test hooks (`PLASMA_AMBIENT_IDLE_FIFO`) build only with `AMBIENT_TEST_HOOKS=ON`; releases are
  built without, and `ci/package.sh` fails if one is found.
- A test that starts a compositor does so only through `tests/integration/test_idle_compositor.sh`,
  which gives it fresh `HOME`, `XDG_RUNTIME_DIR` and XDG folders and refuses to start otherwise, or
  in a container of its own (`tests/platforms/run.sh`).
- Coverage is 100% of `src/`, combined over the unit, component and integration levels. There are
  no exclusions; if one is ever needed it goes in `ci/gcovr.cfg` with its reason.
- Every merge to `main` is released and installed unattended on televisions by the nightly update.
  Settings (`~/.config/plasma-ambient/settings.json`) and the on-disk layout stay backward
  compatible. Keep `install.sh`'s `--stage-only`, `--activate` and `--from`, the `current` link and
  `releases/<version>` forever: an older updater drives a newer installer.
- Required CI and releases never contact KDE neon's servers (lint's `forbid-hosts`).
  Lint, the test levels, the contract kit and the package's installation run in Fedora 45, on its
  Qt and KWin; the release build and the tests on Qt 6.8.3 run in ubuntu:24.04 with the Qt SDK.
  The package is built there, never in Fedora: the televisions are based on Ubuntu 24.04, and
  `elf-floor` in `package.yml` fails on a program that needs anything newer.
- Only `.github/workflows/neon-live.yml` (scheduled and by hand, not required) uses the live KDE
  neon archive: it installs the package and runs every test level on the Qt and KWin the
  televisions really get. When the archive is down it says so and fails; look at it after a change
  that could behave differently between Qt versions.
- `.github/workflows/neon-outage.yml` (monthly and by hand) runs the jobs of `ci.yml` that the
  report needs with neon's servers out of reach. A change of such a job is made in both
  (`tests/unit/test_outage_drill.py`). The shared workflow cuts the hosts off in the containers and
  image builds a test starts, too.
- Tests of a level run side by side (`ctest --parallel` in `ci/run-level.sh`): a test uses its own
  bus, an ephemeral port and a temporary folder, and never writes a file that something may be
  reading. One that needs the machine to itself is `RUN_SERIAL`.
- The test jobs compile through ccache, saved by `main`'s runs only. The jobs that build and
  install a release never use a cache or another job's files (lint's workflow policy). The platform
  tests build one commit many times and have a ccache of their own, which begins empty and ends with
  the container (`tests/platforms/run.sh`). The monthly run does without `main`'s cache; by hand:
  `gh workflow run ci.yml -f drill=cold-caches`.
- The CI containers are pinned by digest and the KDE neon archive key by checksum
  (`ci/neon-live.sh`, `ci/neon-archive-keyring.asc`). They are refreshed by hand.

## Layout

- `src/core`: logic without I/O (settings, protocol, policy, playlist, scenic and Immich request
  building and parsing, licences, motion). Unit tests.
- `src/service`: the D-Bus service, the watchers (idle, lock, inhibitions, Glance, Assist, MPRIS),
  the client of the bridge's media interruptions (only for a requested session, never for an idle
  start), the slideshow, the HTTP, scenic and Immich clients, the cache, the window and the settings
  window. Component tests with fakes on a private bus.
- `src/cli`: the command line, link handler and updater.
- `qml`: the views, compiled into the service.
- `packaging`: `install.sh`, `get.sh`, `fits.awk` (do prebuilt programs fit this system),
  `services.json.in` (the services where systemd does not run them), `capabilities.toml` (what
  building needs, by package manager), `requirements.json` (what Ambient needs, for the suite's
  `doctor`; complete, because the suite then ignores its own), the systemd user units, the D-Bus activation file and the
  desktop files.
- `tests/{unit,component,integration}`, `tests/support` (fakes, `StubHome`), `tests/fixtures`
  (recorded Commons and NASA answers, Immich answers written from its OpenAPI schema, installer
  stubs).
- `tests/portable`: the installer scripts where something of a television is missing, in Python with
  its standard library only; they are component tests and also run by themselves.
- `tests/platforms`: a whole life of the release files in containers of their own: Fedora with
  systemd, Alpine, and a system nobody described (`run.sh`; it needs docker).
- `ci`: setup, per-level runs, the contract kit, packaging and its verification, tool pins.
  `artifacts.py` makes the release's `artifacts.json` from the built files and has the suite's own
  code (`suite.txt`) check it, `services.json`, `requirements.json` and
  `capabilities.toml`.

## Commands

```sh
cmake -S . -B build -DAMBIENT_COVERAGE=ON -DAMBIENT_TEST_HOOKS=ON -DAMBIENT_WERROR=ON
cmake --build build -j"$(nproc)"
ctest --test-dir build -L unit|component|integration --output-on-failure
sh ci/run-level.sh integration        # what CI runs, with coverage
sh ci/run-level.sh contract           # the suite's contract kit against the service
sh ci/qmllint.sh
sh ci/package.sh 0.0.0                # release files (needs the Qt 6.8.3 SDK, ci/setup.sh sdk)
```

## Changes needed outside this repository

- [ ] `shreyasajj/ci`'s `scripts/setup_repo.py Plasma-Bigscreen-Suite/plasma-ambient --codeql advanced --apply`
      (the repository has its own `codeql.yml`).
- [ ] By hand on a television: see the manual checks in the pull request that added this file.
- [ ] Motion scenery: `bigscreen-bridge` adds `scenery` (`photos` | `motion`) to the keys its
      `ambient_configure` checks; the Home Assistant integration offers it and reads
      `get_state.footage`; the suite's `docs/contracts.md` (section 3) lists `scenery` and
      `footage`. Checks on a television: `docs/scenery.md`.
