<p align="center">
  <img src="assets/icon.png" alt="SaveGram icon" width="160">
</p>

<h1 align="center">SaveGram</h1>

<p align="center">Homebrew for Nintendo Switch. It sends your save data to a Telegram chat through a bot.</p>

## Features

- Lists the account save data of all users, with game icon and user name.
- All saves are marked on the first start. Mark or unmark one save, or all saves at the same time.
- Send the marked saves in one ZIP file.
- Send only the highlighted save in its own ZIP file.
- Send mode: manual only, each time the app opens, or after an interval (12 h, 1 day, 3 days, 1 week, 30 days). When an automatic send is due at the start of the app, a dialog counts down 5 seconds first.
- Settings screen: write the bot token and chat ID with the system keyboard or on your phone (QR code), detect the chat ID, test the bot. On the first start it is a setup screen with a **Save and continue** button.
- Cancel a send with **B**.
- Full touch screen control.
- Status in the header: the connection (Wi-Fi with signal bars, Wired, or No internet) and the bot ("Bot online" when Telegram accepts the token, else wrong token or offline).

## Controls

| Button | Action |
| --- | --- |
| Up / Down | Move one row |
| Left / Right | Move one page |
| A | Mark or unmark the highlighted save (the legend shows which) |
| Y | Mark all saves, or unmark all saves (the legend shows which) |
| X | Open the More menu |
| + | Send all marked saves (one ZIP) |
| − | Open the settings |

Each send that you start asks first. A dialog shows the saves and users to send. Push **A** to send or **B** to cancel. The buttons are in the dialog: you can tap them. The bot commands do not ask.

An automatic send does not start at once. When it is due at the start of the app, the dialog "Automatic backup in 5 s" shows the saves and counts down. Push **A** (**Send now**) to send at once. Push **B** to cancel: nothing is sent, `last_sent` does not change, and the send is due again at the next start. At 0 the app sends. A bot command that starts a job closes the dialog.

In the settings screen: **Up / Down** move (hold to move fast), **A** selects or edits an item, **Left / Right** change the send mode, **B** goes back. The first row, **Set up with your phone**, is the easiest way to enter the values: it shows a QR code (see "Set up with your phone"). The **Detect** button is on the Chat ID row, right before the chat ID value. It works only when a bot token is set: without a token it is grey. When the cursor comes to the Chat ID row, the focus starts on **Detect** if a token is set. A tap on **Detect** detects the chat ID. A tap on the rest of the row edits the value. **Left** and **Right** move the focus between **Detect** and the value. An outline marks the part that has the focus. **A** on **Detect** (or **Y** on the row) detects the chat ID. **A** on the value edits it. Detect waits up to 60 seconds for a new private message: a dialog shows "Send /start to @your_bot in Telegram" and the seconds left. Push **B** to cancel the wait. Telegram removes the messages that SaveGram already read, so a new message is necessary. A chat that SaveGram saw in this session is used at once. When the time is over, the app says "No new message from your chat". Then send `/start` to the bot and push **Detect** again. During a send, **B** cancels it.

The More menu works on the highlighted save. The first item, **Send this save**, sends only that save. Two items mark all saves of the same game or of the same user. They add to the marked saves. **Restore this save from Telegram** replaces the highlighted save (see Restore in SaveGram). The menu does not open when the list has no saves. Push the HOME button to leave SaveGram. If it keeps running in the background, close it from the HOME menu. In the menu, **Up / Down** move (hold to move fast), **A** selects, and **B** or **X** closes the menu. A toast shows how many saves are marked.

### Touch screen

You can use the app with the touch screen only:

- Tap a save to mark or unmark it. Drag the list up or down to scroll.
- Tap a button in the legend at the bottom to do its action.
- In the settings screen, tap an item to select it. Tap `<` or `>` to change the interval.
- In the More menu, tap an item to select it. Tap outside the menu to close it.
- In the send dialog, the countdown dialog and the Detect wait dialog, tap the buttons inside the dialog. Tap outside the dialog to cancel.
- In the Restore screen, tap a ZIP to download it. Tap a folder to select it. Drag the list up or down to scroll. In the confirm dialog, tap **Restore** inside the dialog, or tap outside the dialog to go back.
- During a send, tap **Cancel** to stop it.

## Setup

1. In Telegram, open **@BotFather** and send `/newbot`. Copy the token.
2. Open a chat with your new bot and send `/start`.
3. Copy `SaveGram.nro` to `sdmc:/switch/SaveGram/SaveGram.nro`.
4. Write the token. Use one of these three methods:
   - In the app: start SaveGram. The setup screen opens. Select **Bot token** and write the token.
   - On your phone: select **Set up with your phone** and scan the QR code (see "Set up with your phone").
   - On a PC: start SaveGram one time, so that it creates `sdmc:/switch/SaveGram/config.ini`. Then write the token in `bot_token`.
5. When the header shows "Bot online", send `/start` to your bot in Telegram. SaveGram finds the chat in about 5 seconds and saves it. You can also push **Detect** (or **Y**) on the Chat ID row, then send `/start` within 60 seconds. **Detect** needs the token from step 4.
6. Select **Test bot**. Make sure that the message arrives in Telegram.
7. Select **Save and continue**. The list of saves opens.

Example `sdmc:/switch/SaveGram/config.ini`:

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

## Set up with your phone

You can write the bot token and the chat ID on your phone, in place of the Switch keyboard.

1. On the Switch, connect to Wi-Fi. Open **Settings** (**-**) and select **Set up with your phone** (the first row).
2. Connect your phone to the same Wi-Fi. Scan the QR code with the phone camera. You can also type the address that the screen shows.
3. In the page, write the bot token. An empty token field keeps the current token. The field shows the masked token (`123456789:****wxyz`). The page never shows the full token.
4. Push **Save**. The Switch saves the values and shows a message. The header shows "Bot online" when Telegram accepts the token.
5. To find the chat ID, push **Detect** and send `/start` to your bot in Telegram. The page shows the chat when SaveGram finds it. An empty chat ID field keeps the current chat ID.
6. On the Switch, push **B** to close the screen.

Notes:

- It works only in the local network. The Switch and the phone must use the same Wi-Fi. The address has a secret key. The key is new each time you open the screen. A request without the right key gets "403 Forbidden".
- The page uses HTTP without TLS. The token goes as plain text inside your local network. Use this only in a network that you trust.
- The server runs only while the screen is open. It stops when you close the screen. The default port is 8080. If it is in use, SaveGram uses a port from 8081 to 8089, and the address shows it.
- **Save** and **Detect** are refused while a job (send, download, restore, Test bot) runs. The page then says that the Switch is busy.
- **Detect** waits 60 seconds for your `/start`. The Switch shows the same wait dialog, and **B** on the Switch cancels it. When the 60 seconds end, the page says that no chat was found.

The app writes all values when you change them in the settings screen. It also writes `last_sent` and `selected`. Automatic detection accepts only private chats. For a group or a channel where the bot is a member, write its chat ID by hand.

## Bot commands

You can control SaveGram from the Telegram chat with your bot. When the bot goes online, SaveGram sets the command list, so Telegram shows it when you type `/`.

| Command | Action |
| --- | --- |
| `/backup` | Send the marked saves, as the **+** button does |
| `/backup_all` | Send all saves |
| `/list` | List the games, the users and the save dates |
| `/status` | Show the send mode, the last send and the number of marked saves |
| `/help` | Show the command list |

- SaveGram answers only the chat that is saved as `chat_id`. Other chats get no answer.
- If a job (send, download, restore, Test bot) runs, SaveGram answers "SaveGram is busy. Try again later."
- If a send that you started with a command fails, SaveGram writes the error in the chat.
- SaveGram must be open on the Switch. It reads the chat every 5 seconds. A closed SaveGram cannot answer.
- Telegram keeps the commands that you send while SaveGram is closed for 24 hours. SaveGram runs them when it opens.

## ZIP layout

SaveGram chooses the layout by the number of saves in the send. The button does not matter.

ZIP with one save (for example Send this save, or **+** with one marked save). The save files are at the root, as in a JKSV ZIP backup:

```
Game_20261126_1830.zip
├── save_file_1
└── folder/save_file_2
```

ZIP with more than one save. There is one folder for each save:

```
SaveGram_20261126_1830.zip
├── Game A [User]/...save files...
└── Game B [User]/...save files...
```

The content of each folder is the save data root. It is the same as a JKSV backup folder.

## Restore in SaveGram

SaveGram can put a ZIP from Telegram back into a save. It replaces the save data of the game. It reads SaveGram ZIPs and JKSV ZIPs.

1. Find the ZIP in Telegram. It can be a message that SaveGram sent, or a JKSV ZIP.
2. Forward the ZIP to your bot. SaveGram must be open on the Switch.
3. In SaveGram, highlight the save that you want to replace. Push **X** to open the More menu.
4. Select **Restore this save from Telegram**. The list shows the ZIP files that the saved chat sent to the bot, newest first. A new ZIP shows in a few seconds.
5. Select the ZIP. SaveGram downloads it.
6. If the ZIP has more than one save, select the folder. The folder of the highlighted save is selected first.
7. Read the confirm screen. It shows the game, the user, the ZIP, the number of files and the size. Push **A** to restore or **B** to cancel.
8. Wait until the result shows. Do not turn off the console.

What SaveGram does, in this order:

1. It checks that the new ZIP can be read without errors.
2. It copies the current save to `sdmc:/switch/SaveGram/restore-backup/<game> [<user>] <date>_<time>.zip`. The ZIP has the save files at the root, as in a JKSV ZIP. If this copy fails, SaveGram stops and does not change the save. SaveGram keeps this copy.
3. It checks that the copy can be read without errors.
4. It deletes the files of the save and writes the files of the ZIP. It commits the save after each deleted item, and after each folder. SaveGram writes a big file in parts that fit the journal of the save, and commits after each part.
5. If an error stops the restore, SaveGram writes the copy back into the save. The result says "The old save is back." If this also fails, the result shows the path of the copy.

**B** cancels until the save starts to change (steps 1 to 3, and the download). From step 4, **B** does nothing.

When SaveGram runs from the Album (applet mode), the HOME button is not blocked during a restore. Do not close SaveGram or turn off the console while it writes the save.

Limits:

- A bot can download files of 20 MB maximum. For a bigger file, SaveGram shows an error.
- Telegram keeps a bot update for 24 hours. If the ZIP is older, forward it to the bot again. SaveGram shows only ZIP files (names that end with `.zip`) from the saved chat.
- SaveGram refuses a ZIP that has an unsafe path, a file and a folder with the same name, names that differ only in letter case, or no files. It reads stored and deflate ZIP files only, without encryption and without ZIP64.
- Empty folders of the old save are not in the safety copy.
- SaveGram writes the download to `sdmc:/switch/SaveGram/restore.zip`. It deletes the file when the restore ends, when you go back, and when SaveGram starts. During a restore, it also uses `restore-file.tmp` in the same folder.
- Not tested on a console yet. Make a JKSV backup of the save first.

## Restore with JKSV

### ZIP with one save

1. Download the ZIP from Telegram.
2. Copy the ZIP file into the JKSV folder of the game on the SD card. The path is `sdmc:/JKSV/<game title>/`.
3. Open JKSV.
4. Select the user and the game.
5. Select the ZIP in the backup list and restore it.

If the JKSV folder of the game does not exist, make a backup of that game in JKSV first. JKSV then creates the folder.

JKSV can show a message about missing meta data (`.nx_save_meta.bin`). A SaveGram ZIP does not have this file. The restore continues.

### ZIP with more than one save

1. Extract the ZIP on a PC.
2. Copy the `Game [User]` folder into the JKSV folder of the game. The path is `sdmc:/JKSV/<game title>/`.
3. Open JKSV and select the user and the game.
4. Select the folder in the backup list and restore it.

To restore from a ZIP file instead, make a new ZIP of the content of the folder. Put the save files at the root of the ZIP.

### What was verified

- JKSV source code (J-D-K/JKSV, commit d39fd80, 2 Dec 2025): `source/tasks/backup.cpp` makes a backup from `save:/`. `source/fs/MiniZip.cpp` (`open_new_file`) cuts the path up to the first `/`. A ZIP has the save files at the root, without a folder.
- JKSV source code: `source/tasks/backup.cpp` (lines 318-328) deletes the save and copies the ZIP to `save:/`. A backup folder holds the save root.
- JKSV source code: the backups of a game are in `sdmc:/JKSV/<game title>/`. `TitleInfo.cpp` (`get_path_safe_title`) removes special characters from the title. It uses the title ID if the title is not usable.
- Source only, not tested on a console: JKSV continues the restore after the missing meta data message.
- Not tested on a console: restore with JKSV. Restore replaces the save data of the game. Make a JKSV backup first.

## Limits

- SaveGram needs an internet connection. The header shows the connection state. Without a connection, a send fails in about 1 second with "Cannot reach Telegram. Check the internet connection.". A failed automatic backup runs again at the next start.
- The header state comes from the system connection test. If you block Nintendo servers (DNS-MITM, 90DNS), the header can show "No internet" while Telegram works. SaveGram always tries to send, so this does not stop your backups.
- Telegram bots can upload files of 50 MB maximum. If the ZIP is bigger, SaveGram shows an error and does not send it.
- Only account save data. Device, BCAT and system save data are not included.
- SaveGram writes the temporary ZIP to `sdmc:/switch/SaveGram/upload.zip` and deletes it after the send.

## Build

Install devkitPro, then the packages:

```sh
dkp-pacman -S switch-dev switch-sdl2 switch-sdl2_ttf switch-sdl2_image switch-curl switch-zlib
make
```

Or use Docker:

```sh
docker run --rm -v "$PWD:/src" -w /src devkitpro/devkita64 make
```

### Test on the Switch over the network

Use nxlink to start a new build on the Switch without the SD card. The app log shows on the PC.

1. Connect the Switch and the PC to the same network.
2. On the Switch, open the Homebrew Menu and push **Y**. The screen shows the IP address of the Switch.
3. On the PC, run the script with that address:

```sh
scripts/send.sh 192.168.1.118
```

The script builds the app in Docker, sends it and starts it. It tries again every 3 seconds until the netloader accepts the app. Do not test the port with another tool: an empty connection stops the netloader. The app log shows in the terminal: each message on the screen, each save that SaveGram copies, and each mount error. Push Ctrl+C to stop the log. The script needs Python on the PC: Python receives the log on port 28771. The first time, Windows can ask you to allow Python through the firewall. Select private networks.

## Tests

The tests run on the PC. They need no Switch and no libnx. They test the ZIP writer, the ZIP reader, the restore plan, the JSON and Telegram update parsers, and the web setup parser.

```sh
sh tests/run.sh
```

The script needs `g++`, zlib (`libz`), `python3` and the Info-ZIP `zip` tool. It builds each test with AddressSanitizer and UndefinedBehaviorSanitizer. It exits with a non-zero code if one test fails. It writes temporary files to a temp folder and removes them at the end.

## Releases

GitHub Actions runs the tests and builds `SaveGram.nro` for each push to `main` and each pull request. The build is a workflow artifact.

To make a release, push a tag with the form `vX.Y.Z`. When the tests and the build pass, the workflow makes a GitHub release for the tag and attaches `SaveGram.nro`.

```sh
git tag v1.0.0
git push origin v1.0.0
```

## License

SaveGram uses the MIT license. See [LICENSE](LICENSE). The QR code library in `source/third_party/` has its own MIT header.
