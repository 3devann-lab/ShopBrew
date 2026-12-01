# ShopBrew

A homebrew app store **and** full title manager for the Nintendo 3DS. It has a bright white-and-orange shop UI inspired by the 3DS eShop and a live stereoscopic 3D shopping bag. It runs at 60 fps.

| Home | App details | Manage hub | Files |
|---|---|---|---|
| ![Home](docs/screenshots/home.png) | ![Details](docs/screenshots/detail.png) | ![Manage](docs/screenshots/manage.png) | ![Files](docs/screenshots/files.png) |

*(Screenshots from the Azahar emulator, using a cached Universal-DB.)*

## Features

**Store**
- Browses [Universal-DB](https://db.universal-team.net) plus any UniStore repositories you add. You can add, remove and reorder repositories in Settings.
- eShop-style home: category tabs (Featured, Games, Emulators, Utilities, Themes) over one big snapping shelf of app tiles, a toolbar at the bottom, and a large info panel for the selected app on the top screen (screenshot, developer, version, stars and a 'Free' price tag). The Featured shelf drifts along by itself when idle. Search uses the system keyboard and has category filters.
- While an app downloads, its icon builds itself up from blocks that pop in from the bottom with rising pips, then shines when it's done. This shows on the detail page, the download list and the home tiles.
- Detail pages show the icon, a screenshot carousel, the description, version, size, author, license and release notes, plus a big Download button that fills up as it progresses.
- *Installed* and *Update available* badges. Titles are matched by title ID through AM, installs made by ShopBrew are tracked, and `installed_files` are checked.
- Runs full UniStore scripts: `downloadFile`, `downloadRelease`, `installCia`, `extractFile` (zip/7z/rar/tar via libarchive), `deleteFile`, `rmdir`, `mkdir`, `move`, `copy`, `promptMessage`, `skip` and `exit`.
- No built-in sources for commercial games.

**Title manager (FBI feature parity)**
- **Files**: SD, CTR NAND, TWL NAND, TWL Photo and TWL Sound, plus any mounted save data. You can open, copy/paste, delete, rename, create folders and view info (size and date). Multi-select supports select all and batch install/delete/copy. Free space is shown.
  - `.cia`: install, install and delete, CIA info (title ID, version, size, icon and name from the SMDH).
  - `.tik`: install, install and delete, ticket info.
  - `.3dsx`: icon and name; launch through the Homebrew Launcher (hb:ldr) when ShopBrew itself was started from it.
  - *Install all CIAs* / *Install all tickets* in a folder.
  - NAND is read-only unless **Advanced mode** is on, and turning it on shows a warning.
- **Titles**: SD, NAND (system titles appear in Advanced mode) and the game card, including DS carts. Filter with X and sort by name, title ID or size with L/R. Actions: launch, info, browse save data, browse ext save data, import seed, export/import/delete secure value, delete title, delete title + ticket.
- **Pending titles**: delete one or all.
- **Tickets**: shows names where known and marks unused tickets. Delete, batch delete, *delete unused tickets*.
- **Ext save data / System save data**: list, browse in the file explorer, delete (with confirmation).
- **Remote install**: QR scanner (outer camera preview with a target overlay, decoded with quirc), install from URL (system keyboard, several URLs allowed), and **receive over network** on TCP port 5000 using FBI's protocol. FBI's `servefiles.py` and `sendurls.py` work unchanged.

**Downloads**
- One shared queue for store installs, URL/QR/network installs, local CIA/ticket installs and self-updates. Installs keep running while you browse.
- Data flows from libcurl into a ring of 4 × 256 KB buffers, and a **separate writer thread** writes to the SD card or AM, so network and disk I/O overlap.
- CIAs are **streamed straight into `AM_StartCiaInstall`** while downloading. A store script made of `downloadFile → installCia → deleteFile` becomes one streamed install with no temp file. Other downloads go to a temp file first, then install.
- HTTP Range resume, 6 retries with exponential backoff, size checks and SHA-256 checks (self-updates use GitHub's asset digest), and keep-alive connection reuse. SOC gets a 1 MB buffer and sockets get a 256 KB receive buffer.
- The queue screen shows per-item progress, KB/s and ETA, with pause, resume, cancel and retry.
- **Sleep/HOME safe**: closing the lid or pressing HOME pauses transfers but keeps the AM install handle open; when you come back the download resumes with a Range request. Cancelling or quitting mid-install calls `AM_CancelCIAInstall`, so a half-written title is never committed.

**Everything else**
- Self-update: checks this repository's GitHub Releases, then downloads and installs the new `.cia` (or replaces the running `.3dsx`) through the queue.
- Errors show the libctru result code plus a plain-English explanation. Every destructive action asks for confirmation.
- Networking, JSON parsing, image decoding, file operations and installs all run on worker threads. The download/writer/audio threads use the New 3DS extra core when it's available.
- Lazy icon/screenshot texture cache with LRU eviction and shimmer placeholders.
- `make DEBUG=1` builds an FPS / CPU / GPU / memory overlay.

## Install

### Quick install with FBI

<img src="docs/install-qr.png" alt="QR code for the latest ShopBrew.cia" width="240" align="right">

In FBI, open **Remote Install → Scan QR Code** and scan this code. It always points to the newest release:
`https://github.com/3devann-lab/ShopBrew/releases/latest/download/ShopBrew.cia`

If FBI can't follow the link, use **Remote Install → Enter URL** with the direct link to a specific release's `ShopBrew.cia` from [Releases](https://github.com/3devann-lab/ShopBrew/releases).

<br clear="right">

### Manual install

Download `ShopBrew.cia` (recommended: it shows up on the HOME Menu with its own icon and banner) or `ShopBrew.3dsx` from [Releases](https://github.com/3devann-lab/ShopBrew/releases).

- **CIA**: install it with ShopBrew itself, FBI, or any CIA installer.
- **3DSX**: copy it to `sdmc:/3ds/ShopBrew.3dsx` and start it from the Homebrew Launcher.

Some title-manager features (NAND access, system saves, secure values) need the CIA build or Luma3DS service patches.

## Controls

| Input | Action |
|---|---|
| Touch | Everything: tap tiles and buttons, swipe rows and lists (inertial scrolling) |
| D-Pad / Circle Pad | Move the selection (Left/Right change values in Settings) |
| A | Select / open |
| B | Back |
| L / R | Switch category or tab (L: clear finished / select all, R: actions on some screens) |
| X | Search (filter on the Titles screen) |
| Y | Downloads |
| SELECT | Multi-select mode in lists with batch actions (Files, Tickets, Pending titles, Ext/System save data) |
| START | Settings |

## Themes

Put overrides in `sdmc:/3ds/ShopBrew/theme/`:

```
theme/
  bgm.ogg          music while browsing the shop (loops)
  bgm_menu.ogg     music in Settings (loops)
  loading.ogg      plays instead of the music while the shop loads (loops)
  sfx/             move, click, select, back, pop, chime, error, toast, block, loading, tick,
                   loaded, wheel, wheel_done (.wav, 16-bit PCM)
  theme.json
```

`theme.json` (all keys optional, colours as `#RRGGBB` or `#RRGGBBAA`):

```json
{
  "accent": "#FF8A00", "accent_dark": "#C76B00", "accent_light": "#FFC98A",
  "header": "#FF8A00", "header_text": "#FFFFFF",
  "bg_top": "#FFF7EE", "bg_top2": "#FFE0BD", "bg_bottom": "#F4F1EE", "bg_stripe": "#EBE6E1",
  "card": "#FFFFFF", "card_border": "#E4DED8",
  "text": "#3B3631", "text_dim": "#8E867E", "text_on_accent": "#FFFFFF",
  "good": "#3DB24B", "warn": "#F2A900", "bad": "#E04848",
  "radius": 12
}
```

The default theme ships with ShopBrew's own music and sounds:

- **Music:** shop browsing music, settings music, and a loading tune that replaces the music while the shop loads.
- **Loading sounds:** a jingle when loading finishes, and the loading-circle loop that plays while a spinner is on screen, with its own "loading ended" sound.
- **UI sounds:** moving the cursor, opening an item, button clicks, back/cancel, the download-complete sound, and the sound of each block filling a downloading app's icon.

Their sources are the MP3s in `assets/audio/`. `tools/audio/gen_audio.py` converts them to gapless OGG/WAV at build time, and synthesizes the few remaining sounds (pop, error, toast). Any file you put in the SD `theme/` folder overrides the built-in one with the same name.

## Remote / network install

Open **Manage → Network**. The screen shows the console's IP; ShopBrew listens on port 5000. From a PC, using the scripts that ship with [FBI](https://github.com/Steveice10/FBI/tree/master/servefiles):

```bash
python servefiles.py 192.168.1.50 path/to/files_or_folder
```

```bash
python sendurls.py 192.168.1.50 https://example.com/app.cia
```

The protocol is a big-endian `u32` length, then newline-separated URLs. ShopBrew answers with a single byte once every install from that request has finished, so `servefiles.py` keeps serving until the downloads are done.

The **QR scanner** accepts codes containing one or more URLs (newline-separated).

## Building

The easiest way is the same container CI uses:

```bash
docker run --rm -v "$PWD":/src -w /src devkitpro/devkitarm@sha256:116afba8df8453961de2936ffab20dd441edf4d682856c1ec8b0e53d7ed0bbf5 ./tools/ci_build.sh 1.0.0
```

That regenerates every asset from source and leaves `dist/ShopBrew.cia` and `dist/ShopBrew.3dsx`.

Manually, with devkitARM (libctru, citro2d, citro3d, 3ds-curl, 3ds-mbedtls, 3ds-libarchive) installed:

```bash
pip install -r tools/requirements.txt   # Python 3.11+
./tools/build_assets.sh                 # model, 3D banner, icon, sprites, audio, CA bundle
make                                    # ShopBrew.3dsx
make cia                                # ShopBrew.cia (needs build/assets/banner.bnr)
make DEBUG=1                            # with the FPS/memory overlay
```

All external tools are pinned with SHA-256 checksums in `tools/versions.env`: makerom 0.18.4, bannertool 1.2.2, pycgfx (by commit) and the curl CA bundle (2026-11-05).

### CI and releases

`.github/workflows/build.yml` builds every push and pull request in the pinned devkitARM container, regenerates all assets, and uploads the `.cia` and `.3dsx` as artifacts.

**Every push to `main` publishes a GitHub Release** with `ShopBrew.cia` and `ShopBrew.3dsx` attached. It is versioned `MAJOR.MINOR.<run number>` (major/minor come from the `Makefile`; the CIA's internal title version encodes the run number too, because makerom caps the micro version at 15) and tagged `vMAJOR.MINOR.<run number>`. The in-app updater installs the newest release, so merging to `main` is all it takes to ship an update.

Pushing your own tag like `v2.0.0` also publishes a release with that exact version. Bump `VERSION_MAJOR` / `VERSION_MINOR` in the `Makefile` afterwards so later automatic releases keep counting upward from it.

## 3D banner pipeline

> **Status: experimental and off by default.** The 3D banner froze the HOME Menu on a real console, so releases use a flat 256×128 banner rendered from the same 3D model. The pipeline below is kept so it can be fixed. Build it with `BANNER_3D=1 ./tools/build_assets.sh`, and only test it on a console where you're prepared to hold POWER to recover.


Official 3DS titles use a CBMD banner that embeds an LZ11-compressed **CGFX** scene (model `COMMON`, skeletal animation `COMMON`) plus a BCWAV jingle. ShopBrew builds a real one from source on every build:

1. `tools/model/bagmesh.py`: a procedural low-poly shopping bag (424 triangles: tapered body with an open top, two tube handles, extruded white stars) with a single 128×128 texture atlas.
2. `tools/model/gen_bag.py` exports:
   - `assets/models/bag.obj` / `bag.gltf`, the committed source model;
   - `build/assets/banner.gltf`, the banner scene, framed for the HOME Menu banner camera (eye at (0, 1, 44.8), 30° vertical FOV). The bag rotates and bobs on a 4-second loop, and the "ShopBrew" title is an alpha-blended quad that sits in front of the bag for stereoscopic depth;
   - `romfs/gfx3d/bag.bin` and `gfx/bagtex.png`, the same mesh and texture used by the in-app citro3d renderer.
3. [pycgfx](https://github.com/skyfloogle/pycgfx) converts glTF → CGFX (`tools/banner/run_pycgfx.py` adds a small shim for Python 3.11).
4. `tools/audio/gen_audio.py` synthesizes the jingle, and `bannertool makebanner -ci banner.cgfx -a jingle.wav` packages everything as `banner.bnr`.
5. `makerom` puts the banner into the CIA.

Without `BANNER_3D=1` (or if the CGFX goes over the HOME Menu's 512 KB limit), the script uses the flat 256×128 banner rendered from the same model by `tools/model/render.py`.

pycgfx only writes geometry for **indexed** glTF primitives, so `gen_bag.py` de-duplicates vertices and exports a 16-bit index buffer. Earlier builds exported plain triangle lists, which produced a banner with nothing to draw.

The 48×48 HOME icon (`assets/images/icon.png`) and every UI glyph are drawn by `tools/gfx/gen_images.py`.

## Troubleshooting

- **"Store unavailable", no store data, or the update check fails**: open **Settings → Network test**. It checks each step (Wi-Fi, DNS, TCP, HTTPS through curl with and without certificate checks, HTTPS through the system HTTP service, and the console clock) and shows where it breaks. The home screen also shows the exact store error, and every network failure is written to `sdmc:/3ds/ShopBrew/log.txt`. ShopBrew retries an empty store every 15 seconds while you're online.
- **System HTTP fallback**: if curl can't connect at all, ShopBrew retries the request through the 3DS's built-in HTTP service, the same one FBI uses. It is slower, and like FBI it can't check certificates, so it's only used when curl fails.
- **Certificates**: HTTPS uses mbedTLS with a pinned Mozilla CA bundle plus ISRG's newer "Generation Y" roots (`tools/extra-roots.pem`). Those roots let the 3DS verify Let's Encrypt's 2026 certificates even when a server doesn't send the cross-signed chain.

## Project layout

```
source/        main.c, ui/, screens/, store/, net/, fbi/, audio/, theme/, gfx3d/, util/, vendor/
assets/        source model, generated icon and flat banner
tools/         model, banner, gfx, audio generators; fetch/build scripts; versions.env
romfs/         audio, 3D model, CA bundle (sprites are generated into romfs/gfx/)
gfx/           tex3ds inputs (UI glyph atlas, bag texture)
```

## Credits

- **[FBI](https://github.com/Steveice10/FBI)** by Steveice10 (MIT). ShopBrew's title-manager features follow FBI's use of libctru services (AM, FS, CAMU, secure values, seeds, the remote-install protocol); some small parts are adapted, including title-destination rules, CIA/ticket parsing and the hb:ldr / seed IPC calls.
- **[Universal-Updater](https://github.com/Universal-Team/Universal-Updater)** and **[Universal-DB](https://db.universal-team.net)** by Universal-Team, for the UniStore format and catalogue.
- **[pycgfx](https://github.com/skyfloogle/pycgfx)** by skyfloogle (MIT): glTF → CGFX conversion for the 3D banner.
- [devkitPro](https://devkitpro.org): devkitARM, libctru, citro2d, citro3d and portlibs (libcurl, mbedTLS, libarchive, zlib…).
- [bannertool](https://github.com/Epicpkmn11/bannertool) and [makerom](https://github.com/3DSGuy/Project_CTR).
- [cJSON](https://github.com/DaveGamble/cJSON) (MIT), [quirc](https://github.com/dlbeer/quirc) (ISC), [stb_image / stb_vorbis](https://github.com/nothings/stb) (public domain).
- All ShopBrew art, music and sound effects are original. The music and sound effects in `assets/audio/` were made by the project's author.

ShopBrew is not affiliated with or endorsed by Nintendo.
