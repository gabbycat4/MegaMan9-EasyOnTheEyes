# Mega Man 9: Easy on the Eyes

**The WiiWare game as a native Linux program, for people whose eyes notice everything.**

Mega Man 9 from 2008, now gliding at 240 pictures a second. The camera turns around softly instead of flipping. The stars behind a boss drift instead of stumbling. When a boulder crashes down, your screen stays where it is. And with a pull of the left trigger, the whole game is saved right where you stand. You may need that: this game is *hard*.

It started with one question: *why does this game hurt my eyes?* The answer is a chain of small things: dropped fractions of a pixel, an uneven clock, sudden turns, shaking, flashes. Each one was measured in the running game first, then fixed.

**Linux only, released as an AppImage. You need your own copy of the game (a WAD) and the key from your own Wii.** [How to get both](#your-wad-and-your-key)

| | |
|---|---|
| **240** | pictures a second, from a game that takes 60 steps |
| **0** | of 8,546 game steps stayed on a 60 Hz plasma TV too long |
| **2.5 → 0.5** | pixels: the biggest jump in camera speed when you turn around |
| **394 of 394** | steps of a boulder fight in which the room stood perfectly still, with screen shake off |
| **9** | save states with date and time, and one that undoes your last load |
| **0** | changes to the enemies, the jumps or the difficulty |

**Jump to:** [Features](#features) · [Download and play](#download-and-play) · [Your WAD and your key](#your-wad-and-your-key) · [Controls](#controls) · [Save states](#save-states) · [Monitor or TV](#monitor-or-tv) · [How the tricks work](#how-the-tricks-work) · [Troubleshooting](#troubleshooting) · [Building it yourself](#building-it-yourself)

---

## Features

### The Comfort menu

Click the **left stick**, or press **F8**. Don't like something? Turn it off. It changes at once and is remembered.

| Row | Choices (**default**) | What it does |
|---|---|---|
| **Camera** | As the game / Soft / **Gentle** | The view slows down, turns and speeds up, instead of flipping in one step. |
| **Screen shake** | **Off** / As the game | Crashing boulders no longer throw the picture about. |
| **Still softening** | Off / Light / **Medium** / Strong | No sudden snap to razor sharpness when the picture stops. |
| **Pictures a second** | 60 / 120 / **240** | As many as your screen can show, or fewer. |
| **Screen** | **Monitor** / Plasma, TV / TV, fill | Perfectly even dots on a TV. A 1024 × 768 plasma is recognised by itself. |

### Always on

- **Everything glides:** the ground, Mega Man, enemies, shots, ladder rooms, boss doors and every single row of stars.
- **Your screen is the clock.** On 240, 120 and 60 Hz screens, the game follows the screen and not the other way round.
- **Mega Man stands steady.** He no longer trembles against the ground while you run.
- **Even pixels.** Every game pixel gets the same size, without the blur of a stretched picture.
- **No white flash** on the screen where you choose a boss.
- **Clean widescreen.** Story scenes and menus no longer show stray letters, half a robot or pieces of the next page at the sides.

### From the recompilation underneath

This version stands on [Matthew Stanley's Mega Man 9 recompilation](https://github.com/mstan/MegaMan9Recomp). It isn't an emulator: the game's own code was translated into a native program. Widescreen, the launcher, quick weapon switching and Proto Man switching (with the original DLC) all come from there.

> **If you are sensitive to flashing lights:** only the boss selection was calmed. Hits, explosions, blinking after damage and other effects are the original's, and not every stage has been checked.

---

## Download and play

1. Get your [WAD and your key](#your-wad-and-your-key) ready.
2. Download the `.AppImage` from the [Releases](../../releases/latest) page.
3. Make it executable: right-click it, open **Properties → Permissions**, and tick **Allow executing as program**. Or run `chmod +x` on the file in a terminal.
4. Double-click it. Choose **Import game WAD**, then **Settings → Wii common key**, and press **Play**.

It asks only once. Tick **Skip launcher on boot** to go straight into the game next time. Your WAD and key are only read, never changed.

Saves, save states and settings are kept in `~/.local/share/megaman9-eote`, so they survive updates.

| | |
|---|---|
| **System** | A current 64-bit Linux: CachyOS, Arch, the latest Fedora and the like. Older ones, such as Ubuntu 24.04, are too old for the AppImage |
| **Graphics** | A graphics card with a Vulkan driver |
| **Really tested** | Ryzen 7 2700 with a Radeon RX 6600 and a 240 Hz monitor (CachyOS, KDE Plasma), and a Core i5-4670K with a Radeon HD 7870 on a plasma TV (CachyOS, XFCE). With a PS4 controller |

**How far has it been played?** Plug Man is beaten, and Jewel Man's stage and several others have been visited. **Not from start to finish yet.** Please report anything odd on the Issues page.

---

## Your WAD and your key

Both come from **your own Wii**, with Mega Man 9 on it and the [Homebrew Channel](https://wii.hacks.guide/) installed. Neither is in this download, and please don't ask for them here.

**1. The game (WAD).** Use [Yet Another BlueDump MOD](https://oscwii.org/library/app/Yet-Another-BlueDump-Mod) on the Wii. Under **Installed Channel Titles**, find Mega Man 9, press the **1** button and choose **Backup to WAD**. ([Guide with pictures](https://wii.hacks.guide/dump-wads))
It has to be the **USA version**.

**2. The key.** Every WAD is locked, and your Wii knows the key. Make a [NAND backup](https://wii.hacks.guide/nand-backup) with one of these:

| Tool | Your key is inside |
|---|---|
| **nanddumper@IOS** (the quicker one) | `wii/backups/…_keys.bin` on your USB drive or SD card |
| **BootMii** | `keys.bin` on your SD card |

Both are equally good for this game. And a NAND backup is worth having anyway.

**3. One small step that is easy to miss.** That `keys.bin` holds *all* the keys of your Wii, 1,024 bytes of them. The launcher wants only one, the "common key", and it's 16 bytes long. This cuts it out for you:

```sh
./MegaMan9-EasyOnTheEyes-x86_64.AppImage --make-key /path/to/your/keys.bin
```

It puts a `wii-common-key.bin` beside your file. **That** is the file to choose under *Wii common key*. Keep all of these files to yourself: they belong to your Wii.

---

## Controls

| What | Keyboard | PS4 controller |
|---|---|---|
| Move | Arrow keys | D-pad |
| Jump, confirm | **X** | ✕ |
| Shoot, back | **Z** | ○ |
| Weapons, pause | **Enter** | Options |
| **Save state / load state** | **F5** / **F6** | **L2** / **R2** |
| **List of save states** | **F7** | Touchpad or right stick click |
| **Comfort menu** | **F8** | Left stick click |
| Launcher settings | **F1** | |

The game's own buttons can be changed in the launcher under **Controller**. Switching weapons with L1 and R1 is a switch on its **Mods** page.

---

## Save states

| | |
|---|---|
| **L2** or **F5** | Saves the exact moment, at once. |
| **R2** or **F6** | Loads it again. Always the slot you used last. |
| **The list** | Nine slots with date and time. ✕ loads, □ saves, ○ closes. The game waits meanwhile. |
| **Undo** | At the end of the list. Before every load, the game you were just playing is put aside. |

**A tip for practising:** one state at the start of the stage, one before the hard spot. Then a bad save can never trap you.

Save the normal way as well from time to time. The game's own saves always work, while a state made by one version may not fit a later one.

---

## Monitor or TV?

An LCD or OLED monitor holds each picture until the next one comes. There, more pictures mean less smear: take **240**, or whatever your monitor can do.

A **plasma TV** flashes each picture for a moment, so there is no smear to fight. What counts is that every flash shows exactly one new picture. That's what it gets: in a test of 2½ minutes, **none of 8,546 steps stayed too long**.

Many plasmas call themselves 1024 × 768, which is the shape of an old square screen, although their glass is wide. With **Plasma / TV** the picture is made for the wide glass, and every dot of the game is exactly 3 × 3 dots on the TV. **TV, fill** uses the full height, but then some lines are thicker than others, which shimmers a little.

On the TV itself: use *Game* mode, turn off motion smoothing, and set the size to *Just Scan* or *Screen Fit*. On XFCE, turn the compositor off. And take breaks: plasmas can keep a faint image of things that never move.

---

## How the tricks work

The game still thinks in 60 steps a second. All the comfort work happens *between* the game and your screen. Spikes, enemies and jumps are exactly where they always were.

### The lost fractions

Mega Man walks **1.375 pixels** in every step. But the original can only show whole pixels, so the ground moves 1, 1, 2, 1, 1, 2 … and Mega Man trembles against it.

The game does know the exact places, to 1/256 of a pixel. It just drops the rest. Here the rest is given back, and every picture is drawn on the way from one place to the next. Nothing is guessed, and nothing ever goes beyond the place where it belongs. That costs at most one step of delay, 17 milliseconds.

### Stars that stumble

Behind a boss, 32 rows of stars fly past, each row with its own speed. In the original each one stumbles in its own rhythm: 2, 2, 2, 1 here, and 3, 3, 4 there. Tiny white dots on black, and all of them out of step. Now every row glides at its own true speed.

### A camera with weight

Turn around in the original, and the whole world flips from full speed right to full speed left in a single step. *Gentle* shows the average of the last 8 places of the camera. An average can't overshoot and can't wobble. It only trails behind a little, by up to 5 small pixels while you walk.

### A shake that isn't there

When a boulder crashes, the game throws its camera 2 to 8 pixels about, many times in a row. But it also remembers where the *middle* of the camera should be, and that place never shakes. With *Screen shake* off, you see the calm one. Boulders still fall, and they still hurt.

### Still softening: blurring the picture so it looks sharper

On an LCD, a scrolling picture always looks *slightly* soft, because your eyes move while each picture stands still. The moment you stop, it snaps to razor sharp. Sensitive eyes read that as a small flash, every time.

So the still picture gets a very light softening, which fades out as you walk and comes back a moment after you stop. The energy bars and the menus always stay sharp. At 60 pictures a second it's off, because there is nothing to match.

### Trust, but check

In test runs, thousands of steps were compared with the original picture, dot by dot, with everything put back on whole pixels. Inside the original picture there wasn't one wrong dot. The sides of menus and story scenes differ on purpose.

---

## Troubleshooting

- **The key isn't accepted:** most likely it's the whole `keys.bin`. [Cut out the 16 bytes](#your-wad-and-your-key) with `--make-key` first.
- **The WAD isn't accepted:** it has to be the USA version of the game itself, not the DLC.
- **It doesn't start:** you need a Vulkan driver. On Arch and CachyOS that's `vulkan-radeon`, `vulkan-intel` or `nvidia-utils`. What the game said is in `~/.local/share/megaman9-eote/game.log`.
- **The AppImage won't start:** if FUSE is missing, run it with `--appimage-extract-and-run`.
- **It stutters:** close busy programs, and check that your screen really runs at 60, 120 or 240 Hz. Rates like 144 or 165 can't be shared evenly by 60 steps.
- **It feels late:** try *Pictures a second* at 60.
- **You want to compare with the original look:** start it once from a terminal with `EOTE=0` in front.

---

## Building it yourself

Only needed if you want to change the code. You need your own WAD and key for this as well: **nothing of the game is in this repository.**

```sh
sudo pacman -S --needed base-devel git cmake ninja python python-cryptography rust sdl3 fmt xxhash freetype2 vulkan-headers patchelf
git clone --recursive -b easy-on-the-eyes https://github.com/gabbycat4/MegaMan9-EasyOnTheEyes.git
cd MegaMan9-EasyOnTheEyes
python tools/build_linux.py --wad "/path/to/Mega Man 9.wad" --key /path/to/keys.bin --work ../mm9-work
../mm9-work/play/play.sh
```

The first build takes about 20 minutes. Here the whole `keys.bin` is fine. Keep the work folder out of git: it holds the game's translated code.

The AppImage is made by [`tools/release/make_appimage.sh`](tools/release/make_appimage.sh). Before packing, it searches every file for your key and for pieces of your WAD, and stops if it finds any.

**Where to look:** the comfort features live in [`eyes/`](eyes). The original project's own page is [here](docs/UPSTREAM_README.md).

---

## Legal

You must own *Mega Man 9*. No WAD, key, save or NAND backup is included here or in the download.

*Mega Man* is a trademark of Capcom. This is an unofficial fan project, not affiliated with or endorsed by Capcom or Nintendo. Nobody here claims any rights to the game.

The code is under the [GNU General Public License 3.0 or later](LICENSE). Some parts of the engine have their own terms: see [LICENSING.md](LICENSING.md) and the notices inside the AppImage.

## Credits

- **[Matthew Stanley (mstan)](https://github.com/mstan)**: [MegaMan9Recomp](https://github.com/mstan/MegaMan9Recomp) and its engine [wiillr](https://github.com/mstan/wiillr). Without his work there would be nothing here to make smooth.
- The makers of nanddumper@IOS, BootMii and Yet Another BlueDump MOD, for the tools that let people back up their own Wii.
- Easy-on-the-Eyes work by gabbycat4, with Claude (Anthropic).
