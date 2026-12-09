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

Cinema opens on a home screen of shelves: what you were watching, what you
downloaded, and a row for each tab at the top. A tab is either a search kept
for later, or a channel whose latest videos it shows. The channel's name is
under each of its videos, with how many views it has and how long ago it came
out: a click on the name shows its latest videos, under its picture, name,
followers and what it says of itself, with a star to keep it among the
favorites. To follow a channel, press **Follow** there or next to its name on
the page of one of its videos, the **+** button next to its tab, or right click
the name: it becomes a tab, and its latest videos a shelf of the home. A right
click on a tab removes it, and so does **Following**. Each video has a page of its own, with its details
and views and the buttons to play or download it.

The menu next to the search field chooses where to search, YouTube, YouTube
Shorts, the Internet Archive or PeerTube, and `@peertube words` (or
`@shorts words`) in the field does it for a single search. The tabs are kept
in `~/config/settings/Cinema/categories`, one per line, as
`Name = what to search on YouTube`, `Name = shorts:what to search` for its
shorts, or `Name = channel:<id>`.
`@source` in front takes another source, as in
`Classic films = @archive channel:feature_films` (a collection of the Internet
Archive), `Blender = @peertube channel:blender_open_movies@video.blender.org`
or `Home videos = @local channel:/boot/home/Videos`.

The **Shorts** tab shows short videos chosen for you: with your YouTube
account on, the ones YouTube proposes to it; without it, the latest shorts of
the channels you gave a star, follow in a tab or watch most, and shorts about
what the titles of your history speak of most, leaving out those you watched
to the end (and YouTube's own when Cinema knows little of you yet). Any search
tab can show its shorts instead of its videos, from its right click menu.
Shorts play upright, one after the other as on YouTube: down, Page Down or
the wheel goes to the next one, up or Page Up to the one before, and the next
one is found while one plays, so that it follows at once.

![The shorts chosen for you, and the newest or most viewed order of a shelf](screenshots/shorts.png)

Videos play in Cinema, from where they were left; a check marks what was
watched and a red bar what was started. Space or Enter pauses, the left and
right arrows go back and on by 10 seconds (a minute with Shift), up and down (or the mouse wheel) change the
volume, shown upright at the right, **F** goes to full screen, **Esc** closes
the video (while it is still getting ready, it sends it behind instead: you can
browse meanwhile, and a notification says when it is ready, a click on it
showing it) and **M** plays it in MediaPlayer instead. Subtitles come from
YouTube, from a subtitle file next to the video, or from the text tracks inside
it: the **CC** button chooses one and **V** turns them on and off. The star
next to it, or **S**, keeps the video among the favorites. Cinema shows
videos through the video overlay of the graphics card where it works, which
spares the processor. As some drivers accept an overlay and show only its
green background, on a graphics card it does not know Cinema asks once, over
the first video, whether you can see it, and keeps the answer. **O** switches
the overlay while a video plays, and the settings can keep it always on or
off. **I** shows, small at the top, what the player is doing: the size and
codecs of the video, frames per second, how much it decodes and drops, the
processor, and the sound ready ahead. **+** and **-** ask for a video of
YouTube a size larger or smaller, from 360p to 2160p as far as the screen
and the processor allow (480p on 32-bit ARM, 1080p with fewer than four
processors): it plays on until the
new one is found, then goes on from the same point. The video
quality is in the settings: Automatic means 480p on 32-bit ARM and 720p
elsewhere, never above what the screen shows, and you can
ask for anything from 360p to 2160p within that. Above 360p YouTube
sends the picture and the sound apart, and `ffmpeg` puts them back together for
the player: Cinema finds them through YouTube's client for visionOS, in a second
or two (a few on the AC100) and without running YouTube's JavaScript, and only
when that fails through the web client, which needs QuickJS or Node.js and takes
longer. Up to 1080p they are H.264; 1440p and 2160p exist only in VP9,
which the processor decodes, and Cinema goes a size down by itself when it
cannot keep up.

The first time, Cinema offers a **TV** tab with the free channels of your
country, from the public lists of [iptv-org](https://github.com/iptv-org/iptv).
The settings add the channels of other countries or any M3U list, and an `.m3u`
file dropped on the window works too. Channels for adults are left out. Live TV
plays with FFmpeg, which decodes less on slow machines to keep up, and uses the
hardware video overlay where there is one.

Drop a folder on the window and its videos become a tab, newest first, with
their length and a picture when `ffprobe` and `ffmpeg` are installed; drop a
single video to play it. The films and series in those folders also fill the
**Movies** and **TV series** tabs. Cinema reads their names from the files
(`Title (1968)`, `Title.1968.720p`, `Show.S01E03`, `Show - 1x03`, or a
`Season 1` folder). With a free [TMDB](https://www.themoviedb.org) key in the
settings (an API key or a read access token) it adds posters, plots, casts and
the names of the episodes, and keeps them for a month so the library opens
without the network. A series opens on the next episode to watch, and an
episode watched to the end goes on to the next one.

Any video can be downloaded to watch offline with **D** or a right click. The
files go to `~/Cinema`, with their title, channel and length in attributes, and
show in the **Downloaded** tab, which works without the network; a downloaded
video plays from its file wherever it appears. Click a magnet link in the
browser, open a `.torrent` file from Tracker (Cinema takes both, unless
another program already does), paste the link in the search field or drop the
link or the file on the window, and the biggest video it
shares is downloaded with `aria2c` into the same tab, where you can follow and
stop it. It plays while it downloads: its pieces come in order, and Cinema
starts it as soon as the first ones are there (a link with `xs=`, the address
of its `.torrent`, starts in a few seconds); over a video already playing it
asks first, and the bar of the player shows, lighter, what of it is already
downloaded. Downloads, torrents or not, go a few at a time (three, two on 32-bit ARM),
the others waiting for their turn; a right click pauses one, keeping what it
got, resumes it, or cancels it and deletes what it got. Those not finished,
paused ones too, are there again when Cinema starts, and go on from where they
were; a torrent asked for on the screen starts at once. Without
`aria2c`, Cinema offers to install it on x86. Use it for
what you may share, such as the films of the Blender Foundation or the torrents
of the Internet Archive. With `aria2c` installed, **Torrent** in the menu next
to the search field looks for videos that may be shared, as torrents: those
of the Internet Archive and of PeerTube whose licence is said (public domain
or Creative Commons), the film itself downloaded and played while it comes. The video servers of the home network (DLNA, as a
FRITZ!Box, a NAS, or Jellyfin and Plex with DLNA on) are found by themselves:
a **Home network** tab, added the first time one answers, shows them, and their
folders and videos, played from the server as they are, or downloaded from
it. The other way, a downloaded video can be copied or moved, with a right
click, to a network folder: an FTP address set in the settings, such as the
disk of a FRITZ!Box, whose password stays in the keyring of Haiku; moved, the
video goes to the Trash only once the copy there is whole. Once a download is done, Cinema puts it in order in `~/Cinema`
(a setting, on by default): a film in `Films/Title (Year)`, an episode in
`Series/Name/Season 1/Name S01E02`, other videos and the clips of a telephone
in `Videos/Channel`, the folder names in the language of the system, the
titles as TMDB gives them when there is a key. Each gets a picture, the
poster from TMDB or a frame of it, and films and series show in the tabs of
the library; a button in the settings puts the older downloads in order too.
A video read from
the network starts after a few seconds of it are there, and one too heavy
for most processors (HEVC above 1080p) starts without the deblocking filter. Paste the address of
the feed of a podcast in the search field, or drop it on the window, and a
tab named after the podcast shows its episodes, the latest on the home too:
they play with the picture of the episode when there is only sound, go on from
where they were left, and download to `Podcasts/Name`. A right click on a tab that searches chooses the order of its videos, the
newest first, the most relevant first or the most viewed of the last month
first; on the home, the calendar and the eye after the name of a shelf do the
same for it, a second click going back to the usual order. The **News** tab is made of the
latest videos of news channels, the newest first, from their feeds of YouTube
(with their own titles and the minute they came out): TG La7, Sky TG24,
RaiNews, Tgcom24, ANSA and Fanpage.it on a system in Italian, La Repubblica and
Il Fatto Quotidiano to add, in the News tab of the settings; with none, it
searches YouTube, the newest first. Its eye shows the most viewed of the
month of those channels instead. **S** or a right click
gives a video or a channel a
star, and the stars have a **Favorites** tab of their own.

The settings, in the **≡** menu or with Alt+,, hold the TMDB key, the folders
of the library, the TV lists, the video quality, whether videos play in Cinema
or in MediaPlayer and from where they were left, and where a search goes first.
**Even volume**, on unless you turn it off, brings films and TV, which are
mastered well below music to leave room for their peaks, up to the level of
music, and keeps an explosion from drowning the dialogue after it; it costs
about half a percent of one core of the AC100.

Everything works from the keyboard: the arrows choose, **Enter** or **Space**
plays, **D** downloads, **S** gives a star, **F** toggles full screen and
**Esc** goes back. **Tab** or **F6** moves to the tabs at the top, where the
arrows choose one and **Enter** opens it. A gamepad works too: the D-pad or the
left stick chooses, **A** plays, **B** goes back, **X** downloads, **Y** toggles
full screen, and **L1**, **Select** or **Start** goes to the tabs.

Cinema speaks English, Italian, German, French, Spanish, Portuguese,
Ukrainian, Korean, Japanese and Simplified Chinese; the last three need a CJK
font such as `noto_sans_cjk_jp`.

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

Cinema keeps an unpacked, compiled copy of that file in its cache, so that
yt-dlp loads in about three seconds instead of nine on the AC100. YouTube changes
often, and when videos stop being found a newer yt-dlp usually helps:
`pkgman update`, or the same `curl` again.

## Your YouTube account

In the settings, **YouTube account** opens WebPositive on the page to sign in
to YouTube; once signed in there, **I signed in** makes your Subscriptions,
Watch later, Liked videos and History tabs of Cinema. Cinema keeps no
password: the helper reads the cookies of YouTube and Google that WebPositive
keeps (`~/config/settings/WebPositive/cookie.jar.db`), in a copy only you can
read, and only for these pages and the **Shorts** tab, which then shows the
shorts YouTube proposes to you; searching and playing stay anonymous. They
last as long as the session of WebPositive; **Sign out** takes the tabs away
and forgets the copy.

## Scripting

Cinema answers scripting, with `hey` or an assistant through an MCP server
such as Pippo, so that the downloads can be put in order from outside while
Cinema keeps track of them (they are found in the subfolders of `~/Cinema`
too):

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

Cinema needs `python3` and yt-dlp, either the package `yt_dlp` (with the
module for your Python) or the single-file `yt-dlp` in the `PATH`, and `curl`
for the pictures. Above 360p, YouTube needs its JavaScript run too, by QuickJS
(`qjs`) or Node.js: without either, the videos stay at 360p. yt-dlp is loaded once, by
`cinema-helper.py`, a small helper that Cinema starts and talks to. If they
are missing or broken, Cinema says so once and, on x86, offers to install
them: only if you choose Install, and pkgman asks again in a Terminal before
it changes anything.

Live TV links the FFmpeg libraries: `ffmpeg6` on x86_64, `ffmpeg` on ARM. The
`ffmpeg` and `ffprobe` commands are used for YouTube above 360p and for the
length and the picture of your own videos, and `aria2c` for torrents.

## Languages

Cinema follows the languages chosen in the Locale preferences of Haiku, in
their order, and changes with them while it runs. Its own words are in English,
Italian, German, French, Spanish, Portuguese, Ukrainian, Korean, Japanese and
Chinese. The titles and descriptions of YouTube come in the first of these the
system prefers (not translated into English, as they otherwise are), with the
day each video came out read in that language too; English first keeps them in
English. TMDB writes plots in the first language preferred, and the folders of
the downloads are named in it.

## Testing

Variables of the environment that change Cinema for a test, none needed in
use: `CINEMA_PLAYER_DEBUG=1` and `CINEMA_LIVE_DEBUG=1` write what the player
does to the standard error; `CINEMA_VIDEO_HEIGHT=720` asks for that size for
this run; `CINEMA_MAX_HEIGHT` sets the highest one, above the screen too; `CINEMA_FORCE_STRUGGLE=1`
behaves as if the processor could not keep up, 20 s in; `CINEMA_ASK_OVERLAY=1`
asks whether the video shows on any graphics card; `CINEMA_NO_OVERLAY`,
`CINEMA_OVERLAY_FILTER`, `CINEMA_DIRECT`, `CINEMA_HWACCEL`, `CINEMA_MEDIA_KIT`
and `CINEMA_EVEN_VOLUME` turn the overlay, its filtering, the direct screen,
hardware decoding, the Media Kit and the even volume on or off; `CINEMA_SCALE`
scales the interface.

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
