# IRoN privacy policy

IRoN (formerly RoN-Fix) can send its own log files to its developer, to find and fix lag, disconnects and crashes in
Rise of Nations: Extended Edition. **It only does this if you choose "Send logs" in the IRoN setup.**
You can change your answer at any time: open IRoN from the Start menu, or set `Consent=0` under
`[upload]` in `ronfix.ini` in the game folder.

## What is sent

The new parts of IRoN's own log files (`ronfix-net.log`, `ronfix-update.log`, `ronfix-sound.log`), at
most 1 MB of each per game start:

- lobby events: players joining and leaving, ready clicks, boots, lobby updates;
- match timing: command delay, and per player ping, waiting time, lag and frame time;
- loading-screen timing: when each player finished each loading step;
- problems IRoN caught (crashes it prevented, missing players), and update results;
- if the game crashes (from IRoN 1.2): one line saying where, as a program file name and a position in it,
  for example `riseofnations.exe+0x20f1a3`; nothing from the game's memory;
- for IRoN players in your matches: the Steam ping to them and whether Steam carried the match;
- IRoN's version, whether Windows' Smart App Control is on, and a random install code that groups uploads
  from the same installation.

## What is not sent

Your files, saved games, chat messages, passwords, or anything that is not in IRoN's own log files.
IRoN's log service does not store your IP address.

## Names and IDs

The logs mention players by name and by Steam and PlayFab ID, including other players in your lobbies.
Before an upload leaves your PC, IRoN removes the game folder and your Windows profile folder from the
text, so your Windows user name never leaves your PC. The upload travels encrypted (HTTPS) to IRoN's
log service on Cloudflare. **Before anything is stored**, the service replaces every player name and every
Steam or PlayFab ID with a code such as `P-3fa91c07d2`. The same player always gets the same code, so a
problem can be followed across games, but the name or ID cannot be read back from the code.

## Other network traffic

IRoN also does five things that send no logs:

- **Update checks:** about 20 seconds after the game starts, IRoN downloads its update list from GitHub
  (github.com/soul-builds/RoN-Fix), and new files from there when there is a new version. GitHub sees
  your IP address, as with any download. To switch this off, untick "Keep IRoN up to date" when you install, or
  set `Enabled=0` under `[update]` in `ronfix.ini`.
- **Interface art pack:** when "Sharper interface art" is ticked in the setup, the setup downloads the pack list
  and the art pack from GitHub (github.com/soul-builds/IRoN-packs). GitHub sees your IP address, as with any
  download. Nothing else is sent. Untick the box to remove the pack.
- **Taunts** (from 2.2): once, IRoN (and the setup, when you press Install) downloads the list of the Rise of Babel
  taunts and the taunt pack from GitHub (github.com/soul-builds/IRoN-packs). GitHub sees your IP address, as with
  any download. Nothing else is sent.
- **Connection checks with other players:** in a lobby or match, IRoN sends small test messages over Steam's
  network to the other players in the same game who also run IRoN. The messages contain IRoN's version
  number, counters and timings, and which player the game is waiting for. They measure whether Steam's network
  would carry the game better. To switch this off, set `Shadow=0` under `[steam]` in `ronfix.ini`.

- **Who is in your room** (from 2.4): while you host an online room, its entry in the game's list of rooms also carries the
  names of the players in it, so that other players' IRoN can show them. The entry is on the game's own online service
  (PlayFab), which already lists the room and its host; everybody who joins sees the names anyway. To switch this
  off, set `RoomPlayers=0` under `[lobby]` in `ronfix.ini`.

## Comments on the web page

The comments on IRoN's web page are separate from the program and only hold what you type there. When you post,
your comment, the name you give (none is needed) and the time are stored on Cloudflare and shown to everybody.
A program checks each comment first, with rules and with AI models run by Cloudflare; one that is not clearly
fine is kept aside, not shown, and deleted after 30 days. There is no account and no cookie. Your IP address is
not stored: to limit how often somebody can post it is scrambled with a key that is thrown away the next day.
To have a comment removed, ask at https://github.com/soul-builds/RoN-Fix/issues and say which one.

## Who sees it, and for how long

Only the IRoN developer sees uploads; they are deleted after 180 days. Nothing is sold or shared.

## Questions

Open an issue at https://github.com/soul-builds/RoN-Fix/issues
