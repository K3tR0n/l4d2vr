# Left 4 Dead 2 VR – Hands Edition

**by [K3tR0n](https://github.com/K3tR0n)** · **[Türkçe README](README.tr.md)**

Built on top of [sd805/l4d2vr](https://github.com/sd805/l4d2vr), with thanks to [sd805](https://github.com/sd805) and [keyou91](https://github.com/keyou91) ([more below](#thanks)). It gives you a real body and two real hands: draw guns from holsters, change magazines by hand, grab zombies by the throat, climb, wrap bandages, tie rope traps, and share a cigarette with the bots.

> [!WARNING]
> **Use at your own risk.** The mod hooks into the game, so never join a VAC-secured server with it. The launcher starts the game with `-insecure` and takes the mod out again when you quit. The game also contains flashing lights and a lot of blood.

## What you need

- Left 4 Dead 2 and SteamVR, both from Steam, on Windows 10 or 11
- A headset with **Touch-style controllers** (Quest 2 / 3 / Pro, Rift S). It is developed and tested on a **Quest 3 with ALVR**. Index and Vive controllers still have the old bindings without grabbing, so most of this will not work with them yet.
- A decent PC. An RTX 4060 laptop runs it at about 45 fps with reprojection at 90 Hz.

## Install

1. Download **`L4D2VR.zip`** from the [newest release](../../releases) and unpack it anywhere (not into the game folder).
2. Run **`Install.bat`**. It finds the game by itself, copies the mod, and builds the hands and arms **from your own game and SteamVR files**. That takes a few seconds.
3. Connect your headset, start SteamVR, and open **`L4D2 VR`** on your desktop.
4. Start a campaign yourself: single player, or *Play With Friends → Server Type: Local Server*.

Windows may warn about an unknown publisher, because the files are not signed. Everything that runs is in this repository.

`Uninstall.bat` removes the mod. Running a newer `Install.bat` updates it and keeps your settings.

### Good to know

- **You have to be the host.** Grabbing, holsters and most interactions run on the server, so they do not work on somebody else's.
- On a Quest, turn **hand tracking off** in the headset. Switching between hands and controllers makes buttons stick.
- Turn off *SteamVR Theater* for the game in Steam if it opens on a flat screen.

## Controls

| Button | What it does |
|---|---|
| **Grip** (either hand) | Hold it to grab and keep things. Let go at a holster to put them away, or anywhere else to drop or throw them. |
| **Trigger** | Fires what that hand holds. With an empty hand: takes a magazine from the belt, pulls slides, the lighter, cigarettes |
| **X** | Drops the magazine |
| **B** | Use (doors, ammo, buttons), closes the slide |
| **A** | Jump |
| **Y** | Pause |
| **Left stick** | Walk, click to crouch. Really crouching works too. |
| **Right stick** | Turn. Up shows the scores. Hold it down to measure your height again. |

### Holsters

| Where | What |
|---|---|
| Right shoulder | Main gun. A second one hangs on your chest. |
| Left shoulder | First aid kit, defibrillator, ammo pack |
| Right hip | Pistol or melee weapon |
| Left hip | Molotov, pipe bomb, bile |
| Middle of the chest | Pills, adrenaline |

## Features

### Hands and body
- Two independent hands, the fingers follow your controllers
- The arms of the survivor you play (or gloves, if you like those better)
- A body and legs when you look down, with the things you carry on it
- Hands and guns stop at walls instead of going through them
- Crouch by really crouching

### Carrying things
- Holsters on shoulders, hips and chest (see [Holsters](#holsters))
- Up to three long guns: on your back, on your chest and in your hand
- Pick up exactly what is under your hand
- Pass things from hand to hand, drop them, throw them
- Take items off a friend's body, or hand yours over

### Guns
- Two different guns in two hands, fired at the same time
- Dual pistols, each hand aims its own
- Hold a gun with both hands and rest the stock on your shoulder
- Recoil and weight that depend on the gun
- Barrels that heat up, glow and smoke
- Jams when the gun is too hot, cleared by pulling the slide
- A light on the gun and one on your chest
- A chainsaw that starts with its cord

### Reloading by hand
- Drop the magazine, take a new one from your belt, push it in
- Pull the slide yourself, or just a little to see if a round is chambered
- Load shotguns shell by shell and pump after every shot
- Rub the gun on your belt to reload with one hand
- Take magazines straight from an ammo pile
- Bullets in a dropped magazine are lost (can be turned off)
- The magazine in your hand shows how many bullets are left

### Scope and sights
- A real 4x scope that you look through
- Four sights to find and put on your guns: open sight, red dot tube, holographic, 3x
- Change the color of the dot

### Health and survival
- Wrap bandages around your arm or around a friend
- Put pills into your mouth, stab the adrenaline into your leg
- A wrist watch with health, ammo and your team
- Shaking hands, heavy breath, limping and dripping blood when you are hurt
- Pat out your burning clothes
- Wipe blood and bile off your face
- Ringing ears after explosions and shots in small rooms
- Visible breath on rainy maps

### Moving and the world
- Climb ladders by hand, and shoot with the other one
- Pull yourself up on ledges
- Push doors open or grab them
- Hold, drag and throw objects, and barricade doors with them

### Fire and bombs
- Light molotovs and pipe bombs with a lighter or a burning cigarette
- Pour fuel on the floor and light it
- Pour fuel over a zombie and light that

### Zombies
- Punch them, or hit them with the stock or the gun
- Hold one by the neck and use it as a shield
- Smash its head against a wall until it bursts
- Smash the heads of two zombies against each other
- Stuff a pipe bomb into its mouth and let it run
- Tear arms off bodies and drag bodies around
- Shake off whatever jumped on you
- Cut the Smoker's tongue, or pull him by it
- Blades get stuck and have to be pulled out
- Burn them with your cigarette

### Friends
- Take a friend's hand and pull them up
- Hand signs: stop, look, come here
- Slap them. After the third one they push back.
- Bots don't shoot the zombie that you are holding

### Nonsense
- **Cigarettes and cigars** that burn down, drop ash and smoke. Put one behind your ear, flick it away or stub it out on a wall.
- **Blow smoke** at friends: they cough and complain
- **Rope traps** between two walls that zombies trip over. Spare ropes go around your arms.
- **Buckets** for the heads of zombies and friends. A zombie that can't see gets lost.
- **Bloody hands** leave prints on walls, and you can write with a finger
- **A radio** that plays your own music from `Left 4 Dead 2\VR\music`, sits on your shoulder, and attracts zombies on the ground. Trigger: on and off, hold it for the next song.
- **Bottles** to drink. They heal a little and make you dizzy.

## Settings

Open `Left 4 Dead 2\VR\config.txt`. Changes are used as soon as you save, even while playing. The most useful ones:

| Setting | |
|---|---|
| `SnapTurning`, `SnapTurnAngle`, `TurnSpeed` | How you turn |
| `GunAngle` | How far guns point down, in degrees. Change it if aiming feels off. |
| `Recoil`, `WeaponWeight` | `1.0` is normal, `0` is off |
| `ManualReload`, `PumpAction`, `GunJams` | `false` for simpler guns |
| `LoseMagazineAmmo` | `false` keeps the bullets of a dropped magazine |
| `VRArms` | `false` shows gloves instead of the survivor's arms |

Every other feature has a switch with a name that says what it is, such as `Cigarettes`, `TearArms` or `Ropes`.

## Problems

| Problem | Try this |
|---|---|
| No hands | Run `Install.bat` again. It says what it could not build. |
| "There is another d3d9.dll" | An older VR mod or a graphics tool is in the game folder. Move that file away. |
| Low fps | Lower the resolution in SteamVR and the game's video settings, and set the headset to 72 Hz |
| Crash | Turn off workshop add-ons first. Then look at the end of `vrmod_log.txt` in the game folder, it shows what the mod did last. |

## Build it yourself

You need Git and Visual Studio 2022 with *Desktop development with C++*.

```
git clone --recurse-submodules https://github.com/K3tR0n/l4d2vr.git
cd l4d2vr
build.bat
```

This makes `Release\L4D2VR.zip`. `build.bat` also applies `patches/dxvk-scope.patch`, which the scope needs, so run it once before you build in Visual Studio.

| Folder | |
|---|---|
| `L4D2VR/` | The mod. `vr_grab` hands and holsters, `vr_reload` guns, `vr_action` zombies and friends, `vr_fun` ropes and paint |
| `L4D2VR/scripts/l4d2vr.nut` | The part that runs on the game's server |
| `installer/` | Installer, launcher, and the program that builds the hands |
| `TASARIM.md` | Design notes (Turkish) |

## Thanks

Hands Edition is made by **[K3tR0n](https://github.com/K3tR0n)**. It would not exist without:

- **[sd805](https://github.com/sd805)**, who made the VR mod that all of this is built on: [sd805/l4d2vr](https://github.com/sd805/l4d2vr). Thank you, and thanks to everybody who contributed to it.
- **[keyou91](https://github.com/keyou91)**, whose hand rendering ours is based on: [keyou91/l4d2vr](https://github.com/keyou91/l4d2vr). Thank you!

It also uses [dxvk](https://github.com/doitsujin/dxvk), [VirtualFortress2](https://github.com/PinkMilkProductions/VirtualFortress2), [gmcl_openvr](https://github.com/Planimeter/gmcl_openvr/), [source-sdk-2013](https://github.com/ValveSoftware/source-sdk-2013/), [MinHook](https://github.com/TsudaKageyu/minhook) and [OpenVR](https://github.com/ValveSoftware/openvr).

The original project has no license, so this fork can't grant you one either. The code belongs to its authors. Left 4 Dead 2 and SteamVR belong to Valve, this is a fan project that has nothing to do with them, and no files of the game are included.
