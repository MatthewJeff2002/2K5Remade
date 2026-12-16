# ESPN NFL 2K5 Native — 0.8.2

Extract the new zip over your game folder: your settings, saves, Music, mods
and your own presentation packages are kept (see UPDATING in
`HOW-TO-INSTALL.txt`). The Android APK installs straight over 0.8.1.

## First, an apology about "0.7.1"

A release tagged **0.7.1** appeared above 0.8.1 on the releases page on
1 December. It was **not** newer. It came from a separate, older development
line and was published by mistake, and because GitHub shows the newest
*publication* as "Latest", people installed it on top of 0.8.1 and lost
everything 0.8.0 and 0.8.1 had fixed — DualShock 4 support among them, which
is why the "DualShock 4 connected / F1 > Controls to set it up" box and the
old controller problems came back.

That release is now marked **withdrawn** and 0.8.1 is Latest again. If you
installed it, moving to this build (or back to 0.8.1) is all you need to do.
No saves were harmed. Sorry for the lost evening.

## New

- **MyCareer: the week between games.** Practice Facility with drills that
  earn attribute points, Film Room questions drawn from the next opponent's
  roster, the post-game interview, and a 3D press conference with broadcast
  camera cuts, your own player at the podium and real reporters from the disc.
  Each week's rewards are paid once per career timeline, however often you
  reload.
- **MyCareer: Rivals.** Grudges that build from real football: the man who
  sacked you or picked you off today becomes a rival, the press asks about
  him, and the rivalry game is marked on your Front Door. A rival who is cut
  can be followed into free agency; one who cools off fades week by week.
- **MyCareer: play as a current player.** Start a career as a real roster
  player — pick the team, then the position group, then the man.
- **MyCareer home.** The 3D apartment is the default home screen, with the
  Crib's own items taken from your disc at their real size, a shop, the phone
  with agent and coach calls, the mirror menu on the game's own edit pages,
  and a MyPlayer stat bar with a live grade during the game.
- **Music Player: a song list.** Scroll and pick instead of skipping one by
  one, with long file names shortened to the song title.
- **My Camera** stays on your team's side through turnovers, and Free Cam's
  sticks match what is on the screen.
- **Celebrations**: custom celebration banks, with rows named for the real
  clips (Griddy, Slide, Stank, Slickback and your own from
  `custom-animations\celebrations.txt`).
- **Controls: a PlayStation 2 button layout** (L1/R1 for the Xbox triggers,
  L2/R2 for White/Black).
- **Android**: disc images in Download sub-folders and on SD cards, a Game
  Folder setting (internal storage or a card), Graphics Safety for devices
  with known driver trouble, device and crash logging, and clearer messages
  for zipped images and loose folders.

## Fixed

- **A save deleted in the game, or from `saves\<kind>` or `saves\UDATA`, stays
  deleted.** The library and UDATA were synced both ways with no notion of a
  delete, so a save removed on one side came back from the other — most often
  seen as "an error about rosters even after deleting the roster files", and
  as numbered duplicates piling up until saving failed for want of blocks.
  The copy that is set aside is **moved, never deleted**, into
  `saves\backups\deleted\`.
- **`NFL2K5_SAVE_LIBRARY=0`** turns the save library off entirely, for anyone
  who wants the game's own save behaviour and nothing else.
- **A crash in MyCareer during a game** (`sub_00089930` read guest page 0 when
  no pad controlled a player).
- **A sound-update race** that wrote 3D parameters into guest page 0.
- **Menus no longer sit in a 4:3 strip** after an attract demo is cut short.
- **Presentation packages**: a picture a package names but does not have is
  hidden and named once in the log instead of showing a broken-image icon, and
  it appears as soon as the package's fallback loads — so the NBC SNF team
  logos show instead of an empty team-colour box.
- **Android**: the SHOW button no longer sits over the game; renderer crash
  safety; the pipeline cache is never read while a shader is compiling.
- **Linux and Android** build the MyCareer home and press room again, and the
  Direct3D 12 `dxil.dll` check no longer breaks those builds.

## Known issues

- **Direct3D 12 on Radeon RX 9070** was reported as still not right. We have
  no card of that family here. If you hit it: F1 > Video, note which backend
  is selected, then send `%LOCALAPPDATA%\NFL2K5-PC\logs\session.log` from a
  run that shows the problem — the log says which backend started, what the
  driver reported and why it fell back. Direct3D 11 is the safe choice
  meanwhile.
- **MyCareer home on Linux and Android** shows the Crib corner rather than the
  full apartment.
- **The MyCareer week and Rivals are new.** They have been exercised here but
  not across a whole season by many players; please report anything odd with
  your `session.log`.

## Checking what you installed

F1 > System shows the version. The Android build shows it in Phone Settings.
This release is **0.8.2**; anything numbered lower is older, whatever its
publication date on the releases page.
