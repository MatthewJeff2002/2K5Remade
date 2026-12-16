# ESPN NFL 2K5 Native — 0.8.4

Extract the new zip over your game folder: your settings, saves, Music, mods
and your own presentation packages are kept. The Android APK installs straight
over 0.8.2.

## New

- **MyCareer: the sideline interview is held in the real stadium.** After a
  game you are interviewed on the home sideline of the stadium you just played
  in: its own stands, crowd in the home team's colours, sky, grass and yard
  lines, at the right time of day and in the right weather. All of it is read
  from your own disc while the game runs. Your own player stands there in
  uniform.
- **Suzy Kolber does the interview**, with the lines she recorded for this game.
  The disc has her voice but no 3D model of her, so she stays off camera. Her
  questions about your own game are text, because she never recorded those.
- **MyCareer: Social, on the Phone.** Your team, a beat writer and fans post
  about what really happened in your career: results, your stat line, rivals,
  practice, and what you told the press. All of the accounts are made up.
- **MyCareer: receiver drills throw to you.** In Route Tree and the other
  receiver drills the quarterback now looks for you once you are out on your
  route, so there is something to catch.

## Fixed

- **Direct3D 12: the game could hang while starting.** The shader compiler was
  sometimes loaded twice at once. On an RTX 2060 SUPER that hung 2 of 16
  starts before the fix and 0 of 40 after it.
- **Direct3D 12: a blank screen with the game running behind it.** If the
  driver turns down the last step that puts the picture on the screen, the game
  now notices and draws it another way. The log also says so when a driver
  refuses something, instead of leaving parts of the picture out silently.
- **Android: "0 blocks available" when saving** on a phone with plenty of room.
- **Android: the log says which version you are running.**
- **MyCareer drills: credit goes to the man who carried the ball**, not to the
  quarterback who handed it off.

## What was and was not tested

- Windows was tested on an RTX 2060 SUPER with Direct3D 12.
- **Radeon RX 9070: still not tested here.** There is no such card here. If
  Direct3D 12 gives you trouble, `F1 > Video > Renderer: Direct3D 11` is the
  safe setting. Please send `%LOCALAPPDATA%\NFL2K5-PC\logs\session.log`; the
  line starting `[GX] pipelines:` is the one that helps most.
- **Android: this APK was built, signed and checked, but not run on a phone
  before release.** If something is wrong, 0.8.2 is still on the releases page.
  Back up your saves first: Android only lets you go back to an older version
  by uninstalling.
- There is no new Linux build in this release.

## Which version am I running?

`F1 > System` says. Releases numbered **0.7.x** are from an older line of this
project and are **older** than any 0.8.x, whatever date is on them.
