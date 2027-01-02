# IRoN privacy policy

IRoN (formerly RoN-Fix) can send its own log files to its developer, to find and fix lag, disconnects and crashes in
Rise of Nations: Extended Edition. **It only does this if you choose "Send logs" in the IRoN setup, or if you send a
problem report yourself (below).**
You can change your answer at any time: open IRoN from the Start menu, or set `Consent=0` under
`[upload]` in `ronfix.ini` in the game folder.

## What is sent

The new parts of IRoN's own log files (`ronfix-net.log`, `ronfix-update.log`, `ronfix-sound.log`), at
most 1 MB of each per game start:

- lobby events: players joining and leaving, ready clicks, boots, lobby updates;
- match timing: command delay, and per player ping, waiting time, lag and frame time;
- loading-screen timing: when each player finished each loading step;
- the settings of each match (from IRoN 2.5.5): map, size, the number the map was made from, the options, and each player's nation, team and
  computer level, without names;
- once a minute (from IRoN 2.5.5): how smoothly the game runs, its longest pause, how much memory and processor time it uses, and whether
  its window is in front;
- when the game stops answering or runs into an error (from IRoN 2.5.5): when, and at which positions in which program files, for
  example `riseofnations.exe` or a graphics driver. To switch these three off, set `Run=0` under `[telemetry]` in `ronfix.ini`;
- problems IRoN caught (crashes it prevented, missing players), and update results;
- if the game crashed or froze (from IRoN 2.5.5): one line for each time, which IRoN takes from Windows' own list of program
  errors at the next start of the game. It says the date and time, the program file and the position in it, for example
  `riseofnations.exe+0x20f1a3`, the kind of error, and the number Windows gave the running game. Nothing from the game's memory,
  and nothing about other programs. To switch this off, set `Lines=0` under `[crash]` in `ronfix.ini`;
- for IRoN players in your matches: the Steam ping to them and whether Steam carried the match;
- IRoN's version, whether Windows' Smart App Control is on, and a random install code that groups uploads
  from the same installation.

## What is not sent

Your files, saved games, chat messages, passwords, or anything that is not in IRoN's own log files.
IRoN's log service does not store your IP address, and it leaves out IP addresses and anything about where your PC is, should a log ever contain them.

## Problem reports

From 2.5.5 on you can report a problem from the main menu, or from IRoN in the Start menu. **A report is sent only when you press
Send**, each time anew. That also works when you do not send logs, and it does not switch the sending of logs on. "Show me the exact
text" shows you all of it before you send it.

A report contains:

- what you chose and wrote, and when it happened;
- IRoN's logs (`ronfix-net.log`, `ronfix-update.log`) of the one start of the game it is about, a little over 1 MB at most, and the
  end of the log of the start before it, if that one crashed or froze;
- IRoN's version and its settings (`ronfix.ini`), without folders and addresses;
- the names, sizes, dates and checksums of IRoN's files and of the game's program and rules files, and of known graphics add-ons in the game's
  folder. This shows whether a file is damaged or changed;
- how many mods are switched on, and the public number of those from the Steam Workshop, without their names;
- the game's own display options, for example full screen and its size;
- the game's crashes and freezes that Windows noted in the last two weeks, with the same details as above;
- your Windows version, processor, memory, graphics cards and their drivers, screens, free disk space, whether the PC runs on mains or
  battery, whether it is connected by cable, Wi-Fi or a mobile network and how fast that connection is, and what Windows is set to for
  the game (which graphics card, compatibility options).

It does not contain chat, pictures, recordings, saved games, memory dumps, your other files, a list of your programs, the name of your network or
PC, an IP address or your Windows user name.

Names and IDs are replaced with codes before anything is stored, as described below. Every report has codes of its own, which are
not those of uploaded logs. IRoN can only replace names that its logs know, so please don't write other players' names into the text.

After sending you get a number. It says nothing about you by itself; if you give it to us, we know that this report is yours. A
report that could not be sent stays in the game folder under `ronfix\reports` until you send it. The numbers of the reports you
sent are in `sent.txt` in the same folder.

After a crash or a freeze, IRoN asks once whether you want to report it, and it asks when you take IRoN out. To switch off the
button in the game and both questions, set `Enabled=0` under `[report]` in `ronfix.ini`.

## Names and IDs

The logs mention players by name and by Steam and PlayFab ID, including other players in your lobbies.
Before an upload leaves your PC, IRoN removes the game folder and your Windows profile folder from the
text, so your Windows user name never leaves your PC. The upload travels encrypted (HTTPS) to IRoN's
log service on Cloudflare. **Before anything is stored**, the service replaces every Steam or PlayFab ID and every player name of
three letters or more with a code such as `P-3fa91c07d2`. In uploaded logs the same player always gets the same code, so a
problem can be followed across games, but the name or ID cannot be read back from the code.

**Names of one or two letters stay as they are**: replacing "no" or "it" would make the rest of the text unreadable.

## Other network traffic

IRoN also does five things that send no logs:

- **Update checks:** as soon as the game's main menu is there (from 2.5.5), and about 20 seconds after the game starts, IRoN downloads its
  update list from GitHub (github.com/soul-builds/RoN-Fix), and new files from there when there is a new version. The
  main menu's update button and "Check for updates" in the Start menu app do the same when you press them. GitHub sees
  your IP address, as with any download. If you untick "Keep IRoN up to date" when you install, or set `Enabled=0` under `[update]` in
  `ronfix.ini`, IRoN still downloads that list once at each start (from 2.5.5), so that it can tell you about a new version; the new
  version itself is only downloaded when you click "Install now". To switch that off too, also set `Menu=0`: then IRoN asks nothing by itself.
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

Only the IRoN developer. Uploads and reports are deleted after 180 days; the backup of the
database they are in can hold them for up to 30 days more. Nothing is sold or shared.

If you want a report deleted sooner, open an issue (below) with its number.

## Questions

Open an issue at https://github.com/soul-builds/RoN-Fix/issues
