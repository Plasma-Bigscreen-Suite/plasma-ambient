# Limits

What Plasma Ambient does not do, or does not do yet.

- **No depth or parallax.** Pictures move with the aerial travel and zoom, a pan or a crossfade;
  there is no depth map and no 3D effect.
- **No bundled aerial videos.** Ambient ships no footage. Your own aerial-style videos play from
  Immich: see [settings.md](settings.md#your-own-aerial-videos).
- **Burn-in protection reduces, it does not remove, the risk.** It covers what Ambient draws; it
  cannot help with the picture itself if one picture is shown for hours (`interval` up to 1 hour)
  or with other applications. Its brightness estimate reads a 48-cell-wide copy of each photo; a
  small bright spot can be missed. Videos are not read: the scrim behind the text assumes a
  bright video.
- **Immich photos are the `preview` size**, not the original. On a 4K television a preview can be
  softer than the screen.
- **No album art and no player controls.** The song line shows the title, the artist and the
  progress; it does not control the player.
- **Videos that announce nothing are not seen.** Ambient knows a video is playing from its MPRIS
  player or from the "do not turn off the screen" request it makes. Stremio TV has no MPRIS
  player, so only its request protects it; whether each video app on a television makes that
  request is still to be checked by hand.
- **Music players are known by name.** A player not in `music_players` (see
  [settings.md](settings.md)) counts as video and keeps Ambient from starting while it plays.
- **Video needs Qt Multimedia.** Without the Qt Multimedia QML module Ambient shows photos only.
  Videos play muted and loop.
- **Seasonal** follows the northern hemisphere's seasons.
- **One television, one user.** Ambient runs in the desktop session of the user who installed it.
- **Updates come from GitHub.** A television without access to `github.com` does not update; it
  keeps working with the release it has.
