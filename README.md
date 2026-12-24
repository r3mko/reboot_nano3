# reboot_nano3

A small Linux daemon for embedded RISC-V boards that checks `/proc/uptime` every **-i** minutes and reboots the system if uptime exceeds **-d** days.

> [!IMPORTANT]
> This project is based on firmware 24071801_42c628d

---

## Table of Contents

- [Features](#features)  
- [Prerequisites](#prerequisites)  
- [Installation](#installation)  
- [Usage](#usage)  
- [How it reboots](#how-it-reboots)  
- [Logging](#logging)  
- [Init Script](#init-script)  

---

## Features

- Configurable polling interval and uptime threshold, with range checks so a typo can't cause a reboot loop  
- Clean reboot through `/sbin/reboot`, so init stops services and unmounts filesystems, with a forced reboot as fallback  
- Logs to syslog, and optionally records every reboot in a file on flash (`-l`)  
- Minimal dependencies—suited for statically-linked embedded builds  

---

## Prerequisites

- RISC-V cross-compiler (`gcc-riscv64-linux-gnu`)  
- Ubuntu 24.04 if you build on Ubuntu. From 25.10 on, its RISC-V glibc needs an RVA23 CPU, so a static binary built there fails on this board with `Illegal instruction`  
- Linux with `/proc` filesystem  

---

## Installation

```bash
# Clone and build
git clone https://github.com/r3mko/reboot_nano3.git
cd reboot_nano3

# Build statically for RISC-V thead-c906
riscv64-linux-gnu-gcc -O2 -static \
  -mcpu=thead-c906 -mabi=lp64d \
  -o reboot_nano3 src/reboot_nano3.c

# Copy the binary and init script to your system (requires sshd)
scp reboot_nano3 tools/init_d/S90reboot_nano3.sh admin@canaan:~

# Install them (requires sshd and root)
ssh admin@canaan
sudo install -m 755 reboot_nano3 /usr/sbin/
sudo install -m 755 S90reboot_nano3.sh /etc/init.d/
```

---

## Usage

```
Usage: ./reboot_nano3 [-i interval_minutes] [-d max_days] [-l file] [-D] [-v] [-h]

  -i <minutes>   Polling interval in minutes (default: 60)
  -d <days>      Uptime threshold in days (default: 21)
  -l <file>      Append a line to <file> before each reboot (absolute path)
  -D             Run in foreground with debug output
  -v             Show version and exit
  -h             Show this help and exit
```

- `-i` must be between 1 and 35791394 minutes, and `-d` must be at least 1 day. Other values are rejected at startup.  
- Without `-D` the program detaches and runs as a daemon. It must run as root.  

---

## How it reboots

When uptime goes over `-d` days, the daemon:

1. Logs the reason to syslog and, with `-l`, appends a line to the reboot log.  
2. Runs `/sbin/reboot` (BusyBox), so init runs the `::shutdown` entries from `/etc/inittab`: `rcK`, `swapoff -a` and `umount -a -r`.  
3. Waits 120 seconds. During a normal shutdown init stops the daemon in this time.  
4. If it is still running after that, it logs that the clean reboot failed and forces one with `reboot(2)`.  

---

## Logging

Messages go to syslog. With `-D` they are also printed on the terminal.

On this firmware `/var/log` points to `/tmp`, which is in RAM, so `/var/log/messages` is lost on every reboot. BusyBox `syslogd` runs without `-C`, so `logread` does not work. To see the messages while the device is running:

```
grep reboot_nano3 /var/log/messages
```

To keep a record across reboots, use `-l` with a file on flash. `/data` is a flash volume, but keep the file out of `/data/log`. `tools/fix_zlog.sh` deletes that directory and replaces it with a symlink to `/tmp/zlog` in RAM. `S51zlog.sh` then recreates `/tmp/zlog` at boot. Each reboot adds a line such as:

```
2026-12-13 04:12:07 reboot_nano3 v0.4: uptime 30.01 days > 30, requesting clean reboot
```

The file is flushed to flash before the reboot starts. After a reboot, `cat /data/reboot_nano3.log` shows whether reboot_nano3 caused it. The daemon refuses to write to a symlink or anything that isn't a regular file. If the file can't be written, it logs a warning and still reboots.

---

## Init Script

`tools/init_d/S90reboot_nano3.sh`:

```sh
#!/bin/sh

# rcS runs this with "start", rcK with "stop"; no argument when run by hand.
case "$1" in
    start|"")
        /usr/sbin/reboot_nano3 -i 60 -d 30 -l /data/reboot_nano3.log
        ;;
    stop)
        # Leave the running daemon alone. During a reboot it requested, it waits
        # as a fallback until init stops all processes. Starting it again here
        # would request a second reboot.
        ;;
esac
```

At shutdown, `rcK` sources every `/etc/init.d/S??*.sh` script again with `stop`. The `case` makes sure the script only starts the daemon at boot. The other scripts in `tools/init_d/` that start processes or write to flash use the same guard: `S50sshd.sh`, `S81noswupdate.sh`, `S91set_fan.sh` and `S92work_level.sh`.

---

## Resources

- [nanojb project](https://orca.pet/nanojb/)
