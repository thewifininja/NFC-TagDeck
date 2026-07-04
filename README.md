# TagDeck

**A fast NFC deck and carousel for Flipper Zero.**

TagDeck loads a folder of Flipper `.nfc` files, starts emulating the selected
file, and lets you move between files without repeatedly returning to the file
browser. It is designed for collections where quick switching matters.

## Features

- Browse NFC files directly from the Flipper SD card
- Treat any folder of `.nfc` files as a deck
- Start on the file selected in the browser
- Cycle forward and backward with wraparound
- Pause and resume emulation without unloading the file
- Display the current filename, NFC protocol, and deck position
- Sort filenames case-insensitively
- Clean up displayed names by hiding `.nfc` and replacing underscores with spaces
- Return to the current browser location with Back
- Blink the notification LED magenta while emulation is active
- Optional in-memory Amiibo serial randomization using a user-supplied key file
- Never overwrite or modify the source `.nfc` files

TagDeck uses the NFC loaders and listeners provided by the installed Flipper
firmware. Files that work in the stock NFC app should generally work in
TagDeck when their protocol supports emulation.

## Installation

### Using the prebuilt FAP

1. Download `tagdeck.fap` from the latest release.
2. Connect your Flipper Zero and open its SD card with qFlipper or another
   file manager.
3. Copy the FAP to:

   ```text
   /ext/apps/NFC/tagdeck.fap
   ```

4. On the Flipper, open **Apps → NFC → TagDeck**.

FAP compatibility is tied to the firmware API. If the Flipper reports that the
app is incompatible, install a build made for your firmware or rebuild it with
a matching SDK.

### Installing with uFBT

With the Flipper connected over USB:

```sh
ufbt launch
```

This builds, installs, and launches TagDeck.

## Using TagDeck

1. Open TagDeck.
2. Select **Load files**.
3. Browse to a folder containing `.nfc` files.
4. Select the file you want to start with.

The Flipper file browser returns files rather than folders, so the selected
file determines both the deck folder and the starting position. Only files in
that folder are loaded; subfolders are not scanned.

### Controls

| Button | Action |
|---|---|
| Up | Previous file |
| Down | Next file |
| OK | Pause or resume emulation |
| Right | Generate a new in-memory Amiibo serial |
| Back | Stop emulation and return to the file browser |

The deck wraps at both ends. Cancelling the file browser returns to the TagDeck
start menu. Pressing Back from the start menu exits the app.

## Amiibo serial randomization

TagDeck can generate a new in-memory serial for compatible NTAG215 Amiibo
dumps. This updates the linked identity data together:

- NTAG UID and BCC bytes
- UID-derived NTAG password
- Amiibo encryption
- Amiibo HMAC authentication data

The selected `.nfc` file is never changed. Loading another file, cycling away
and back, or restarting TagDeck restores the serial stored in the original
file.

### Supplying `key_retail.bin`

Serial randomization requires a valid 160-byte `key_retail.bin` supplied by
the user. TagDeck does not contain, download, or distribute Nintendo keys.

Copy your legally obtained key file to:

```text
/ext/apps_data/tagdeck/key_retail.bin
```

If the key is missing or invalid, TagDeck displays an error and continues
emulating the original data.

Compatibility may vary by game, console, firmware version, and dump. Use this
feature only with data and keys you are authorized to use.

## Building from source

### uFBT

Create a virtual environment and install the official micro Flipper Build
Tool:

```sh
python3 -m venv .venv
.venv/bin/python -m pip install --upgrade pip ufbt
.venv/bin/ufbt
```

Build output:

```text
dist/tagdeck.fap
```

Build and launch on a connected Flipper:

```sh
.venv/bin/ufbt launch
```

### Official firmware checkout

Copy or symlink the repository into the firmware tree:

```text
flipperzero-firmware/applications_user/tagdeck
```

Then run from the firmware root:

```sh
./fbt fap_tagdeck
```

Always use an SDK compatible with the firmware installed on the target
Flipper.

## Supported NFC behavior

TagDeck directly emulates the protocols exposed by the official firmware NFC
listener, including:

- ISO14443-3A
- ISO14443-4A
- ISO15693-3
- MIFARE Ultralight and NTAG
- MIFARE Classic
- SLIX
- FeliCa

As in the stock NFC app, MIFARE DESFire and MIFARE Plus use ISO14443-4A
UID-only emulation. Files whose protocols do not have a firmware listener are
reported as unsupported instead of being started.

Reader-driven changes and Amiibo serial randomization remain in memory.
TagDeck does not write tags and does not save changes back to `.nfc` files.

## Project structure

```text
application.fam         FAP manifest
tagdeck.c               UI, input, navigation, and application lifecycle
tagdeck_deck.c/.h       Folder scanning, sorting, and deck management
tagdeck_emulator.c/.h   NFC loading and emulation controller
tagdeck_amiibo.c/.h     Optional Amiibo cryptography and serial randomization
images/                 FAP icon assets
```

## Credits

TagDeck is built for the
[Flipper Zero firmware](https://github.com/flipperdevices/flipperzero-firmware)
and uses its public NFC, GUI, storage, notification, and cryptography APIs.

The Amiibo cryptographic implementation is adapted from the MIT-licensed
[amiitool](https://github.com/socram8888/amiitool) project. The complete
third-party notice is included in
[`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md).

Nintendo, Amiibo, Flipper Zero, and other names are trademarks of their
respective owners. TagDeck is an independent community project and is not
affiliated with or endorsed by Nintendo or Flipper Devices.
