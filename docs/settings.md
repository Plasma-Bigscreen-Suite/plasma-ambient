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
preview shows the screen with the current clock, date, song and edge margin, and where the text
goes and in what colour as burn-in protection moves it (it steps to the next place every 3
seconds). A line above the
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
- Text (the Immich address and key, dates, list entries) is typed into a text entry: the text
  field and, under it, **Save**, **Clear** (for the address and dates, where empty means "no
  server" or "any date") and **Cancel**.
  - The field has the focus when the entry opens, and the on-screen keyboard stays closed: a
    keyboard plugged into the television types straight into the field.
  - OK on the field opens the on-screen keyboard; Back closes it again and stays in the entry.
    While it is open, the entry, the message line and the hint bar move above it.
  - Down (or Tab) goes to the buttons, Left and Right move between them, Up returns to the field.
    OK on Save saves through the same checks as `configure`; a refused text is explained on the
    message line and the entry stays open. Clear empties the field (nothing is saved until Save).
    Cancel, or Back, leaves without saving.
  - On the field, Left and Right move the caret and Backspace deletes; they never leave the field.
  - Enter (on a keyboard or on the on-screen keyboard) saves once the text has changed since the
    field got the focus (or since the last refusal); on an unchanged text it opens or closes the
    on-screen keyboard, like OK. A remote's OK arrives as Enter or as Select, so the same button
    opens the keyboard on a fresh field and saves what was typed. Escape closes the on-screen
    keyboard first, then leaves.
  - While the on-screen keyboard is open, a remote's arrows and OK move and press its keys; its
    own Enter saves.
  - The API key is shown as dots while typed, never put into the field and never shown again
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
| Pictures | Picture quality | `min_resolution` | Any (default, `any`), HD or better (`hd`), 4K or better (`4k`), At least this screen (`screen`): leaves out pictures smaller than that; see [Picture quality](#picture-quality) |
| Pictures | Motion style | `style` | Aerial (default, the value is `kenburns`), Pan, Cross-fade, Still. Aerial: the picture never stands still. A panorama (or a picture much taller than the screen) travels along its long side from one end to the other; any other picture drifts slowly from one corner towards the opposite one while it zooms gently in or out (between 9.6 and 16 %). The move lasts as long as the picture shows, at a steady pace of at most 40 pixels a second at 1080p, and the next picture fades in while both keep moving. |
| Pictures | Each picture for | `interval` | 5 seconds to 1 hour, default 45 seconds |
| On screen | Clock, Date, Playing song | `show_clock`, `show_date`, `show_music` | On (default), Off |
| On screen | Movement | `motion` | Full (default), Reduced, None; also the settings window's own animations |
| On screen | Edge margin | `overscan` | 0 to 10 %, default 5: keeps the clock and credits clear of the screen's edges; the settings window follows it |
| On screen | Burn-in protection | `burn_in_protection` | Off, Standard (default), Strong; sets the three rows below (see [Burn-in protection](#burn-in-protection)) |
| On screen | Clock position | `clock_position` | Moving (default), or a fixed place: `top_left`, `top`, `top_right`, `right`, `bottom_right`, `bottom`, `bottom_left`, `left` |
| On screen | Text colour | `text_color` | White (the original look), Shifting (default), Dim (for OLED screens) |
| On screen | Move at least every | `relocate_minutes` | 1 to 60 minutes, default 5 |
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

## Picture quality

`min_resolution` leaves out pictures that would look soft on a large screen. It judges the pixel
size of the file that is shown, never a smaller preview of it, either way round, with 2 % to
spare on each side:

| Value | Shown | For example |
| --- | --- | --- |
| `any` (default) | every picture | |
| `hd` | long side at least 1920 and short side at least 1080 | 1920x1080, 1080x1920, 4032x3024 |
| `4k` | long side at least 3840 and short side at least 2160 | 3840x2160, 2160x3840, 6000x4000, 3840x2140 |
| `screen` | at least the screen's own pixel size, as the screen stands | 3840x2160 and larger on a 4K television |

- **Portrait pictures** count by their sides, whichever way round: a 2160x3840 picture is "4K",
  though on a landscape screen it is enlarged to fill the width (Aerial moves along it). With
  `screen` it is compared as the screen stands, so it has to be as wide as the screen too.
- **Slightly under** is allowed by 2 %: 3840x2140 (a 4K picture cropped by a few rows) counts as
  4K. A 4000x1800 panorama does not: its short side would be enlarged by a fifth.
- **At least this screen** is the screen's size in pixels: its size times its scale, so a 4K
  television at 225 % is 3840x2160. When the screen changes (another output, another
  resolution) the pictures are judged again. Until the screen is known, 1920x1080.

Where the size comes from:

- **Immich** reports each photo's size; a photo too small is never downloaded. With anything but
  `any` (or on a screen larger than 1440 pixels), Ambient asks Immich for the full-size photo,
  which Immich gives as the original for JPEG, PNG, WebP, AVIF, GIF and BMP files (and as its
  1440-pixel preview for others, such as HEIC and RAW). The original needs the key's
  `asset.download` permission; without it Ambient falls back to the preview, which is then
  measured like any other file (and is too small for `4k`).
- **Wikimedia Commons** reports each picture's size. Ambient downloads a 3840-pixel wide copy;
  when only the original is large enough (a wide panorama whose copy is too short) and it is at
  most 40 MB, the original is downloaded instead.
- **NASA** does not say; with anything but `any` Ambient downloads the original rather than the
  large copy, and measures it.
- **Downloaded files** are measured from their header (no decoding). A picture whose size cannot
  be read counts as "unknown size" and is shown only with `any`.
- **Videos** are left alone: their size is not known before they are downloaded, and they always
  count as good enough.

Pictures already downloaded stay in the cache, so going back to `any` shows them again at once.
Larger pictures take more space: the cache (`cache_limit_mb`) holds fewer of them.

**Never a blank screen.** When fewer than 3 of the downloaded pictures are good enough, all of
them show until better ones arrive, and the Picture quality row says so ("No kept pictures are
4K or better yet; showing all", or "Only 2 kept pictures are ..."); otherwise it says how many are
("7 of 10 kept pictures are 4K or better"). With nothing downloaded yet, the fallback gradient
shows as before. `plasma-ambient state` shows `min_resolution` and the counts:

```json
"pictures": { "total": 10, "eligible": 7, "too_small": 2, "unknown_size": 1, "showing_all": false }
```

`total` counts the downloaded pictures and videos of the chosen source; `eligible` those good
enough (videos always are); `showing_all` is true while all show because too few are.

## Burn-in protection

What Ambient draws over the pictures (the clock, the date, the playing song with its progress
line, and the picture's title and credit) could otherwise sit at the same place for hours.
Burn-in protection keeps it moving:

- **It moves.** With `clock_position` = `moving`, the clock block goes to another place at every
  new picture: one of the four corners or the middle of an edge, inside the edge margin. The title
  and credit take the other side of the screen: top and bottom swap, and when the clock is in the
  middle of the left or right edge the credits go to the far corner of the other side (bottom
  right, top left), so the two never meet. The clock never goes back to any of its last five
  places, and never to a place that would leave the credits where they are, so over an hour it
  visits at least six of the eight places and no place holds it for more than a sixth of the time.
  Of the places left, Ambient reads a small copy of each photo and picks the one where both blocks
  sit over the darkest and calmest part of it; of places that are about as good, and when it
  cannot read the picture (a video, the fallback screen), it takes the one left alone longest.
  However long `interval` is, the text moves at least every `relocate_minutes` minutes, also over
  the fallback screen when there are no pictures.
- **It drifts.** Between moves the text drifts slowly and without stopping, by up to 24 pixels
  (48 with Strong) at 1080p, on the same path as the minutes go by.
- **It changes colour.** `text_color` = `shifting` changes the text to another soft tint and
  brightness at every move, while it is out of sight: warm white, pale blue, pale green, amber,
  lavender and grey. `dim` is a warm grey at about 60 % brightness. `white` is the original look.
- **It stays readable.** The shade behind the text gets as dark as the photo behind it needs: the
  main lines keep a contrast of at least 4.5:1 and the fainter lines 3:1 (the WCAG AA levels)
  against the brightest part of the photo behind them, as Ambient estimates it; it is never
  lighter than the original 35 %.

| Level | `clock_position` | `text_color` | `relocate_minutes` | Drift | Also |
| --- | --- | --- | --- | --- | --- |
| Off | `bottom_right` | `white` | 5 | none | the original look: the clock bottom right, the credits top right |
| Standard (default) | `moving` | `shifting` | 5 | 24 px | |
| Strong | `moving` | `dim` | 2 | 48 px | the text is hidden for the last quarter of each stay (of each picture, or of each `relocate_minutes`, whichever is shorter) |

Choosing a level sets the three keys it stands for; change them afterwards to fine-tune (the
level stays as chosen and still decides the drift and the hiding). In `configure`, a key given
together with the level wins over the level's value.

With **Movement** (`motion`) at Reduced or None the protection stays on: the text still moves at
every picture and every `relocate_minutes`, but as a cut (it is gone in one frame and back in
the other place in the next) and without the drift, and the colour changes with it. With Full,
the text fades out, moves and fades back in.

Nothing else Ambient shows stands still: the fallback screen (shown when there are no pictures)
is a gradient whose colours change all the time, a video plays and loops (and pauses only while
the screen is off), and the song's progress line moves with the clock block. There is no logo.

### Your own aerial videos

Ambient ships no videos. To show aerial-style footage of your own, put the videos in Immich (an
album of them, for example), then set **Pictures from** to Immich, **Albums** to that album and
**Show** to Videos (or Photos and videos). Videos play muted and loop for the picture's time;
they are shown as they are, with no pan or zoom.

`plasma-ambient-service --screenshot DIR` draws every section and one page of each kind into
`DIR` as 1920x1080 pictures, off screen and with a fresh configuration (nothing of yours is read
or changed).

## From the command line, links and Home Assistant

`plasma-ambient configure KEY=VALUE...`, the link `plasma-ambient://configure?KEY=VALUE&...` and the
suite's bridge accept the keys in the table above (in seconds, minutes for `relocate_minutes`,
megabytes and percent; tags as
Immich tag ids; dates as `YYYY-MM-DD` or `none`), except `idle_source`, `music_players` and
`ignored_inhibitors`, which only the television sets. The burn-in keys (`burn_in_protection`,
`clock_position`, `text_color`, `relocate_minutes`) work from the command line and links; the
bridge checks the keys it forwards against its own list, which does not have them yet.
`plasma-ambient state` shows them too, after the keys of the suite's contract. The same goes for
`min_resolution` (`plasma-ambient configure min_resolution=4k`,
`plasma-ambient://configure?min_resolution=screen`), which `state` shows with `pictures`.

Lists are comma separated (`albums=ID,ID`; `albums=` clears the list). Booleans are `true` and
`false`. A value out of range is refused with `invalid_request` and nothing changes.

The Immich address and key cannot be set this way, only on the television.

## In the settings file

`~/.config/plasma-ambient/settings.json` holds all of the above (`idle_source` is
`honour_inhibitors` or `input_only`). The service reads the file when it starts and writes it on
every change; nothing has to be edited by hand. The Immich address and key are kept apart in
`secrets.json` in the same folder, readable by you only.
