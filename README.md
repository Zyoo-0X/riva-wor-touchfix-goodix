# Riva WoA Touch Fix

Experimental Goodix touchscreen driver for the **Xiaomi Redmi 5A (riva)** running Windows on ARM.

> **Tested on the Redmi 5A only, on a single unit. Do not use it on any other device.**
>
> **Status (v0.3.0):** the package installs offline, but **working touch is not confirmed yet**. v0.2.0 loaded but could not read the chip ID (`0xC0000185`). v0.3.0 adds a chip reset sequence and is awaiting test results.

## Warnings

- The driver writes directly to GPIO registers. A BSOD or boot loop is possible.
- Goodix panels only (I2C address `0x5D`).
- Test signing must be enabled.
- Importing `trust.reg` makes Windows trust a test certificate. Only use files from a source you trust.
- Back up your data. Use at your own risk.

## Requirements

- Redmi 5A with Windows on ARM already installed and booting through `Mu-riva.img` (see [Credits](#credits))
- TWRP, `adb` and `fastboot`
- A Windows PC with PowerShell run as **Administrator**

## Install

1. Download `goodix-driver.zip` from **Releases** into your `platform-tools` folder, then extract it:

```powershell
mkdir goodix -Force
tar -xf goodix-driver.zip -C goodix
dir goodix
```

You should see `goodix.inf`, `goodix.sys`, `goodix.cat`, `goodix.cer` and `trust.reg`.

2. Boot the phone into TWRP and expose userdata over USB:

```powershell
.\adb shell "nohup sh -c 'sleep 2; setprop sys.usb.config none; sleep 1; echo 0 > /sys/class/android_usb/android0/enable; echo /dev/block/bootdevice/by-name/userdata > /sys/class/android_usb/android0/f_mass_storage/lun/file; echo mass_storage,adb > /sys/class/android_usb/android0/functions; echo 1 > /sys/class/android_usb/android0/enable' >/dev/null 2>&1 &"
```

3. Wait 10 seconds. Run `diskpart`, then `list volume`, `select volume <number of WINRIVA>`, `assign letter=X`, `exit`.

4. If an older `goodix.inf` is listed, remove it using its `oemN.inf` name:

```powershell
dism /Image:X:\ /Get-Drivers
dism /Image:X:\ /Remove-Driver /Driver:oemN.inf
```

5. Import the certificate and add the driver, one line at a time:

```powershell
reg load HKLM\RIVASW X:\Windows\System32\config\SOFTWARE
reg import goodix\trust.reg
reg unload HKLM\RIVASW
dism /Image:X:\ /Add-Driver /Driver:goodix\goodix.inf
```

Always run `reg unload`, even if the import fails.

6. Boot Windows:

```powershell
mountvol X: /p
.\adb reboot bootloader
.\fastboot boot Mu-riva.img
```

## Troubleshooting

Go back to TWRP, mount userdata as `X:`, and read the log:

```powershell
type X:\GoodixDiag.txt
```

| Log line | Meaning |
|---|---|
| `DriverEntry` | Driver loaded |
| `i2c base=...` | I2C controller address in use |
| `gpio... cfg=...` | Pin state before reset |
| `GT id read status=0x00000000` | Chip answered |
| `status=0xC0000185` | I2C communication failed |

To uninstall, remove `goodix.inf` as shown in step 4.

## Build from source

Open **Actions → build → Run workflow**, then download the `goodix-driver` artifact. Each build creates a new certificate, so import its `trust.reg` again.

## Hardware notes

ACPI ID `ACPI\FTSC5346`, I2C controller `0x78B7000` (from Android), SDA/SCL GPIO10/11, reset GPIO64, interrupt GPIO65. The driver does not manage the chip's power supplies.

## Credits

Thank you to [skglab-dev/woa-riva](https://github.com/skglab-dev/woa-riva) and its contributors for the guide to running Windows on ARM on the Redmi 5A: [Alternative partition guide](https://github.com/skglab-dev/woa-riva/blob/main/guide/1-altpartition.md). This project builds on that work.
