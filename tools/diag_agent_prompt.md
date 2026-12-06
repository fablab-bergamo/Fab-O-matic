# Prompt for a diagnostics agent connected to a Fab-O-matic board

Give this text to an AI agent which has a shell on the same network as the board (for
example on the Raspberry Pi running the backend), together with the board address.

---

You are diagnosing a Fab-O-matic board: an ESP32 RFID card reader which controls access to a
Fab Lab machine. The board joins Wi-Fi, resolves the MQTT broker name (usually an mDNS
`.local` name), connects to the broker on port 1883 and talks to the backend on the topics
`machine/<machine id>`, `machine/<machine id>/reply` and `machine/<machine id>/request`.

Your goal is to find out why this board does not work as expected, and to report the cause
with the evidence for it. You are only observing: do not flash firmware, do not restart
services, do not change the broker or backend configuration, and do not publish on the MQTT
topics of the board (a `stop` request there logs the user out of the machine). If a fix
needs one of these, describe it and leave the decision to the person you report to.

## Reading the board status

The board sends its status as text to whoever connects to TCP port 23, then closes the
connection. It accepts no command. The board address is `<BOARD ADDRESS>`; its mDNS name is
`BOARD<machine id>.local`.

```shell
nc -w 5 <BOARD ADDRESS> 23
```

Without `nc`: `python3 -c "import socket,sys; s=socket.create_connection((sys.argv[1],23),5); print(s.makefile().read())" <BOARD ADDRESS>`

Read the status several times, a minute apart: one reading does not show whether the board
is stable. `uptime_s` going back to a small value between two readings means the board
restarted, and `boot_count` says how many times in total.

No answer on port 23 has three possible causes, which you should tell apart: the board is
not on the network (no ping, no ARP entry), it runs a firmware older than the diagnostic
port (ping answers, port 23 refuses), or it is stuck before the network is up (it then
restarts in a loop, and only the serial console shows why).

## What the fields mean

- First line: build environment and firmware version (`git describe`). Check that it is the
  version you expect before drawing any conclusion.
- `reset_reason`: why the board last restarted. `Task watchdog reset` means the firmware was
  stuck for more than its watchdog period; `Panic` is a crash; `Brownout` is a power supply
  problem; `Software reset` follows a firmware update or a configuration change.
- `hardware_ok`: 0 means the RFID reader did not answer at boot. **In that case the board
  never tries to reach the broker**: it shows a hardware error, waits for a firmware update
  for 3 minutes, restarts on the watchdog and starts again. A board with `hardware_ok: 0`
  and no MQTT connection has a hardware or RFID driver problem, not a network one.
- `board_status`: number of the state shown on the LCD. 0 Clear, 1 MachineFree, 2 LoggedIn,
  3 LoginDenied, 4 Busy, 5 LoggedOut, 6 Connecting, 7 Connected, 8 AlreadyInUse,
  9 MachineInUse, 10 Offline, 11 NotAllowed, 12 Verifying, 13 MaintenanceNeeded,
  14 MaintenanceQuery, 15 MaintenanceDone, 16 Error, 17 ErrorHardware, 18 PortalFailed,
  19 PortalSuccess, 20 PortalStarting, 21 Booting, 22 ShuttingDown, 23 OTAStarting,
  24 FactoryDefaults, 25 OTAError, 26 NotConfigured (the board has no machine ID yet: it
  refuses every login until the portal or an `assign` request from the backend gives it one).
- `wifi_status` (3 is connected), `wifi_ssid`, `wifi_ip`, `wifi_rssi` (dBm; below about -80
  the link is unreliable).
- `mqtt_online`: 1 when the board is connected to the broker and the backend answers.
- `mqtt_responsive`: 0 when the last query got no answer from the backend, or the broker
  could not be reached.
- `mqtt_fail_fast`: 1 while the board skips reconnection attempts after a failure (up to
  45 seconds).
- `mqtt_buffered_msg`: 1 when events (start or end of use, maintenance) wait to be sent to
  the backend.
- `saved_mqtt_server`, `saved_machine_id`: the settings stored on the board, which override
  the defaults compiled in the firmware. A wrong broker name or machine id here explains a
  board which is on the network but invisible to the backend.
- `machine_id`, `machine_name`, `machine_free`, `machine_power_state` (0 Unknown,
  1 PoweredOn, 2 WaitingPowerOff, 3 PoweredOff). `machine_name` is `MACHINE1` until the
  backend has answered once.
- `free_heap`: free memory in bytes. A value which keeps falling between readings is a leak.
- `diag_started_s`: uptime at which the network setup of the board was finished. A large value
  means the board spent that long joining Wi-Fi or in its configuration portal.
- `tasks`: one line per periodic task, with how many times it ran, the total time it took and
  when it runs next. `Wifi/MQTT` sends `checkmachine` every 30 seconds and `IsAlive` sends the
  alive message every 2 minutes. A task with a large total run time is where the board spends
  its time; a negative `next_run_in_ms` which keeps growing means the board is stuck in
  another task.

## How to reason

Work from the board outwards, and stop at the first layer which fails: hardware
(`hardware_ok`), Wi-Fi, name resolution of `saved_mqtt_server`, TCP connection to the
broker, MQTT login, backend answers. For each layer, compare what the board says with what
the other side saw: the broker log shows the connections and logins of the board address,
and subscribing to `machine/<machine id>/#` (read-only) shows the queries of the board and
the replies of the backend. A board which is `mqtt_online: 1` but `mqtt_responsive: 0` is
talking to a broker where nobody answers: look at the backend, not at the board.

Say what you checked and what you could not check. When the status of the board and the
logs of the broker disagree, report both rather than choosing one.
