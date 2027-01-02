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
- Scene opens the list of scenes (Up and Down, OK opens a scene, Back returns to the row). A
  scene's page has Preview (OK on the playing preview chooses the scene, Back returns to the list
  without choosing), Use this scene, and Download for offline use, Cancel download or Remove
  download: see [scenery.md](scenery.md).
- Removing list entries, removing a downloaded scene, clearing the cache, resetting all settings
  and forgetting Immich ask first; the cursor starts on "Cancel", and Back cancels too.

Every change is saved at once and applies without a restart.

| Section | Row | Setting | Values |
| --- | --- | --- | --- |
| General | Preview now | | Starts Ambient now; any key ends it and the settings come back |
| General | Start when idle | `enabled` | On (default), Off. Off still allows `plasma-ambient start`. |
| General | Start after | `idle_timeout` | 30 seconds to 24 hours without input, default 5 minutes; counted again from the end of whatever kept Ambient away (a playing video, a keep-awake request, Glance, Assist) |
| General | Keep-awake requests | `idle_source` | Respected (default): an application asking the screen to stay on keeps Ambient away. Ignored: only input counts. |
| General | Paused video waits | `paused_video_timeout` | Not at all to 24 hours, default 5 minutes: how long a paused video keeps Ambient away; the idle time counts from the pause, so Ambient comes after the longer of the two |
| Pictures | Pictures from | `source` | Scenic collections (default), Immich |
| Pictures | Scenery | `scenery` | Photos (default, `photos`), Moving footage (`motion`): silent footage of shores, streams and waterfalls streamed from Wikimedia Commons instead of the photos; see [scenery.md](scenery.md) |
| Pictures | Scene | `scene` | The scene of the footage, chosen in the list of scenes (with thumbnails, a preview, and Download for offline use); none chosen means the first one. Only the television sets it. |
| Pictures | Collection | `collection` | Everything (default), Mountains & national parks, Cities & architecture, Oceans & coastlines, Forests, Earth & space, Landmarks, Seasonal |
| Pictures | Picture quality | `min_resolution` | Any (default, `any`), HD or better (`hd`), 4K or better (`4k`), At least this screen (`screen`): leaves out pictures smaller than that; see [Picture quality](#picture-quality) |
| Pictures | Pictures to show | `picture_shape` | All (default, `any`), Panoramas only (`panorama`); see [Panoramas](#panoramas) |
| Pictures | Motion style | `style` | Aerial (default, the value is `kenburns`), Pan, Cross-fade, Still, Pan panoramas only (`panorama`: a panorama travels as in Aerial, every other picture stands still as in Still; see [Panoramas](#panoramas)). Aerial: the picture never stands still. A panorama (or a picture much taller than the screen) travels along its long side from one end to the other; any other picture drifts slowly from one corner towards the opposite one while it zooms gently in or out (between 9.6 and 16 %). The move lasts as long as the picture shows, at a steady pace of at most 40 pixels a second at 1080p, and the next picture fades in while both keep moving. |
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
| Advanced | Nightly update | | On (as the installer leaves it, unless `--no-auto-update`), Off: the update timer; see [install.md](install.md#updates). A card beside the rows shows the installed release ("built here" when it was built on this computer), a release waiting to be switched to and why, and the last check. |
| Advanced | Update now | | Looks for a newer release now, or switches to the one waiting. A release whose build failed here is built again |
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
  4K. A 4000x1800 picture does not: its short side would be enlarged by a fifth.
- **Panoramas** fill the screen's height and travel along their width, so their height decides:
  with `4k` an 11000x2160 panorama shows, an 8000x2000 one does not (it would be enlarged by
  8 %), however wide. With `screen` the same holds against the screen's height.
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

**Never a blank screen.** When fewer than 3 of the downloaded pictures are good enough (with
Pictures to show too: good enough panoramas), all of them show until better ones arrive, and the
Picture quality and Pictures to show rows say so ("No kept pictures are 4K or better panoramas
yet; showing all", or "Only 2 kept pictures are ..."); otherwise they say how many are ("7 of 10
kept pictures are 4K or better"). With nothing downloaded yet, the fallback gradient shows as
before. `plasma-ambient state` shows `min_resolution`, `picture_shape` and the counts:

```json
"pictures": { "total": 10, "eligible": 4, "too_small": 2, "not_panorama": 3, "unknown_size": 1, "showing_all": false }
```

`total` counts the downloaded pictures and videos of the chosen source; `eligible` those that
show (videos always do); the others are counted once each: `unknown_size` (its size could not be
read), else `not_panorama` (with Panoramas only), else `too_small`. `showing_all` is true while all
show because too few are eligible.

## Panoramas

A **panorama** is a picture at least 1/0.6 times as wide, relative to its height, as the screen:
filling the screen's height, the screen shows 60 % of its width or less. On a 16:9 screen that is
2.96:1 or wider (3000x1000 is one, 2900x1000 is not); on a 4:3 screen 2.22:1. Only wide pictures
count: a tall picture (a "vertical panorama") is not one, though Aerial travels along it too. This
is the rule Aerial has always used to decide that a picture travels sideways from end to end; it
now lives in one place (`isPanorama` in `src/core/motion.h`) for both settings.

**Pictures to show: Panoramas only** (`picture_shape` = `panorama`) shows only panoramas. It
combines with Picture quality: panoramas that are 4K are `picture_shape=panorama` with
`min_resolution=4k`, which means 2160 pixels tall or more (see above).

- **Immich** reports each photo's size, so other photos are never downloaded; a panorama comes at
  full size (its 1440-pixel preview is a few hundred pixels tall).
- **Wikimedia Commons** reports each picture's size with the listing, so nothing is downloaded to
  be thrown away. Commons cannot be asked for wide pictures only (a search can ask for a width or
  a height, not for their ratio), so the listing is filtered. A panorama's usual 3840 wide copy
  is too short (960 pixels for a 4:1 one), so Ambient downloads the copy at least as tall as the
  screen: the original, when it is at most 40 MB. Larger originals are left out with `hd`, `4k`
  and `screen`; with Any their 3840 wide copy shows.
- **NASA** lists no sizes. Its pictures are left out with Panoramas only (a shape that is not
  known is no panorama); its videos are not.
- **Downloaded files** whose shape cannot be read count as unknown and do not show.
- **Videos** are not judged: they show as before.

A panorama is decoded at most 8192 device pixels wide (the largest texture Ambient gives the
graphics card). On a 4K screen a panorama wider than 3.8:1 is therefore shown from fewer than its
2160 rows: a 6:1 panorama from 1365 rows, enlarged by about 1.6.

**Motion style: Pan panoramas only** (`style` = `panorama`) travels along each panorama exactly as
Aerial does and shows every other picture exactly as Still does: fitted to cover the screen,
centred (on the faces, for Immich photos), with no zoom and no drift. The travel goes at a steady
pace of at most 40 pixels a second at 1080p (80 at 4K) and lasts exactly as long as the picture
shows, so a change of picture never cuts it short: the next picture fades in while it still
moves. With a long enough interval it covers the whole width (about 115 seconds for a 6:1
panorama on a 16:9 screen); with a shorter one it covers the middle part that fits at that
pace. Burn-in protection is not affected by the motion style: the clock and credits move, drift
and change colour over a still picture as over a moving one.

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
`min_resolution` and `picture_shape` (`plasma-ambient configure min_resolution=4k
picture_shape=panorama`, `plasma-ambient://configure?min_resolution=screen&picture_shape=panorama`),
which `state` shows with `pictures`, and for `style=panorama`.

`scenery` (`photos` or `motion`) works from the command line and links
(`plasma-ambient configure scenery=motion`); the bridge has to add it to its list before Home
Assistant can set it. `state` shows it, with `footage`: `{"available": true, "scene": "<id>",
"offline": ["<id>", ...]}`: whether footage can play now (motion scenery on, Movement not None,
not waiting after a failure), the scene in use and the scenes downloaded for offline use. While
footage shows, `current` has `"kind": "video"` with the scene's title, place and credit. The scene
itself, and downloading or removing offline copies, are only for the settings window.

Lists are comma separated (`albums=ID,ID`; `albums=` clears the list). Booleans are `true` and
`false`. A value out of range is refused with `invalid_request` and nothing changes.

The Immich address and key cannot be set this way, only on the television.

## In the settings file

`~/.config/plasma-ambient/settings.json` holds all of the above (`idle_source` is
`honour_inhibitors` or `input_only`). The service reads the file when it starts and writes it on
every change; nothing has to be edited by hand. The Immich address and key are kept apart in
`secrets.json` in the same folder, readable by you only.
