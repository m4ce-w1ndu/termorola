# Installing Termorola

Termorola runs on one phone only: the **Sony Xperia Z1 Compact, model D5503** (codename `amami`).
It won't install on any other model, including the Z1 (C6903) or the Z3 Compact.

> **Before you start**
> - Installing Termorola **erases everything on the phone** (apps, photos, accounts). Copy what you
>   want to keep to a computer first.
> - Unlocking the bootloader permanently deletes Sony's DRM keys from the phone (the "TA" partition).
>   Without them, Sony's own firmware loses some camera image processing and other licensed features,
>   even if you go back to stock later. Termorola doesn't use those keys. If you might go back to
>   stock, back the TA partition up *before* unlocking (search for "Z1 Compact TA backup").
> - Termorola is an early alpha. Read [what works](../README.md#what-works) first.

## What you need

- The phone, charged to at least 50 %.
- A USB cable that carries data (some charge-only cables don't).
- A computer running Windows, macOS or Linux.
- **Android platform-tools 29.0.6** (`adb` and `fastboot`). Use exactly this version: this phone's
  2013 bootloader hangs with recent `fastboot` versions. Download it from Google:
  [Windows](https://dl.google.com/android/repository/platform-tools_r29.0.6-windows.zip) ·
  [macOS](https://dl.google.com/android/repository/platform-tools_r29.0.6-darwin.zip) ·
  [Linux](https://dl.google.com/android/repository/platform-tools_r29.0.6-linux.zip).
  Unzip it and open a terminal (Windows: PowerShell) in the `platform-tools` folder. In the commands
  below, Windows users type `.\fastboot` and `.\adb`; macOS and Linux users type `./fastboot` and
  `./adb`.
- Windows only: Sony's fastboot driver for the Z1 Compact, or Google's USB driver, if `fastboot devices`
  shows nothing.

## Step 1: unlock the bootloader (once)

Skip this step if your bootloader is already unlocked.

1. On the phone, open the dialer and type `*#*#7378423#*#*`. Go to **Service info → Configuration →
   Rooting status**. It must say **Bootloader unlock allowed: Yes**. If it says *No*, the phone's
   carrier locked it and it can't run Termorola.
2. Note the phone's IMEI (dial `*#06#`).
3. Get your unlock code from Sony's official page:
   <https://opendevices.sony.net/aosp-on-xperia-open-devices/get-started/unlock-bootloader>
4. Turn the phone off. Hold **Volume Up** and plug in the USB cable. The LED turns **blue**: the phone
   is in fastboot mode.
5. On the computer:
   ```sh
   fastboot devices                  # must list the phone
   fastboot oem unlock 0x<your unlock code>
   ```

## Step 2: download Termorola

From the [latest release](https://github.com/m4ce-w1ndu/termorola/releases/latest), download:

- `termorola-22.2-<date>-amami.zip`: the system, installed from recovery.
- `termorola-22.2-<date>-amami-recovery.img`: the Termorola recovery.
- `SHA256SUMS`: checksums.

Check that the downloads aren't damaged. The output must match the lines in `SHA256SUMS`:

```sh
sha256sum termorola-22.2-*-amami*          # Linux
shasum -a 256 termorola-22.2-*-amami*      # macOS
Get-FileHash termorola-22.2-*-amami*       # Windows PowerShell (compare in lowercase)
```

Put the two files in the `platform-tools` folder.

## Step 3: flash the Termorola recovery

1. Put the phone in fastboot mode: turn it off, hold **Volume Up** and plug in the USB cable (blue LED).
2. Flash the recovery. On this phone the recovery partition is called **FOTAKernel**:
   ```sh
   fastboot flash FOTAKernel termorola-22.2-<date>-amami-recovery.img
   ```
   `fastboot` must answer `OKAY` twice (*Sending* and *Writing*).

## Step 4: start the recovery

1. Unplug the cable. Turn the phone off if it isn't already: hold **Power + Volume Up** until it
   vibrates three times.
2. Press **Power** to turn it on. As soon as it vibrates and the LED lights up, press **Volume Up**
   a few times. The Termorola recovery opens.

In the recovery, **Volume** keys move and **Power** selects.

If you miss the moment and the phone keeps booting, force it off again (Power + Volume Up, three
vibrations) and retry. Another way: in fastboot mode, `fastboot boot termorola-22.2-<date>-amami-recovery.img`
starts the recovery once without the key timing.

## Step 5: wipe the phone

Required on the first install, and whenever you come from another ROM or from Sony's firmware.

1. Choose **Factory reset → Format data/factory reset** and confirm.
2. Wait for it to finish, then go back to the main menu.

## Step 6: install Termorola

1. Choose **Apply update → Apply from ADB**. The phone waits for the zip.
2. Plug in the cable and run on the computer:
   ```sh
   adb sideload termorola-22.2-<date>-amami.zip
   ```
   It takes a few minutes. `adb` may stop at about 47 % or say `Total xfer: 1.00x`; both are normal.
   The phone says when the installation is complete.
3. Choose **Reboot system now**.

The first boot after a wipe takes up to 10 minutes (the Sony logo, then the Termorola animation).
Later boots take under a minute. You then see the setup wizard: **Welcome to Termorola**.

## Updating

Termorola publishes a monthly update with Android's latest security fixes. Updates are complete
packages, so you can always install only the latest one, even if you skipped some.

- **On the phone:** Settings → System → Updater → download and install.
- **By hand:** start the recovery (step 4), choose **Apply update → Apply from ADB** and
  `adb sideload` the new zip. Don't wipe: your apps and data stay.

## Troubleshooting

| Problem | What to do |
|---|---|
| `fastboot` stops at `< waiting for any device >` | Use the 29.0.6 platform-tools; on Windows install the USB driver; try another cable or USB port (USB 2.0 ports work best). |
| `fastboot` hangs after `Sending` or on `fetch` | Your `fastboot` is too new. Use platform-tools 29.0.6. |
| The recovery doesn't open | Press Volume Up *repeatedly* right after the vibration, or use `fastboot boot <recovery.img>`. |
| `adb sideload` says `no devices/emulators found` | Choose *Apply from ADB* on the phone first, then run the command. On Windows, install the USB driver. |
| The recovery refuses the zip (signature or "wrong device") | Check the download with `SHA256SUMS`. The zip installs only on the D5503, and only with the Termorola recovery. |
| The phone keeps restarting at the Sony logo | Start the recovery, do step 5 (Format data/factory reset), then step 6 again. |
| The phone doesn't turn on at all | Hold Power + Volume Up for 10 seconds (forced shutdown), charge it for 30 minutes, retry. |

## Going back to Sony's firmware

Flash a stock firmware (FTF) for the D5503 with [Flashtool](https://www.flashtool.net/) in flash mode
(phone off, hold **Volume Down** while plugging in USB; the LED turns green). The DRM keys deleted
when unlocking don't come back unless you restore a TA backup.
