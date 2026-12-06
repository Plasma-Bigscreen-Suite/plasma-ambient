# Settings

## On the television

Open **Ambient Settings** from the application list (or run `plasma-ambient settings`). Opening it
again brings the open window to the front. It does not open while the session is locked, and it
closes when the session locks.

The window is made for the remote: Up, Down, Left, Right, OK and Back are all it needs. At the
top a status card shows the version, whether Ambient runs (or is showing pictures), whether the
Home Assistant bridge (`bigscreen-bridge`) runs, whether Immich answers, and how much space the
downloaded pictures take. Below it the sections are on the left and the selected section's
settings on the right, each with a one-line explanation; for Pictures and On screen a small
preview shows the screen with the current clock, date, song and edge margin. A line above the
bottom bar shows the last result ("Saved", or why a value was refused), and the bar says what the
keys do on the focused row and what its default is.

- In the sections: Up and Down choose, Right or OK opens the section, Back closes the window.
- On a setting: Left and Right change it at once (held down, numbers move faster; on an on/off
  setting Left is off and Right is on); OK switches an on/off setting, or opens the list of all
  values, whose first item is "Default: ..."; Back (or Left on a row without a value) goes back to
  the sections.
- A list (music players, ignored keep-awake apps) opens on "Add…", followed by its entries and
  "Remove all"; OK on an entry removes it, "Default: ..." puts the default list back.
- Albums, people and tags open the server's list: OK marks or unmarks, Back saves; "Default: ..."
  clears the choice.
- Text (the Immich address and key, dates, list entries) is typed with the on-screen keyboard;
  OK saves, Back leaves without saving. The API key is shown as dots while typed and never again
  afterwards (the row says "Saved").
- Removing list entries, clearing the cache, resetting all settings and forgetting Immich ask
  first; the cursor starts on "Cancel", and Back cancels too.

Every change is saved at once and applies without a restart.

| Section | Row | Setting | Values |
| --- | --- | --- | --- |
| General | Preview now | | Starts Ambient now; any key ends it and the settings come back |
| General | Start when idle | `enabled` | On (default), Off. Off still allows `plasma-ambient start`. |
| General | Start after | `idle_timeout` | 30 seconds to 24 hours without input, default 5 minutes |
| General | Keep-awake requests | `idle_source` | Respected (default): an application asking the screen to stay on keeps Ambient away. Ignored: only input counts. |
| General | Paused video waits | `paused_video_timeout` | Not at all to 24 hours, default 5 minutes: how long a paused video keeps Ambient away |
| Pictures | Pictures from | `source` | Scenic collections (default), Immich |
| Pictures | Collection | `collection` | Everything (default), Mountains & national parks, Cities & architecture, Oceans & coastlines, Forests, Earth & space, Landmarks, Seasonal |
| Pictures | Motion style | `style` | Ken Burns (default), Pan, Cross-fade, Still |
| Pictures | Each picture for | `interval` | 5 seconds to 1 hour, default 45 seconds |
| On screen | Clock, Date, Playing song | `show_clock`, `show_date`, `show_music` | On (default), Off |
| On screen | Movement | `motion` | Full (default), Reduced, None; also the settings window's own animations |
| On screen | Edge margin | `overscan` | 0 to 10 %, default 5: keeps the clock and credits clear of the screen's edges; the settings window follows it |
| Immich | Immich server | | The address of your Immich server, for example `https://photos.example.org` |
| Immich | Immich API key | | Entered here only; never shown again |
| Immich | Test connection | | Says whether the server answers and which permission the key lacks |
| Immich | Albums | `albums` | Up to 50 albums, listed by the server; none means all photos |
| Immich | People | `people` | Up to 20 people, listed by the server; none means anyone |
| Immich | With several people | `people_match` | Any of them (default), All of them |
| Immich | Tags | `tags` | Up to 20 tags, listed by the server (needs `tag.read`); none means any |
| Immich | Favourites only | `favorites` | Off (default), On |
| Immich | Taken after, Taken before | `taken_after`, `taken_before` | A date such as 2024-06-30, or any date (default) |
| Immich | Show | `media` | Photos (default), Videos, Photos and videos |
| Immich | Share photo details | `expose_photo_details` | Off (default), On: whether `state` (and so Home Assistant) shows an Immich photo's title and place |
| Immich | Forget Immich | | Deletes the address and the key; the pictures become scenic again |
| Advanced | Nightly update | | On (as the installer leaves it, unless `--no-auto-update`), Off: the update timer; see [install.md](install.md#updates). A card beside the rows shows the installed release, a release waiting to be switched to and why, and the last check. |
| Advanced | Update now | | Looks for a newer release now, or switches to the one waiting |
| Advanced | Space for pictures | `cache_limit_mb` | 64 MB to 64 GB, default 1 GB |
| Advanced | Music players | `music_players` | MPRIS players (the part after `org.mpris.MediaPlayer2.`) that play music, added one at a time. Music does not keep Ambient away; every other player counts as video. |
| Advanced | Ignored keep-awake apps | `ignored_inhibitors` | Applications whose "do not sleep" requests are ignored, added one at a time; default `org.kde.plasmashell` |
| Advanced | Clear cache | | Deletes the downloaded pictures; new ones are fetched while Ambient runs |
| Advanced | Reset all settings | | Every setting back to its default; the Immich address and key stay |

The Immich rows matter only with "Pictures from: Immich". See [immich.md](immich.md).

`plasma-ambient-service --screenshot DIR` draws every section and one page of each kind into
`DIR` as 1920x1080 pictures, off screen and with a fresh configuration (nothing of yours is read
or changed).

## From the command line, links and Home Assistant

`plasma-ambient configure KEY=VALUE...`, the link `plasma-ambient://configure?KEY=VALUE&...` and the
suite's bridge accept the keys in the table above (in seconds, megabytes and percent; tags as
Immich tag ids; dates as `YYYY-MM-DD` or `none`), except `idle_source`, `music_players` and
`ignored_inhibitors`, which only the television sets.

Lists are comma separated (`albums=ID,ID`; `albums=` clears the list). Booleans are `true` and
`false`. A value out of range is refused with `invalid_request` and nothing changes.

The Immich address and key cannot be set this way, only on the television.

## In the settings file

`~/.config/plasma-ambient/settings.json` holds all of the above (`idle_source` is
`honour_inhibitors` or `input_only`). The service reads the file when it starts and writes it on
every change; nothing has to be edited by hand. The Immich address and key are kept apart in
`secrets.json` in the same folder, readable by you only.
