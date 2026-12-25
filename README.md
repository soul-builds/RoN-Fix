# IRoN

IRoN, the unofficial patch for **Rise of Nations: Extended Edition** on Steam (formerly RoN-Fix). A fan
project, not affiliated with or endorsed by Microsoft or the game's developers.

## Install (about a minute)

**Install page: [soul-builds.github.io/RoN-Fix](https://soul-builds.github.io/RoN-Fix/)**: one download button and these
same steps.

1. Download **[IRoN-Setup.exe](https://github.com/soul-builds/RoN-Fix/releases/latest/download/IRoN-Setup.exe)**
   (the latest release; [all versions](../../releases)).
2. Close Rise of Nations, then double-click the file.
3. Windows may show **"Windows protected your PC"**. Click **More info**, then **Run anyway**.
   IRoN is not code-signed yet, and Windows warns about every unsigned program.
4. Press **Install**. That's it: start the game from Steam as usual.

New versions download by themselves while you play and are used from the next start.

**Already have RoN-Fix?** It is the same project: it updates itself to IRoN, and nothing else changes. If your
Start menu still shows RoN-Fix, open it once: the entry is renamed to IRoN.

If Windows says the app was **blocked** and offers no "Run anyway", your PC has *Smart App Control*
switched on. It blocks programs Microsoft doesn't know yet and has no exceptions for single programs, and
IRoN isn't code-signed yet.

- Smart App Control decides anew for every IRoN version. If it refuses a new version, IRoN stays on the
  one you have (or steps aside, and the game runs as normal without the fixes).
- Windows may then show a "blocked" notice; IRoN tries that version again only a week later. Nothing breaks.
- The **Smart App Control...** button in IRoN (Start menu) explains your options. Switching Smart App
  Control off is your decision, and IRoN never changes it.

## Back to the original game

- **For good:** open **IRoN** from the Start menu and press **Restore original game**. Steam's
  *Properties > Installed Files > Verify integrity of game files* works too.
- **For one start:** hold **Shift** while the game starts, or add `-original` to the game's launch
  options in Steam.

## If the game doesn't start

Start it once more: if Windows refused part of IRoN, IRoN steps aside by itself and the game starts
as the original. If it still won't start, use Steam's *Verify integrity of game files* (see above).

## What it fixes

- The game sometimes freezing on startup before its window appears.
- The crash when quitting the game.
- Several crashes during matches and in lobbies.
- Staying grey in the next room after a room that could not be joined (from 2.2).
- An out-of-sync with players who don't have IRoN when a unit's path stepped just off the edge of the map (from 2.2;
  every earlier version had it).
- Replays (from 2.3; 2.2's fix for this did not work): each recording plays back with the rules and the command delay its
  match was played with. Recordings IRoN has no note of play as the original game, unless every player had IRoN.
- An out-of-sync within seconds between two players with IRoN, from the second match after starting the game: IRoN's own mistake in
  2.0 to 2.3 (fixed in 2.4).
- Crashes when a login to the online service fails late, and at the start after changing the monitor or its resolution (from 2.4).
- "Teams of 2", "Teams of 3" and "Teams of 4" sometimes refusing to start as if players were missing (from 2.5; only the host
  needs it).
- Red shapes in unexplored land and a picture drawn too dark, both only with an interface size above normal: IRoN's own mistakes in
  2.0 to 2.5 (fixed in 2.5.1).
- A rare crash in the first second after starting the game (from 2.5.1).
- Memory: lets the game use 4 GB instead of 2 GB (the same change as the well-known "4GB patch",
  which Steam updates remove).
- Frozen players: a player whose game data stops arriving is reported as lost after 20 seconds,
  so the match can drop them and carry on. This only works when everyone in the match has IRoN,
  because the game drops a player only once every other player has reported them.
- Logging of lobbies and match timing, to track down lag and disconnects.

## Compatibility

- You can still play with people who don't have IRoN, in their lobbies and yours.
- Made for the current Steam build. If Steam updates the game to a build IRoN doesn't know,
  IRoN switches itself off and the game runs as normal.
- **Not together with the Community Balance Patch (CBP).** From 2.3, installing IRoN and every game start with it remove
  CBP from your PC: its files in the game folder (the game's own files come back from CBP's backups), its entry in the
  game's mod list, and your Steam Workshop subscription to it. Other mods are not touched. If you want to play with CBP,
  don't use IRoN.

## Lobby tools (when you host)

Only the host needs IRoN for these; everyone else simply sees the player leave.

In every lobby (from 2.2), on your screen only: a small helmet stands behind the name of every player who has IRoN, and at the
right edge of the row your Steam ping to that player, as signal bars and in milliseconds. With the mouse on a name, the
game's help box gives his IRoN version, Steam level and multiplayer games played and won, unless he hides them on Steam.

In the list of online rooms (from 2.4), rest the mouse on a room to see who is in it, computer players too. The names show when
the host has IRoN 2.4 or newer.

- **Boot Player really removes the player.** The game's own boot only emptied the slot and could leave a
  "ghost" behind. Now the booted player leaves the lobby for everyone. He may join again.
- **Ban (IRoN)** (from 2.1), a row in each player's dropdown (or hold Shift while you boot): the player is removed and added
  to `ronfix-bans.txt` in the game folder, and is removed whenever he joins one of your lobbies again, until you
  unban him. You can also add PlayFab IDs or Steam IDs (64-bit numbers) to that file by hand, one per line.
- **Unban:** in your online room, pick the player in the list next to the presets (from 2.4), or open **IRoN** from the Start
  menu and press **Unban...**. It works within a few seconds, also while the game runs, and he can normally join the room
  that is open now.
- **Ready-click spam:** a player who toggles ready 12 times within 5 seconds is removed.
- **Ghost rooms:** sometimes the game's **Create** gives up and drops you back in the Game Browser while your
  new room stays listed with you as host, so you can't host again. IRoN leaves that ghost room for you a
  few seconds later; just press Create again.

- **Map Pool** (from 2.3): choose **Map Pool** in the Map Style list, tick maps in the **Pool** list right below it, then
  **Done**: the match starts on one of them at random. Players without IRoN play along and see Secret Random. New World and
  Colonial Powers can't be in the pool, because the game never picks them for a secret random map.
- **Thirteen new maps** (from 2.5) at the end of the Map Style list, with "(IRoN)" after the name, and in the Map Pool: Great
  Divide, Hot Gates, Twin Lakes, Three Lanes, Four Duels, Land Rush, El Dorado, Mountain Fjords, Westeros, Middle-earth,
  Isthmus, Fjords and Ring of Fire. In a room **every** player needs IRoN 2.5 or newer; otherwise the match starts on one of
  the game's own maps that comes close. They work in a Quick Battle too.
- **No Armageddon and No Nukes** (from 2.4): two check boxes for the host at the bottom of the room's settings, and in Quick
  Battle. With the first, nukes no longer count towards the end of the world; with the second, nobody can research or build
  Nuclear Missiles and ICBMs. Every player in the room needs IRoN 2.4 or newer.
- **Lobby presets** (from 2.3): type a name at the end of the lobby's options and choose **Save** in the **Preset** list. All
  options and the Map Pool are kept under that name; pick it later to set them all at once.

These can be switched off under `[lobby]` and `[maps]` in `ronfix.ini`.

## Shorter command delay (when you host)

The game never makes a turn shorter than 400 ms, or 600 ms with 8 players, however fast everyone's connection
is. That is how long a click takes to become an order. In lobbies you host, IRoN lowers that to 200-300 ms:

- It is only used when **every** player in the lobby has IRoN (or RoN-Fix 0.11 to 0.15). Otherwise the game's own
  delay stays, so you can still play with anyone.
- The turn keeps that length for the whole match, as in the original game: a player whose data comes late makes
  everybody wait a moment.
- `ShortDelay=0` under `[netfix]` in `ronfix.ini` switches it off.

## In a match

- **Who the game waits for** (your screen only): while the game waits for a player, a line says who, and whether his game still
  answers over Steam. From 2.1, a player the game keeps stopping for (three times in a minute) is named too.
- **The drop vote** (from 2.1): if you have not voted 10 seconds after a player dropped, IRoN votes for you:
  to let the AI take over when nobody has voted, or the others' option when they all chose the same. When they disagree it
  takes its vote back, so it never outvotes anybody. Click an option to vote yourself.
- **Out of sync** (from 2.1): a line on your screen says whose game differs from the others.
- **Malformed messages** (from 2.1) that would crash every game in the match are refused, and the sender named.
- **The IRON mark** (from 2.2) in front of IRoN players' names in the match's messages, chat, diplomacy and score
  windows, on your screen only.

## In a replay (from 2.4)

The playback panel has a time bar: click or drag it to go to a moment. Two buttons, or Ctrl+Left and Ctrl+Right, go 30
seconds back or forward (with Shift: two and a half minutes). It is a fast-forward, not a jump as in a video: a recording
holds only the players' orders, so the game plays everything up to that moment, as fast as your PC can and without
drawing it. To go back, it loads the recording again first. That takes some seconds, or half a minute and more for a
long way in a big match. In battles of Conquer the World you can only go forward. `Seek=0` under `[replay]` in
`ronfix.ini` switches it off.

## Taunts (from 2.2)

IRoN brings Rise of Babel, the community's taunt pack (by the FSF clan): type a number from 101 to 999 in the chat to
play one of its taunts. It downloads by itself once (48 MB, from [soul-builds/IRoN-packs](https://github.com/soul-builds/IRoN-packs))
and works from your next start. Players without IRoN don't hear them; the game's own files are not changed.

## A sharper picture (from 2.3, off unless you turn it on)

**Options > Graphics**, under Anti-Aliasing: buildings, units and the land sharper, or sharper with smoother edges. It only
changes your own screen.

## Better graphics (removed in 0.13)

RoN-Fix 0.12's setup had a **Better graphics** option, made with [ReShade](https://reshade.me) (by crosire) and
the SweetFX shaders (by CeeJay.dk). With Steam's in-game overlay switched on it could stop the game from
starting, so 0.13 removes it. If you ticked it in 0.12, open **IRoN** from the Start menu and press
**Reinstall** once: that takes it out. Automatic updates don't.

## Logs (optional)

The setup asks once whether to send IRoN's own logs to help fix lag, disconnects and crashes.
Player names and IDs are replaced with codes before anything is stored. Details:
[PRIVACY.md](PRIVACY.md). You can change your answer any time in IRoN (Start menu).

## Source code

This repository holds IRoN's own source code, under the [MIT licence](LICENSE). Every release is built from
it by GitHub Actions, and anyone can rebuild a release and get byte-identical files.

### How it works

IRoN doesn't change the game's files on disk except the "large address aware" flag (4 GB of memory).
Instead it puts one small stand-in next to the game and keeps the original beside it:

| File in the game folder | Built from | What it does |
|---|---|---|
| `CrossplayNetLib.dll` | `proxy/loader.c` | Loader. Forwards everything to the game's own `CrossplayNetLib_orig.dll`, loads `ronfix-core.dll`, and runs the updater. If Windows refuses the core, or the player holds Shift at start, the game runs as the original. |
| `ronfix-core.dll` | `proxy/netproxy.c` (+ `steamlink.c`, `lobbyfix.c`, `ghostroom.c`, `turndelay.c`, `soundfix.c`) | The fixes, including the one for the crash on quit, which it applies in memory to the game's own `dssl.dll`. Each fix checks the exact game build first and switches itself off on any other build. |
| `ronfix-update.dll` | `proxy/update.c` | Updater. Fetches the release manifest, checks its signature and every file's SHA-256, and installs only what changed. |
| `ronfix\RoN-Fix.exe` | `setup/setup.c` | Setup and the Start menu app: install, restore the original game, unban players. |

The files, the settings and this repository keep the project's earlier name, RoN-Fix (`ronfix`): installed copies
update themselves and look for these names.

`logserver/` is the log service: a Cloudflare Worker that receives logs from players who agreed to send them,
and replaces names and IDs with codes before anything is stored.

### Building

You need [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (release 20261104, i686 target) and Windows
PowerShell. Set `LLVM_MINGW` to its folder, or put it in `%USERPROFILE%\Tools\llvm-mingw`.

```powershell
powershell -ExecutionPolicy Bypass -File tools\build-setup.ps1 -Release 99 -Name test -NoSign
```

This builds the three DLLs into `proxy\build\` and a complete release, setup included, into `dist\release-99\`.
The same source always gives byte-identical files. Every file carries version information (product
"IRoN", version = the release name), except the loader: it keeps the version of the release that last changed
it (0.14, with the product name RoN-Fix), so it stays byte-identical and updates leave it alone. The game cannot start without the loader, so it
should only change when it has to.

### Tests

```powershell
powershell -ExecutionPolicy Bypass -File tools\run-thunk-tests.ps1
```

- **What it covers:** the core, the updater (including an update over HTTP from a local server) and the log
  upload. GitHub Actions runs them on every push.
- **The setup test** (`tools\test-setup.ps1`) needs a Steam copy of the game, so it runs only on a developer PC.

### Releases

The [release workflow](.github/workflows/release.yml) runs on a GitHub-hosted Windows runner:

1. It builds the three DLLs from this repository, and SignPath code-signs them.
2. It builds the setup around the signed DLLs, because the setup installs them, and SignPath signs the setup.
3. It lists every file's SHA-256 in `manifest.txt`.
4. It creates the GitHub release as a draft, with every file attached and a link to the run.

The maintainer then runs `tools\finish-release.ps1`, which:

- checks the draft's files against the manifest;
- signs `manifest.txt` with the update key (ECDSA P-256);
- adds `manifest.txt.sig`, the only file not made by the workflow;
- publishes the release.

The update key never goes to GitHub: an installed copy only accepts files listed in a manifest signed by one of
the keys in `proxy/update_keys.h`. So even a stolen GitHub login cannot push an update to players.

### What is not here

The comments mention analysis notes (`reverse/...`). Those notes, the game's decompiled code and anything
derived from the game's data stay private, because they contain material from the game itself. This
repository holds only IRoN's own code.

## Code signing policy

Free code signing provided by [SignPath.io](https://about.signpath.io/), certificate by
[SignPath Foundation](https://signpath.org/).

- Committers and reviewers: [soul-builds](https://github.com/soul-builds)
- Approvers: [soul-builds](https://github.com/soul-builds)
- Privacy policy: [PRIVACY.md](PRIVACY.md)

Status: applied to SignPath Foundation in November 2026. Releases up to 0.13 are not code-signed; signing starts
with the first release after the project is accepted.

## Licence

IRoN's own code is under the [MIT licence](LICENSE). The sharper picture uses two other projects under their own MIT-style
licences, kept in the source files: [SMAA](https://github.com/iryoku/smaa) (`proxy/smaa_data.h`) and AMD's FidelityFX CAS
(`proxy/gfxpass.c`). Rise of Nations and its files belong to their owners
and are not part of this repository.
