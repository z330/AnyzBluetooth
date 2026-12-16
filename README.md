# AnyzBluetooth

by Z330. Lets a jailbroken PS4 use Bluetooth controllers it normally refuses.

- `payload/` runs in the background. It changes the PS4's controller allowlist in memory, reads the
  controller, and presents it to games as a DualShock 4.
- `app/` is the companion app (PKG): start and stop the payload, see Bluetooth IDs, allow or block
  them, and test buttons.

**Status:** version 1.1 of the payload ran on firmware 10.01 and connected a left Joy-Con. The changes since
then, including allowing several IDs per maker, have only been tested off the console.

## Install and use

1. Install `AnyzBluetooth.pkg` with GoldHEN's Package Installer.
2. After each jailbreak, turn on BinLoader Server in GoldHEN, open AnyzBluetooth and press Start.
3. Under Allowed, choose the controller. Pair it once in Settings > Devices > Bluetooth Devices.
4. Press its home button and pick the user who starts the game. Games ignore other users' controllers.

Closing the app leaves the payload running. A full restart of the PS4 removes it.

## Controllers

| Controller | ID | |
|---|---|---|
| Xbox One S, controller firmware 9.03 | `045e:02fd` | Works |
| Xbox One S, older firmware | `045e:02e0` | Not tested |
| Joy-Con, left and right | `057e:2006`, `057e:2007` | Not tested |
| Switch Pro | `057e:2009` | Not tested |
| DualSense | `054c:0ce6` | Not tested |

Any other ID can be entered. Allowing an ID lets the device connect; its buttons only work if it sends
data in one of the layouts above. 

Both Joy-Cons together act as one controller. One alone is held sideways.

### Adding a controller that does not work

Allow its ID, pair it, then press **Record controller data** on Home. Press each button once in a known
order, move each stick, and stop recording. `/data/anyzbt/recording.txt` then holds its ID and raw
reports, which is what a new layout needs. New recordings are added to the end. The payload never
writes Bluetooth addresses to it.

## Limits

- Two makers at once, up to eight IDs. The PS4 has two built-in third-party entries (`044f:1000` and
  `06f8:e051-e052`). The payload borrows them while it runs, so those controllers pause if both are used.
  One entry takes a single product or all with the same upper byte; the other takes a run of up to 127.
  Products in between also pass the PS4's check, but are not registered.
- The device list works on firmware 10.01 only. On other firmware the payload checks what it is about
  to change and refuses to start if anything looks different.
- Controllers only. No headsets, keyboards or Bluetooth LE devices.

This changes kernel memory while the console runs and could crash it. Use at your own risk.

## Files on the PS4

`/data/anyzbt/`: `allow.txt` (one `vvvv:pppp` per line), `status.txt`, `log.txt`. Creating `stop` there
stops the payload; `record` records while it exists; creating `reload` makes it read `allow.txt` again.

## Build

Needs clang, lld and the [OpenOrbis toolchain](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain)
in `OO_PS4_TOOLCHAIN`. Its PkgTool needs OpenSSL 1.1.

    python3 app/mkfont.py DejaVuSans.ttf DejaVuSans-Bold.ttf DejaVuSansMono.ttf app/src/font.h
    make -C payload && make -C app
    for t in payload/tests/*_test.py; do python3 "$t"; done
    cc app/host/ui_test.c app/src/ui.c -o ui_test && ./ui_test .

## Credit

Based on and inspired by [Diramix/DualSense-PS4](https://github.com/Diramix/DualSense-PS4), which has
no stated licence. Ask its author before publishing this code or the PKG.
