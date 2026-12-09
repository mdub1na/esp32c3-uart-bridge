# LuatOS U-Boot console probe

The `luatos-uboot` profile tests whether a D9W Mini accepts its standard
U-Boot stop key during normal startup. It uses the LuatOS CORE CH343 board
at 115200 baud, 8N1.

## Build and capture

Activate the ESP-IDF revision in `idf.lock.json`, then build the profile.

```sh
sh scripts/build.sh luatos-uboot
```

The application image is `build/luatos-uboot/esp32c3_usb_uart.bin`.
Use an identified board on the bench first. Follow the [pinout and voltage
requirements](../README.md#luatos-core-with-ch343). The probe uses the
same idle-high check and open-drain output on IO01 as the other LuatOS
profiles. IO01 starts as an input and returns to an input after each send.

With the test setup ready, identify the CH343 port and arm one capture to a
new local file.

```sh
python3 tools/serial_probe.py list
mkdir -p local
python3 tools/serial_probe.py uboot-probe PORT --output local/uboot.bin
```

Start the boot after the host reports that it sent the arming request to
the bridge. The host retains the raw target UART stream. The bridge arms
once per reset and waits up to 180 seconds for the complete
`Loading Environment from MMC... OK` line. The independent host capture
timeout defaults to 200 seconds.

After that line, the bridge tries Ctrl+C at intervals of at least 20 ms,
with a two-second window and a hard limit of 100 bytes. It stops sending
Ctrl+C when it sees the U-Boot prompt or a kernel handoff message. After a
quiet `fastboot#` prompt, it sends one `help` line. These are the only target
inputs in this profile.

## Check the result

On an isolated bench with a UART fixture, verify passive startup, then
send the loader line and observe the bounded Ctrl+C stream at IO01. Send
`fastboot# ` and confirm that Ctrl+C stops and that exactly one `help`
line follows. In a separate attempt, use a kernel handoff line and confirm
that output stops. Reset the bridge between attempts.

On the projector, look for the actual `fastboot#` prompt and the command
listing returned by U-Boot. The host's arming status confirms delivery of
the request to the USB serial interface. The target's command listing is
the evidence that the console received and executed `help`.
