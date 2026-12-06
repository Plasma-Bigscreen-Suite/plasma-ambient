# Settings

## On the television

Open **Ambient Settings** from the application list (or run `plasma-ambient settings`). It is one
list: Up and Down move, Left and Right change a value, OK opens a list to pick from or a text
field, Back goes one step back and closes the window at the top. Changes are saved at once. The
window does not open while the session is locked, and it closes when the session locks.

| Row | Setting | Values |
| --- | --- | --- |
| Start when idle | `enabled` | On (default), Off. Off still allows `plasma-ambient start`. |
| Pictures from | `source` | Scenic collections (default), Immich |
| Collection | `collection` | Everything (default), Mountains & national parks, Cities & architecture, Oceans & coastlines, Forests, Earth & space, Landmarks, Seasonal |
| Motion style | `style` | Ken Burns (default), Pan, Crossfade, Still |
| Each picture for | `interval` | 5 to 3600 seconds, default 45 |
| Start after | `idle_timeout` | 30 to 86400 seconds without input, default 300 |
| Clock, Date, Playing song | `show_clock`, `show_date`, `show_music` | On (default), Off |
| Movement | `motion` | Full (default), Reduced, None |
| Space for pictures | `cache_limit_mb` | 64 to 65536 MB, default 1024 |
| Immich server | | The address of your Immich server, for example `https://photos.example.org` |
| Immich API key | | Entered here only; shown as dots and never read back |
| Test connection | | Says whether the server answers and which permission the key lacks |
| Albums | `albums` | Up to 50 albums; none means all photos |
| People | `people` | Up to 20 people; none means anyone |
| With several people | `people_match` | Any of them (default), All of them |
| Favourites only | `favorites` | Off (default), On |
| Show | `media` | Photos (default), Videos, Photos and videos |

The Immich rows matter only with "Pictures from: Immich". See [immich.md](immich.md).

## From the command line, links and Home Assistant

`plasma-ambient configure KEY=VALUE...`, the link `plasma-ambient://configure?KEY=VALUE&...` and the
suite's bridge accept the keys in the table above, plus:

| Key | Values |
| --- | --- |
| `tags` | Up to 20 Immich tag ids; a photo with any of them matches |
| `taken_after`, `taken_before` | Dates as `YYYY-MM-DD`, or `none` |
| `paused_video_timeout` | 0 to 86400 seconds, default 300: how long a paused video keeps blocking Ambient |
| `expose_photo_details` | `true` or `false` (default): whether `state` shows an Immich photo's title and place |
| `overscan` | 0 to 10 percent, default 5: keeps the clock and credits clear of the screen's edges |

Lists are comma separated (`albums=ID,ID`; `albums=` clears the list). Booleans are `true` and
`false`. A value out of range is refused with `invalid_request` and nothing changes.

The Immich address and key cannot be set this way, only on the television.

## In the settings file

`~/.config/plasma-ambient/settings.json` holds all of the above and three keys that only the file
sets. The service reads the file when it starts.

| Key | Default | Meaning |
| --- | --- | --- |
| `music_players` | `sendspin`, `spotify`, `mpd`, `music`, `elisa`, `strawberry`, `amberol`, `rhythmbox`, `lollypop`, `audacious`, `cantata`, `navidrome`, `plexamp` | MPRIS players (the part after `org.mpris.MediaPlayer2.`) that play music. Music does not stop Ambient; every other player counts as video. |
| `ignored_inhibitors` | `org.kde.plasmashell` | Applications whose "do not sleep" requests do not keep Ambient from starting |
| `idle_source` | `honour_inhibitors` | `input_only` starts Ambient after the timeout even while an application asks the screen to stay on |
