# Motion scenery

Instead of photos, Ambient can show moving footage: waves on a shore, a creek, a waterfall. It is
off by default (the photos stay the default) and is turned on in **Ambient Settings**, Pictures,
**Scenery: Moving footage**, or with `plasma-ambient configure scenery=motion`.

A motion session is an ordinary Ambient session: it starts when the television is idle, any key
ends it, locking ends it, and `state` says `active`. The footage is silent: no audio output is ever
made for it. The clock, the date, the song line and the credit show over it and move as burn-in
protection moves them.

## Choosing a scene

**Pictures, Scene** opens the list of scenes. Each shows a thumbnail, its title, the place, its
length and the size of the copy that plays on this television, and its credit. OK on a scene
opens its page:

- **Preview** plays it in the settings window (streamed, see below). OK chooses it; Back returns
  to the list without choosing anything.
- **Use this scene** makes it the footage and turns motion scenery on.
- **Download for offline use (size)**, while downloading **Cancel download (x of y)**, once
  downloaded **Remove download (size)**: see [Offline copies](#offline-copies).

The scene can only be chosen on the television: it is not a key of `configure`, links or Home
Assistant. Without a chosen scene the first one of the list plays.

## Streamed, not downloaded

Footage is streamed while it shows and kept in memory only. Ambient reads it from Wikimedia
Commons once, at most 25 Mbit/s (Wikimedia's limit for media, see below), into memory, and gives
it to the player (Qt Multimedia) through a local address only the player knows
(`http://127.0.0.1:<port>/<random>.webm`). The loop is played from memory, not fetched again.
Nothing goes to disk: not into the picture cache, not into a temporary file. When the session
ends, the preview is left or the service stops, the memory is freed. Footage of more than 512 MB
is not held at all: every part the player asks for is passed on from Commons as it is read.

The thumbnails of the list are kept in memory too, for as long as the service runs.

What Qt Multimedia and FFmpeg write: nothing of the footage. The integration test
`motionSceneryStreamsWithoutFilesAndFallsBack` plays a stream through the real service (Qt 6.11,
FFmpeg 6.1 on KDE neon) and then looks at every file under the private home, cache, data,
configuration, state, runtime and temporary folders: the only files written are
`settings.json` and the GPU driver's shader caches (`~/.cache/mesa_shader_cache`,
`~/.cache/radv_builtin_shaders`, made when the decoder starts), none of which holds a video or
any piece of the footage. The component tests do the same for streaming, previewing and the
thumbnails.

## Smooth, or the photos

The footage has to play smoothly. Ambient watches the frames the screen gets:

- the first frame within 20 seconds;
- never 10 seconds without a frame;
- after 5 seconds of warm-up, every 10 seconds at least 80 % of the frames of the footage's rate
  (240 of 300 at 30 frames a second);
- no player error, and the stream can be read in full.

When the copy playing is too much for the television (it starts too slowly, stalls, drops frames
or the player fails) and the scene has a smaller copy, the smaller one plays at once, and larger
copies are not tried again until the service restarts. When the smallest fails too, or the
network or Commons fails, the photos show for the rest of the session and motion is tried again
after 2 minutes, then 10, 30 and every 60 minutes; a smooth 10-second window after the warm-up
starts the waits over, and a change of the scenery settings tries at once. `state` says whether footage can play now
(`footage.available`). With **Movement: None** the photos show: footage cannot stand still.

## Which copy, and the pan

Commons keeps each film as uploaded and as WebM copies (VP9 at 1080 and 480 lines). Ambient picks
the smallest copy that has at least the screen's lines, of a codec and size the television
decodes in hardware (VP9, H.264 and HEVC up to 2160 lines; AV1, VP8 and 10-bit copies up to 1080
lines), at most 25 Mbit/s; between equal copies VP9 first, then H.264, HEVC, AV1 and VP8, then the
smaller file.

The footage covers the screen. When it is wider than the screen (or sharper than it, with
**Movement: Full**, up to 1.2 times enlarged but never past its own pixels), it pans slowly from
one side to the other and back: at most 1 % of the screen's width a second, at least 30 seconds a
way, and only when there is at least 2 % of the width to travel. With **Movement: Reduced** it
does not pan.

## Frames stay on the GPU

The television decodes the footage in hardware (VA-API), and the decoded frames are drawn
straight from the GPU. KDE neon sets `QT_DISABLE_HW_TEXTURES_CONVERSION=1` for the whole session,
to hide glitches some players show
([QTBUG-138679](https://qt-project.atlassian.net/browse/QTBUG-138679)); with it Qt copies every
decoded frame to memory and uploads it again, which costs most of a processor core for 2160-line
footage and keeps the fan running. Ambient's unit removes that variable for the service alone
(`UnsetEnvironment=`). Measured on a Radeon 680M (Mesa 25.3, Qt 6.12, FFmpeg 6.1) with VP9
footage of 2160, 1080, 768 and 480 lines: the same picture either way, the full frame rate, and
about a quarter of a core instead of about four fifths at 2160 lines.

If the footage shows stripes or wrong colours on another GPU, bring the copy back with
`systemctl --user edit plasma-ambient.service`:

```ini
[Service]
UnsetEnvironment=
```

then `systemctl --user restart plasma-ambient.service`, and please report the GPU and driver.

## Offline copies

**Download for offline use** keeps a copy of a scene on the television; it plays from there,
without the network. It is done only from the settings window, never by `configure`, links, the
bus or Home Assistant. The size is shown before you start; progress, Cancel and Remove are on the
scene's page.

- The copies are in `~/.local/share/plasma-ambient/offline-scenery` (`$XDG_DATA_HOME`), one file a
  scene, with an `index.json`. The folder and files are readable by you only.
- They are not part of the picture cache: they do not count against **Space for pictures**
  (`cache_limit_mb`), **Clear cache** does not touch them, and they never push a picture out of
  the cache, nor the other way round.
- They have their own limit: at most 16 GB in all, and a download must leave 2 GB free on the
  disk. One download runs at a time, at most 25 Mbit/s. A copy is kept only when exactly the
  announced number of bytes arrived; a cancelled, failed or short download leaves nothing behind.
- They stay until removed with **Remove download**, or until Ambient is uninstalled
  (`install.sh --uninstall` removes `~/.local/share/plasma-ambient`). Updates keep them.

## Where the footage comes from

Every scene is a file on Wikimedia Commons under a free licence, listed in `data/scenery.json`
(compiled into the service): its title, place, creator, licence and its link, the Commons page,
the thumbnail and the copies with their codec, size, length and frame rate. Each entry was checked
on its Commons page on 2026-12-09 (the catalogue's `verified` date): the licence template on the
page, and every URL answered with its size. A licence outside the list of
[licences.md](licences.md) is refused when the catalogue is read, and only `https` addresses on
Wikimedia's upload and thumbnail hosts are allowed.

| Scene | Place | Creator | Licence | Commons page |
| --- | --- | --- | --- | --- |
| Waves at Rialto Beach | Olympic National Park, Washington, USA | Sea Cow | [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) | [File:Rialto_Beach_Waves_2022.webm](https://commons.wikimedia.org/wiki/File:Rialto_Beach_Waves_2022.webm) |
| Sunset waves at Kalaloch | Olympic Peninsula, Washington, USA | Joe Mabel | [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) | [File:Waves_crashing_on_rocks_off_Beach_4,_Kalaloch_Beach,_Washington_01.webm](https://commons.wikimedia.org/wiki/File:Waves_crashing_on_rocks_off_Beach_4,_Kalaloch_Beach,_Washington_01.webm) |
| Waves at Apollo Beach | Canaveral National Seashore, Florida, USA | Trougnouf | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | [File:Waves_waving_at_Apollo_Beach_(Canaveral_National_Seashore,_Florida,_GEDC7077).webm](https://commons.wikimedia.org/wiki/File:Waves_waving_at_Apollo_Beach_(Canaveral_National_Seashore,_Florida,_GEDC7077).webm) |
| Waves at Cattle Point | San Juan Islands, Washington, USA | Nick Teague, BLM | [Public domain](https://commons.wikimedia.org/wiki/Template:PD-USGov-BLM) (a work of the US Bureau of Land Management) | [File:Sunny_waves_at_Cattle_Point_(40789227201).webm](https://commons.wikimedia.org/wiki/File:Sunny_waves_at_Cattle_Point_(40789227201).webm) |
| Fife Creek among the redwoods | Armstrong Redwoods State Natural Reserve, California, USA | Missvain | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | [File:Fife_Creek_-_January_2023_-_Sarah_Stierch.webm](https://commons.wikimedia.org/wiki/File:Fife_Creek_-_January_2023_-_Sarah_Stierch.webm) |
| Sonoma Creek | Glen Ellen, California, USA | Missvain | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | [File:Sonoma_Creek_-_December_2022_-_Sarah_Stierch.webm](https://commons.wikimedia.org/wiki/File:Sonoma_Creek_-_December_2022_-_Sarah_Stierch.webm) |
| Desolation Creek from the air | Oregon, USA | Ecotrust | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/) | [File:Desolation_Creek_in_Oregon,_USA.webm](https://commons.wikimedia.org/wiki/File:Desolation_Creek_in_Oregon,_USA.webm) |
| Delaneys Falls | Preston, Tasmania, Australia | Psypherium | [CC0](https://creativecommons.org/publicdomain/zero/1.0/) | [File:Delaneys_Falls.webm](https://commons.wikimedia.org/wiki/File:Delaneys_Falls.webm) |
| Korkeakoski waterfalls | Kuopio, Finland | LKorhonen | [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) | [File:Korkeakoski_waterfalls.webm](https://commons.wikimedia.org/wiki/File:Korkeakoski_waterfalls.webm) |
| Rhaeadr Ewynnol | Betws-y-coed, Wales, UK | Llywelyn2000 | [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) | [File:Rhaeadr_Ewynnol,_Betws-y-coed_-_waterfall_in_Wales.webm](https://commons.wikimedia.org/wiki/File:Rhaeadr_Ewynnol,_Betws-y-coed_-_waterfall_in_Wales.webm) |

The credit is shown where a photo's credit is (creator, licence, "Wikimedia Commons") and in the
list of scenes, as these licences ask
([Commons: reusing content](https://commons.wikimedia.org/wiki/Commons:Reusing_content_outside_Wikimedia)).

### Wikimedia's rules, and how Ambient keeps them

- [User-Agent policy](https://foundation.wikimedia.org/wiki/Policy:User-Agent_policy): every
  request names the client and its home page
  (`plasma-ambient/<version> (+https://github.com/Plasma-Bigscreen-Suite/plasma-ambient)`), and
  nothing about you or the television.
- [Robot policy](https://wikitech.wikimedia.org/wiki/Robot_policy): for media at most two
  requests at a time and at most 25 Mbit/s, only originals or standard thumbnail sizes, and
  backing off on HTTP 429. Ambient streams one copy at a time (a WebM index at the end of a file
  may be read by a second request), downloads one copy at a time, both at most 25 Mbit/s, and
  fetches the thumbnails one after the other at Commons' standard 500-pixel size. When checking
  the catalogue, a quick series of requests was answered with 429 ("too many requests"); spaced
  out, every one answered.
- [Commons: Video](https://commons.wikimedia.org/wiki/Commons:Video): Commons keeps WebM (VP9,
  AV1, VP8) and makes the 1080p and 480p VP9 copies Ambient prefers.
- Playing straight from Commons' servers is allowed but not encouraged; Ambient keeps a stream to
  the copy the screen needs, plays loops from memory and lets you keep an offline copy instead.

### Sources looked at and not used

- **Pexels** ([licence](https://www.pexels.com/license/), [API](https://www.pexels.com/api/documentation/)):
  free to use without credit, but the API needs a key, is limited to 200 requests an hour and asks
  for a visible link; the licence bars redistributing the files on other stock or wallpaper
  platforms. Ambient ships no keys, and its rules exclude Pexels.
- **Pixabay** ([API](https://pixabay.com/api/docs/), [licence summary](https://pixabay.com/service/license-summary/)):
  needs a key, asks that API results be cached for 24 hours and forbids systematic mass
  downloads.
- **Coverr** ([licence](https://coverr.co/license)): free, but applications on its API must credit
  it and report downloads to it; no bulk downloads.
- **Mixkit** ([licence](https://mixkit.co/license/)): its own restricted licence, which does not
  allow sublicensing.
- **NASA** ([media guidelines](https://www.nasa.gov/nasa-brand-center/images-and-media/)): its
  media are generally not copyrighted, but no suitable footage of shores, streams or waterfalls
  was found in its library.

## Checks on a real television

The tests run with a private bus and the offscreen platform; these need a person in front of the
television:

- [ ] Ambient Settings, Pictures, Scene: the thumbnails appear, Up/Down/OK/Back move through the
      list and a scene's page, and the size is shown before downloading.
- [ ] Preview plays smoothly in the window, silently; Back returns to the list without changing
      the scene; OK chooses it.
- [ ] With Scenery: Moving footage, a session (Preview now, or idle) plays the scene full screen,
      silently, with the clock and credit moving over it; any key ends it; locking ends it.
- [ ] On a 4K screen the 2160-line copies play smoothly (VP9 and AV1 in hardware through VA-API);
      a scene wider than the screen pans slowly; with Movement: Reduced it does not.
- [ ] Unplug the network during a session: the photos come within seconds and the session goes
      on; plug it back: footage again after the wait (2 minutes the first time).
- [ ] Download for offline use: progress shows, Cancel leaves no file in
      `~/.local/share/plasma-ambient/offline-scenery`; a finished download plays with the network
      unplugged; Remove download deletes it.
- [ ] `~/.cache/plasma-ambient` gets no video while streaming.
