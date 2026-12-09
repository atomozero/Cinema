# Cinema

Cinema is a video player for [Haiku](https://www.haiku-os.org) and
[RenkuOS](https://github.com/RenkuOS). It finds and plays YouTube videos (with
[yt-dlp](https://github.com/yt-dlp/yt-dlp)), the public domain films and
cartoons of the [Internet Archive](https://archive.org), the free video sites
of [PeerTube](https://joinpeertube.org), live TV channels, torrents and the
videos in your own folders, all in a player of its own. It runs on x86_64, on
32-bit x86, and on 32-bit ARM with RenkuOS, where it was tuned on a Toshiba
AC100.

![The videos of a category](screenshots/main.png)

## What it does

- **Home** — shelves of what you were watching, what you downloaded, and one
  row per tab. The calendar and eye icons next to a shelf's name show the
  newest videos or the most viewed of the month.
- **Tabs** — a saved search or a channel. Follow a channel with **Follow**,
  the **+** next to its tab, or a right click on its name; right click a tab
  to remove it or change its order (newest, most relevant, most viewed this
  month).
- **Sources** — YouTube, YouTube Shorts, the Internet Archive, PeerTube and
  legal torrents, chosen in the menu next to the search field or with
  `@peertube words`, `@shorts words` in it.
- **Shorts** — a tab of short videos chosen for you (see below), played upright
  one after the other.
- **News** — the latest videos of news channels from their YouTube feeds
  (Italian channels on an Italian system, more in the settings).
- **TV** — free live channels of your country from
  [iptv-org](https://github.com/iptv-org/iptv), or any M3U list.
- **Your files** — drop a folder on the window and it becomes a tab; films and
  series fill the **Movies** and **TV series** tabs, with posters and plots
  from [TMDB](https://www.themoviedb.org) if you add a free key.
- **Downloads** — **D** downloads any video to `~/Cinema`, in order
  (`Films/`, `Series/`, `Videos/`); torrents (magnet links, `.torrent` files)
  with `aria2c` play while they download.
- **Home network** — DLNA servers (FRITZ!Box, NAS, Jellyfin, Plex) are found by
  themselves; downloads can be copied or moved to an FTP folder.
- **Podcasts** — paste or drop a feed address to get a tab of its episodes.
- **Favorites** — **S** or a right click gives a video or a channel a star.

### Shorts

The **Shorts** tab shows short videos chosen for you:

- with your [YouTube account](#your-youtube-account) on, the ones YouTube
  proposes to it;
- without it, the latest shorts of the channels you starred, follow or watch
  most, and shorts about the topics that recur in your history;
- shorts you watched to the end are left out.

Any search tab can show its shorts instead, from its right click menu.
**↓**, **Page Down** or the wheel goes to the next short, **↑** or **Page Up**
to the previous one; the next one is loaded while the current one plays.

![The shorts chosen for you, and the order icons of a shelf](screenshots/shorts.png)

### The player

Videos resume where they were left; a check marks what was watched, a red bar
what was started.

| Key | Action |
|---|---|
| Space, Enter | pause |
| ← → | back / forward 10 s (1 min with Shift) |
| ↑ ↓, wheel | volume (next / previous short on Shorts) |
| F | full screen |
| Esc | close (while loading: keep loading in the background) |
| M | play in MediaPlayer |
| CC button, V | choose subtitles, turn them on and off |
| S | star |
| + − | larger / smaller YouTube quality, without stopping |
| O | video overlay on / off |
| I | playback statistics |

- **Quality** — Automatic is 480p on 32-bit ARM and 720p elsewhere, never above
  the screen; the settings go from 360p to 2160p. Above 1080p the video is VP9,
  and Cinema steps down by itself if the processor can't keep up.
- **Overlay** — Cinema uses the graphics card's video overlay where it works,
  sparing the processor; on an unknown card it asks once whether the video
  shows.
- **Subtitles** — from YouTube, from a file next to the video, or from tracks
  inside it.
- **Even volume** (on by default) — brings films and TV up to the level of
  music and keeps explosions from drowning the dialogue.

### Keyboard and gamepad

The arrows choose, **Enter** or **Space** plays, **D** downloads, **S** stars,
**F** toggles full screen, **Esc** goes back, **Tab** or **F6** moves to the
tabs. On a gamepad: D-pad or left stick to choose, **A** play, **B** back,
**X** download, **Y** full screen, **L1**/**Select**/**Start** to the tabs.

### Tabs file

Tabs are kept in `~/config/settings/Cinema/categories`, one per line:

```
Technology = technology reviews
Cooking shorts = shorts:recipes
Sky TG24 = channel:UCz6E3lF72mb6uoJ-mOlNo2A
Classic films = @archive channel:feature_films
Blender = @peertube channel:blender_open_movies@video.blender.org
Home videos = @local channel:/boot/home/Videos
```

Settings are in the **≡** menu or Alt+,. Cinema speaks English, Italian,
German, French, Spanish, Portuguese, Ukrainian, Korean, Japanese and
Simplified Chinese (the last three need a CJK font such as
`noto_sans_cjk_jp`).

![The latest videos of a channel](screenshots/channel.png)

## Installing

The [releases](https://github.com/atomozero/Cinema/releases) have packages for
x86_64, for 32-bit x86 (`x86_gcc2`, built for the gcc 13 side of the hybrid)
and for 32-bit ARM (ARMv7 with VFPv3-D16, such as the AC100):

```sh
pkgman install cinema-1.6.7-1-x86_64.hpkg
```

On x86_64 and 32-bit x86, pkgman brings Python, the yt-dlp module and FFmpeg
6 from HaikuPorts too. HaikuPorts has no yt-dlp for ARM, so there you put the
single-file release of yt-dlp in the `PATH`:

```sh
mkdir -p ~/config/non-packaged/bin
curl -L -o ~/config/non-packaged/bin/yt-dlp \
	https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp
chmod +x ~/config/non-packaged/bin/yt-dlp
```

When videos stop being found, a newer yt-dlp usually helps: `pkgman update`,
or the same `curl` again.

## Your YouTube account

In the settings, **YouTube account** opens WebPositive to sign in; then
**I signed in** adds the Subscriptions, Watch later, Liked videos and History
tabs, and the **Shorts** tab follows your account. Cinema keeps no password:
it reads WebPositive's YouTube cookies into a copy only you can read, used only
for these pages. Searching and playing stay anonymous. **Sign out** removes the
tabs and the copy.

## Scripting

Cinema answers scripting with `hey` (or an assistant through an MCP server),
so downloads can be organized from outside while Cinema keeps track of them:

```sh
hey Cinema get Downloads             # JSON: path, id, kind, title, channel...
hey Cinema set Move to '{"path": "/boot/home/Cinema/x.mp4", "to": "Film/"}'
hey Cinema set Upload to '{"path": "/boot/home/Cinema/Film/x.mp4", "move": true}'
hey Cinema get NetworkFolder
hey Cinema do Rescan
```

A relative `to` is in `~/Cinema`; a folder ends with `/`. Errors come back as
`message`.

## What it needs

- `python3` and yt-dlp (the `yt_dlp` package, or the single-file `yt-dlp` in
  the `PATH`), and `curl`;
- QuickJS (`qjs`) or Node.js, only as a fallback for YouTube above 360p;
- `ffmpeg` and `ffprobe` for YouTube above 360p and for your own videos;
- the FFmpeg libraries (`ffmpeg6` on x86_64, `ffmpeg` on ARM) for live TV;
- `aria2c` for torrents.

If something is missing, Cinema says so once and on x86 offers to install it;
nothing is installed unless you choose Install.

## Languages

Cinema follows the languages of the Locale preferences, in their order, and
changes with them while it runs. YouTube titles, dates and TMDB plots come in
the first preferred language, and download folders are named in it.

## Testing

Environment variables for tests, none needed in normal use:

| Variable | Effect |
|---|---|
| `CINEMA_PLAYER_DEBUG=1`, `CINEMA_LIVE_DEBUG=1` | log the player to standard error |
| `CINEMA_VIDEO_HEIGHT=720` | ask for that size for this run |
| `CINEMA_MAX_HEIGHT` | highest size, above the screen too |
| `CINEMA_FORCE_STRUGGLE=1` | act as if the processor can't keep up after 20 s |
| `CINEMA_ASK_OVERLAY=1` | ask whether the overlay shows, on any card |
| `CINEMA_NO_OVERLAY`, `CINEMA_OVERLAY_FILTER`, `CINEMA_DIRECT`, `CINEMA_HWACCEL`, `CINEMA_MEDIA_KIT`, `CINEMA_EVEN_VOLUME` | turn those features on or off |
| `CINEMA_SCALE` | scale the interface |

## Building

```sh
make
```

It links the FFmpeg libraries, so on x86_64 install `ffmpeg6_devel` first.
`packaging/build-hpkg.sh`, run on Haiku or RenkuOS, builds the package for the
machine's architecture. Without a package, put `objects/Cinema` and
`helper/cinema-helper.py` together in a folder such as
`~/config/non-packaged/apps/Cinema/`, and the catalogs from
`objects/catalogs/` in
`~/config/non-packaged/data/locale/catalogs/x-vnd.atomozero-Cinema/`.

If Cinema ever stops answering, `~/config/cache/Cinema/freeze-reports.txt`
says what each of its threads was doing then: worth attaching to a report.

To translate, `make catkeys` writes `locales/en.catkeys`, and
`tools/update-catkeys.py <language>` brings a translation up to date with it.

## Credits

This product uses the TMDB API but is not endorsed or certified by TMDB.

Live TV is played after the FFmpeg player of
[R Television](https://github.com/rainygirl/rtelevision), by Lee JunHaeng (MIT
license), and its channels come from the lists of
[iptv-org](https://github.com/iptv-org/iptv).

## License

MIT, see [LICENSE](LICENSE).
