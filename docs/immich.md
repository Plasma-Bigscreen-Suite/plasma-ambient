# Immich

Ambient can show photos (and, if you choose, videos) from your own
[Immich](https://immich.app) server.

## Set up

1. In Immich, open **Account Settings → API Keys** and create a key with these permissions:

   | Permission | Used for |
   | --- | --- |
   | `asset.read` | finding photos that match your filters |
   | `asset.view` | downloading them |
   | `asset.download` | full-size photos for a 4K screen or **Picture quality** (optional: without it photos come in the 1440-pixel preview size) |
   | `album.read` | the album list in the settings |
   | `person.read` | the people list in the settings |
   | `tag.read` | the tag list in the settings (optional: without it tags are chosen with `configure`) |
   | `face.read` | keeping faces in frame while the picture moves (optional: without it photos still show) |

   Nothing else is needed. Ambient never changes anything on the server.

2. On the television, open **Ambient Settings**, enter the server's address (for example
   `https://photos.example.org`) in **Immich server** and the key in **Immich API key**, then
   choose **Test connection**. It says "Connected", or what is wrong: the server cannot be reached,
   it refused the key, or the key lacks a named permission.

3. Set **Pictures from** to **Immich**, and pick albums and people if you want.

The address and the key are stored in `~/.config/plasma-ambient/secrets.json`, readable by your
user only. The key is never shown again, never written to a log and never returned by
`plasma-ambient state`; it cannot be set from the command line, a link or Home Assistant.
The address starts with `https://` or `http://`. With `https` the server's certificate is always
checked. With `http` the key crosses the network unencrypted: use it only inside your own network.

## Which photos

- **Albums**: a photo in any of the chosen albums. None chosen: the whole library.
- **People**: with **Any of them**, a photo with at least one of the chosen people; with **All of
  them**, only photos with every one of them.
- **Favourites only**, **Tags** (any of them), **Taken after** and **Taken before** narrow it
  further. All of them are in the settings window's Immich section, and also accepted by
  `plasma-ambient configure` (see [settings.md](settings.md)).
- **Forget Immich** in the settings deletes the address and the key from the television.
- Only photos on your timeline are shown: never archived, hidden, locked or deleted ones.
- **Show** chooses photos, videos or both. Videos play muted.

Ambient asks the server for 20 random matching photos at a time and downloads one each time it
shows one, so the cache fills gradually. On a screen up to 1440 pixels high and wide, with
**Picture quality** at Any and all pictures shown, photos are downloaded in Immich's `preview` size (1440 pixels on the
long side by default). On a larger screen, or with any other **Picture quality**, Ambient asks for
the full-size photo: Immich gives the original for JPEG, PNG, WebP, AVIF, GIF and BMP files and the
preview for others (HEIC, RAW). Photos too small for **Picture quality**, or other than
panoramas with **Pictures to show: Panoramas only**, are never downloaded; Immich reports each
photo's size with it (see [settings.md](settings.md#picture-quality) and
[Panoramas](settings.md#panoramas)). Panoramas always come at full size.

Servers from version 3.2 on take the filter in one request. With older servers a list of people
can only mean "all of them", so for **Any of them** Ambient asks once per person.

## When the server is away

Ambient keeps showing the photos it has already downloaded and tries the server again later. With
nothing downloaded yet it shows the gradient. The settings window's **Test connection** tells you
why it cannot connect.

Changing the server or the filters drops the downloaded photos that no longer match.
