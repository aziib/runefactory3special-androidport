<p align="center">
  <img src="docs/images/banner.png" alt="Rune Factory 3 Special, Android port with dual screen support" width="100%">
</p>

<p align="center">
  <a href="https://github.com/aziib/runefactory3special-androidport/releases/latest"><img src="https://img.shields.io/github/v/release/aziib/runefactory3special-androidport?style=for-the-badge&color=b5283f&label=Download" alt="Download"></a>
  <img src="https://img.shields.io/badge/Android-10%2B%20%C2%B7%20ARM64-3ddc84?style=for-the-badge&logo=android&logoColor=white" alt="Android 10 or newer, ARM64">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPLv3-3b7ddd?style=for-the-badge" alt="GPLv3"></a>
  <a href="https://github.com/sponsors/aziib"><img src="https://img.shields.io/badge/Sponsor-GitHub-ea4aaa?style=for-the-badge&logo=githubsponsors&logoColor=white" alt="GitHub Sponsors"></a>
  <a href="https://ko-fi.com/megaaziib"><img src="https://img.shields.io/badge/Donate-Ko--fi-ff5e5b?style=for-the-badge&logo=kofi&logoColor=white" alt="Ko-fi"></a>
</p>

> [!NOTE]
> **👋 This is my second recompilation project!** My first one is the [Rune Factory 4 Special Android port](https://github.com/aziib/runefactory4special-androidport).
> If you enjoy it and want to help me make more recomp projects, you can [become my GitHub sponsor](https://github.com/sponsors/aziib) or [donate on Ko-fi](https://ko-fi.com/megaaziib). Thank you! 💚

This is an unofficial Android port of the **PC (Steam) version of Rune Factory 3 Special**. It is not a Windows emulator such as Wine or Box64. The app translates the game's own x86-64 code to ARM64 on your device, and replaces the Windows, graphics, sound and controller parts with Android ones.

> [!IMPORTANT]
> **You need your own copy of the game.** No game data or game program is included. [Buy Rune Factory 3 Special on Steam](https://store.steampowered.com/app/2243710/Rune_Factory_3_Special/).

## 🎮 Dual screen support

The second screen brings back the idea of the Nintendo DS bottom screen. It is made for dual screen handhelds such as the **Retroid Pocket Duo**, **AYN Thor** and **AYANEO Pocket DS**.

<p align="center">
  <img src="docs/images/dual-screen-devices.png" alt="Illustration of the port on the Retroid Pocket Duo, AYN Thor and AYANEO Pocket DS" width="100%">
</p>

<p align="center"><sub>Real pictures from the port, placed in simple drawings of the devices. These are not photos.</sub></p>

The Retroid Pocket Duo is the device used for testing. The AYN Thor and AYANEO Pocket DS use the same standard Android second display, but I have not tested them myself yet. If you own one, please [tell me how it runs](https://github.com/aziib/runefactory3special-androidport/issues).

<p align="center">
  <img src="docs/images/second-screen.png" alt="Second screen showing the live map, an item description and the title screen logo" width="100%">
</p>

- **Live map** with you and the townspeople on it, plus date, time, weather, level, HP, RP and gold
- **Quick bar** for tools, abilities and items: tap the arrows to choose, then tap the picture to equip or use it
- **Descriptions** with picture, facts and stat changes for the item you have selected in the menu
- **Menu and Close** as touch buttons
- **Dark theme with the logo** on the title screen and in story scenes, with small animations

While you type a name, the second screen hides so that the Android keyboard stays visible.

No second screen? The game plays normally on one screen.

## ✨ Features

- Runs from your own Steam game folder, with no game files in the app
- Ran at about 60 fps on the Retroid Pocket Duo in my tests
- Import and export saves as a zip
- Nintendo, Xbox or PlayStation button layout, with matching button pictures
- Touch buttons that hide when a gamepad is connected, with adjustable opacity
- Press Android **Back** while playing to open the port's settings
- Optional frame rate display
- DLC that is in your own Steam game folder works: Another Episode, Swimsuit Mode and the outfits
- Built-in cheats, all off by default, for every start or only while playing ([list](#-cheats))

## 🪄 Cheats

There are two ways to turn cheats on:

- **On the start screen:** open **Cheats** and choose what should be on. The app remembers it, and the game starts with those cheats.
- **While playing:** press Android **Back** and open **Cheats**. These changes count until you close the game. Gold, lumber and item amounts can only be changed here.

| Group | Cheats |
| --- | --- |
| Player | God mode, infinite HP, infinite RP, infinite HP for companions, one hit kill, damage you deal, defense |
| Time | Freeze the time of day, time of day speed, game speed |
| Money and lumber | Set gold and lumber |
| Farm and items | Crops grow at once, crops are watered every morning, infinite water in the watering can, amount of the selected item |
| Experience | Max or multiplied experience and skill experience |
| Friendship | Max or multiplied friendship |

> [!NOTE]
> Gold, lumber, time of day and game speed are tested. The other cheats are new and not all of them are tested in the game yet. Please report the ones that do not work.

> [!WARNING]
> What you gain with a cheat is saved with your game. Use **Export saves to a zip** first, so that you can go back.

## 📱 Setup

**You need:** an ARM64 device with Android 10 or newer and OpenGL ES 3.2, about 3 GB of free space, and the Steam version of the game.

### 1. Copy the game to your device

1. Install Rune Factory 3 Special on your PC with Steam.
2. In Steam, right-click the game, then choose **Manage → Browse local files**.
3. Copy the whole `Rune Factory 3 Special` folder to your device's storage or memory card. The folder must contain `Rune Factory 3 Special.exe`, `GameAssembly.dll`, `UnityPlayer.dll` and the `Rune Factory 3 Special_Data` folder.

Use the folder exactly as Steam installs it. The app does not accept a copy with a changed `steam_api64.dll`.

### 2. Install the app and choose the folder

1. Download the APK from the [latest release](https://github.com/aziib/runefactory3special-androidport/releases/latest) and install it. Android may ask you to allow installing from this source.
2. Open the app and tap **Choose the PC game folder**.
3. Allow file access when Android asks. The app reads the game straight from your folder.
4. Tap **Choose the PC game folder** again if needed, and select the folder you copied. The app checks the files and shows what it found. Tap **Use this folder**.

### 3. Import your save (optional)

1. On your PC, press <kbd>Win</kbd> + <kbd>R</kbd> and open `%APPDATA%\Rune Factory 3 Special`. Your saves are in the folder with a long number.
2. Put the `.sav` files in a zip. They have names like `SaveData0.sav` and `SaveSystem.sav`.
3. Copy the zip to your device and tap **Import saves from a zip**.

**Export saves to a zip** lets you make a backup or take your progress back to the PC.

> [!WARNING]
> Uninstalling the app can delete its saves. Export them first.

### 4. Play

1. Set **Button layout** to Nintendo, Xbox or PlayStation.
2. On a dual screen device, turn **Second screen** on.
3. Tap **Start game**. The first start prepares the game for your device and takes longer.

## 🔨 Build it yourself

You need:

| Tool | Version |
| --- | --- |
| JDK | 11 or newer (17 used) |
| CMake and Ninja | CMake 3.20 or newer |
| Android SDK build-tools | 36.0.0 |
| Android SDK platform | 36 |
| Android NDK | 28.2.13676358 |
| Bash | Git Bash on Windows, or the normal shell on Linux and macOS |

With Android's `sdkmanager` you can install the Android parts like this:

```bash
sdkmanager "build-tools;36.0.0" "platforms;android-36" "ndk;28.2.13676358"
```

Then build:

```bash
git clone https://github.com/aziib/runefactory3special-androidport
cd runefactory3special-androidport
export ANDROID_HOME=/path/to/android-sdk
bash android/build.sh
```

The script writes the app to `dist/rf3s-port.apk`. It downloads nothing. No game files are needed to build. I have only built it on Windows so far.

The first build makes your own signing key, `android/debug.keystore`. Android does not install your build over the released APK, because the keys differ. Export your saves, uninstall the old app, then install yours.

### What is in the source

| Folder | What it does |
| --- | --- |
| `recomp/` | Reads the PC program files and translates their x86-64 code to ARM64 |
| `runtime/` | Stands in for Windows, Direct3D 11, sound, controllers and Steam, and reads the second screen's data from the game |
| `android/` | Start screen, settings, cheat pages, touch buttons, second screen and the build script |
| `third_party/` | Zydis and bcdec |

## 🐞 Known limits

- This is an early version. Only the first part of the story has been tested, so keep backups of your saves.
- The app is made for the Steam version of the game, version 1.0.4. Other versions may not work.
- Steam does not run on Android. There are no achievements and no cloud saves, so move saves with the zip import and export.
- Only tested on the Retroid Pocket Duo. If it crashes or looks wrong on your device, please [open an issue](https://github.com/aziib/runefactory3special-androidport/issues) with your device name and `Android/data/com.rama.rf3s/files/log.txt`, copied before you start the game again.

## 💚 Support

This is my second recompilation project, after [Rune Factory 4 Special](https://github.com/aziib/runefactory4special-androidport), and I would love to make more. If you want to support that:

- [Become my GitHub sponsor](https://github.com/sponsors/aziib)
- [Donate on Ko-fi](https://ko-fi.com/megaaziib)
- Star the repository and report problems you find

## 📄 License and credits

The source code of this port is under the [GNU GPL v3](LICENSE). It uses [Zydis](https://github.com/zyantific/zydis) (MIT) and [bcdec](https://github.com/iOrange/bcdec) (see its license file). The cheats follow the ideas of FLiNG's PC trainer, rebuilt for this port. No part of the trainer is included.

This is a fan project. It is not made, approved or supported by Marvelous, XSEED Games or Valve. Rune Factory 3 Special, its logo, its artwork and the game pictures shown here belong to Marvelous Inc. and its licensors, and are not covered by the GPL.
