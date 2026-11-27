<h1 align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/banner-dark.png">
    <img src="assets/banner-light.png" alt="SaveGram" width="328">
  </picture>
</h1>

<p align="center">Back up your Switch saves to your own Telegram bot, and restore them.</p>

## Features

- Send saves to a Telegram chat through your own bot: one save, or many saves in one ZIP.
- JKSV-compatible ZIPs.
- Automatic backup when the app opens, or after an interval.
- Restore a save from Telegram inside the app.
- Bot commands from the chat: `/backup`, `/list`, `/status` and more.
- Easy setup from your phone with a QR code.

## Setup

1. In Telegram, open **@BotFather** and send `/newbot`. Copy the token.
2. Open a chat with your new bot and send `/start`.
3. Copy `SaveGram.nro` to `sdmc:/switch/SaveGram/SaveGram.nro`.
4. Start SaveGram. Write the bot token in the setup screen, or use **Set up with your phone**.
5. Send `/start` to your bot. SaveGram finds the chat in about 5 seconds.
6. Select **Test bot**, then **Save and continue**.

SaveGram keeps the settings in `sdmc:/switch/SaveGram/config.ini`:

```ini
[telegram]
bot_token=123456789:ABCdefGhIJKlmNoPQRstuVWXyz
chat_id=987654321

[backup]
; -1 = manual only, 0 = each time the app opens, N = every N hours
interval_hours=-1
last_sent=0
selected=
```

### Set up with your phone

1. On the Switch, connect to Wi-Fi. Push **-** (Settings) and select **Set up with your phone**.
2. Connect your phone to the same Wi-Fi. Scan the QR code.
3. Write the bot token in the page. Push **Detect** and send `/start` to your bot to find the chat ID.
4. Push **Save**.

The page uses plain HTTP, and only in your local network. Use it only on a network that you trust.

## Use

Push **A** to mark a save. Push **Y** to mark all saves. Push **X** for the More menu. Push **+** to send the marked saves.

## Bot commands

SaveGram must be open on the Switch. It answers only the chat that is saved as `chat_id`.

| Command | Action |
| --- | --- |
| `/backup` | Send the marked saves |
| `/backup_all` | Send all saves |
| `/list` | List the games, the users and the save dates |
| `/status` | Show the send mode, the last send and the marked saves |
| `/help` | Show the command list |

## ZIP layout

A send with one save makes a ZIP with the save files at the root, as in a JKSV backup:

```
Game_20261126_1830.zip
├── save_file_1
└── folder/save_file_2
```

A send with more than one save makes one folder for each save:

```
SaveGram_20261126_1830.zip
├── Game A [User]/...save files...
└── Game B [User]/...save files...
```

## Restore in SaveGram

1. Forward the ZIP to your bot in Telegram.
2. In SaveGram, highlight the save to replace. Push **X** and select **Restore this save from Telegram**.
3. Select the ZIP. If it has more than one save, select the folder.
4. Read the confirm screen. Push **A** to restore.

SaveGram first saves a copy of the current save to `sdmc:/switch/SaveGram/restore-backup/`. If the restore fails, it puts the copy back. Try it first with a save that is not important.

A bot can download files of 20 MB maximum. Telegram keeps a bot update for 24 hours.

## Restore with JKSV

### ZIP with one save

1. Download the ZIP from Telegram.
2. Copy it into `sdmc:/JKSV/<game title>/` on the SD card.
3. In JKSV, select the user and the game. Select the ZIP and restore it.

### ZIP with more than one save

1. Extract the ZIP on a PC.
2. Copy the `Game [User]` folder into `sdmc:/JKSV/<game title>/`.
3. In JKSV, select the user and the game. Select the folder and restore it.

If the JKSV folder of the game does not exist, make a backup of that game in JKSV first.

## Build

Install devkitPro and the packages, then run `make`:

```sh
dkp-pacman -S switch-dev switch-sdl2 switch-sdl2_ttf switch-sdl2_image switch-curl switch-zlib
make
```

Or use Docker:

```sh
docker run --rm -v "$PWD:/src" -w /src devkitpro/devkita64 make
```

To test a build on the Switch over the network, push **Y** in the Homebrew Menu and run `scripts/send.sh <switch-ip>`. The script needs Docker and Python.

## Tests

The tests run on the PC and need no Switch. They need `g++`, zlib, `python3` and the Info-ZIP `zip` tool.

```sh
sh tests/run.sh
```

## License

MIT. See [LICENSE](LICENSE).
