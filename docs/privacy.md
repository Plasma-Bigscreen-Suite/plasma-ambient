# Privacy: what leaves the television

Plasma Ambient has no account, no telemetry and no server of its own. It opens connections only
to the following, and only over HTTPS unless you give your Immich server an `http://` address.

| Where | When | What it sends |
| --- | --- | --- |
| `commons.wikimedia.org` | Scenic collections: to list pictures of a category | the category name |
| `upload.wikimedia.org`, `thumb.wikimedia.org` | to download a listed picture | the picture's address |
| `upload.wikimedia.org`, `thumb.wikimedia.org` | Moving footage: to stream the scene, the list's thumbnails, Download for offline use | the address of the scene's copy or thumbnail |
| `images-api.nasa.gov`, `images-assets.nasa.gov` | Earth & space and Everything: to search and download | the search words of the collection, the picture's id |
| your Immich server | Pictures from Immich, and the settings window | your API key, your filters (album, person and tag ids, dates), the ids of the photos it downloads |
| `github.com` (and GitHub's download host) | the daily update and `get.sh` | which release is the latest; the release files |

Every request to Commons and NASA carries the header
`User-Agent: plasma-ambient/<version> (+https://github.com/Plasma-Bigscreen-Suite/plasma-ambient)`
and nothing that identifies you or the television. Scenic pictures are downloaded only from the
hosts above, and a redirect from `https` to `http` is refused. A request that carries your
Immich key follows a redirect only to the same address (scheme, host and port) or from `http` to
`https` on the same host, so the key is never sent to another server.

## On the television

- Pictures are cached in `~/.cache/plasma-ambient`, up to the size you set; the pictures shown
  least recently go first.
- Moving footage is kept in memory only while it shows. Scenes you download for offline use are
  in `~/.local/share/plasma-ambient/offline-scenery` until you remove them
  ([scenery.md](scenery.md)).
- The Immich address and key are in `~/.config/plasma-ambient/secrets.json`, readable by your user
  only. The key is never written to a log and never shown again after you enter it.
- Logs (the user journal) name no addresses: a web address is cut down to its host.
- The song line reads the playing song from the music player over the session bus and shows it;
  it is not stored or sent anywhere.

## To other programs on the television

`org.bigscreen.Ambient` on the session bus answers `get_state` to any program of your user, as the
suite's contract says. It contains the settings, the ids of the chosen albums and people, whether
Immich is configured and connected, and the title and credit of the scenic picture on screen. It
never contains the Immich address, the key, names of people or albums, or file paths. The title
and place of an Immich photo are included only when you turn on `expose_photo_details`.
