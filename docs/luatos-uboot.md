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
python3 tools/serial_probe.py uboot-probe PORT --output local/uboot.bin \
    --status-output local/uboot-status.log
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

## Read the bridge report

`--status-output` requests a snapshot on the same connection after the
raw capture ends. The reply is written to a separate file and the tool
includes the decoded report in its JSON output. Without this option, the
host sends only the arming request. Use the default capture duration to
cover the complete probe window.

| Field | Observation on the bridge |
| --- | --- |
| `armed`, `marker_seen` | Whether the bridge accepted the arm and saw the expected environment-load line |
| `ctrlc_requested`, `ctrlc_sent` | Scheduled Ctrl+C attempts and transmissions completed by the UART driver |
| `io01_low` | Transmissions refused because IO01 was low during the idle check |
| `target_pending` | Scheduled transmissions deferred when target input arrived during the idle check |
| `tx_errors`, `help_sent` | UART transmit errors and completed `help` sends |
| `io01_ctrlc_seen` | Completed Ctrl+C sends with a matching digital UART frame sampled on the IO01 pad |
| `io01_frame_mismatch` | Completed Ctrl+C sends with a captured waveform that did not match the frame |
| `io01_capture_errors` | Completed Ctrl+C sends with no usable sample from the monitor |
| `io04_ctrlc_seen` | Completed Ctrl+C sends with a matching digital UART frame sampled at the IO04 sense input |
| `io04_frame_mismatch` | Completed Ctrl+C sends with a captured IO04 waveform that did not match the frame |
| `io04_capture_errors` | Completed Ctrl+C sends with no usable IO04 sample |

The bridge answers the status request outside the transmit window. The UART
driver reports completed transmits. The two RMT receivers sample IO01 and
IO04 during the same send. IO04 is an input with both internal pulls disabled.
An unplugged IO04 has no defined level. Interpret its counters with an
attached sense lead.

For a projector-side measurement, run the optional sense wire from IO04 to
the RX contact on the projector board, where the existing IO01 wire arrives.
Keep the shared GND and follow the [voltage requirements](../README.md#luatos-core-with-ch343).
A match at IO04 measures the digital frame at that contact. The prompt and
command listing show whether U-Boot acted on input.

## Check the result

On an isolated bench with a UART fixture, verify passive startup, then
send the loader line and observe the bounded Ctrl+C stream at IO01. Send
`fastboot# ` and confirm that Ctrl+C stops and that exactly one `help`
line follows. In a separate attempt, use a kernel handoff line and confirm
that output stops. Reset the bridge between attempts.

For the IO04 bench control, use an isolated IO01 line with the fixture pull-up.
Check that IO01 matches the frames with IO04 disconnected. Power down the
bridge, join IO01 to IO04 on the isolated board, then repeat and check that
both inputs match the same sends.

On the projector, look for the actual `fastboot#` prompt and the command
listing returned by U-Boot. The host's arming status confirms delivery of
the request to the USB serial interface. The target's command listing is
the evidence that the console received and executed `help`.
