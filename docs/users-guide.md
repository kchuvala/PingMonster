# PingMonster User's Guide

PingMonster watches the devices on your network. It pings each one at an interval you choose and shows, in color, which are online and which are not.

It comes as two programs for Windows and two for Linux:

| | Windows | Linux |
|---|---|---|
| With a window | `PingMonster.exe` | `pingmonster` |
| For a terminal | `pingmonster-cli.exe` | `pingmonster-cli` |

All of them work the same way and use the same kind of settings file. This guide describes version 1.8.0.

**Contents**

- [Installing](#installing)
- [Quick start](#quick-start)
- [The main window](#the-main-window)
- [Host states](#host-states)
- [Hosts and groups](#hosts-and-groups)
- [Scanning a subnet](#scanning-a-subnet)
- [Settings](#settings)
- [The text interface](#the-text-interface)
- [Commands for scripts](#commands-for-scripts)
- [Logging](#logging)
- [The settings file](#the-settings-file)
- [Troubleshooting](#troubleshooting)

## Installing

Look for ready-made programs on the [releases page](https://github.com/kchuvala/PingMonster/releases). If the version you want is not there, the [README](../README.md#building-pingmonster) explains how to build it.

### Windows

There is nothing to install. Each program is a single file: put it in any folder and run it. The terminal program needs Windows 10 or later and looks best in Windows Terminal.

The programs are not signed, so Windows may show a warning the first time you start one. If you trust the place you got it from, choose **More info**, then **Run anyway**.

### Debian and Ubuntu

```sh
sudo apt install ./pingmonster_1.8.0_amd64.deb       # the program with a window
sudo apt install ./pingmonster-cli_1.8.0_amd64.deb   # the terminal program; does not need a desktop
```

Start PingMonster from the applications menu, or type `pingmonster`. To remove both:

```sh
sudo apt remove pingmonster pingmonster-cli          # your settings are kept
```

### Other Linux systems and WSL2

Build PingMonster from source as described in the [README](../README.md#building-pingmonster). In WSL2, the program with a window needs WSLg, which is part of current WSL versions. `wsl --update` installs it if it is missing.

## Quick start

1. **Start PingMonster.** The first time, the list is empty and there are three example groups: TV Boxes, Phones and IoT Devices.
2. **Find your devices.** Choose **Tools > Scan subnet**, check that the subnet is your own network, and choose **Scan**. Uncheck any device you don't want, then choose **Add selected**.
3. **Or add one by hand.** Choose **Add host** and enter a name and an address, such as `192.168.1.20`.
4. **Keep the important ones in sight.** Right-click a host and choose **Always show**. It moves to a colored tile at the top.

Changes are saved as you make them.

## The main window

On Windows:

![Main window on Windows, with three tiles at the top and the other hosts in groups below](images/main-window-windows.png)

On Linux:

![Main window on Linux, with the same parts](images/main-window.png)

From top to bottom:

- **Tiles** show the hosts that are always visible, with their response time. Point at a tile to see its address and when it was last seen. When space is short, the tiles shrink but stay in view.
- **The list** has all the other hosts, by group. Each group heading counts how many of its hosts are online.
- **The status bar** counts all hosts by state.

The columns of the list:

| Column | Shows |
|---|---|
| State | The [state](#host-states), in its color |
| Response | How long the reply took. For a host that ignores pings, this shows what it answered instead |
| Address | The address you entered. For a hostname, the IPv4 address follows in parentheses |
| Last seen | When the host last answered since PingMonster was started |
| Interval | Time between pings |

### Menus and keys

Right-click a host, tile or group heading for the things you can do with it. Double-click a host to edit it, or a heading to fold the group.

| To do this | Use |
|---|---|
| Ping everything now | **Ping all now**, or F5 |
| Scan a subnet | **Tools > Scan subnet**, or Ctrl+N |
| Open Settings | **Settings**, or Ctrl+comma |
| Open another settings file | **File > Open**, or Ctrl+O |
| Save | **File > Save**, or Ctrl+S |
| Save under another name | **File > Save As**, or Ctrl+Shift+S |
| Make the list larger or smaller | + and -, or hold Ctrl and turn the mouse wheel |
| Return to the system font size | Ctrl+0 |
| Fold or unfold all groups | **View > Collapse all groups** or **Expand all groups** |
| Remove the selected host | Delete (Windows only) |

## Host states

![The Colors tab, which lists every state with its color](images/settings-colors.png)

| State | Meaning |
|---|---|
| Online | Replied to the last ping |
| Online (no ping) | Did not answer the ping, but answered ARP or a TCP connection. Counts as online. See [Hosts that ignore pings](#hosts-that-ignore-pings) |
| Offline | No reply before the timeout |
| Unreachable | A router or this computer reported no route to the host |
| Name not found | The hostname has no IPv4 address |
| Error | The ping could not be sent |
| Waiting | Not checked yet |
| Pinging... | A ping is in progress. Shown for at least half a second; the totals keep counting the last result |
| Paused | The host, its group, or everything is paused |

**Lost packets:** a host changes state only after two failed pings in a row. The second is sent one second after the first, so one lost packet does not raise a false alarm. You can change the number in Settings.

**Offline or Unreachable?** A switched-off device on your own network normally shows as Offline. The "unreachable" report for it takes about three seconds, which is longer than the default two-second timeout. Raise the timeout to 4000 ms to see Unreachable instead.

## Hosts and groups

### Adding and editing a host

![The Add host dialog](images/add-host.png)

| Field | What to enter |
|---|---|
| Name | Anything you like. If you leave it empty, the address is used |
| Hostname or IPv4 address | For example `192.168.1.20` or `living-room-tv.local`. IPv6 is not supported |
| Group | Choose one, type a new name to create a group, or leave it empty |
| Ping every | Time between pings, from 1 second to 86400 seconds (one day) |
| TCP port | A second way to check a host that ignores pings. Leave it at 0 if you don't need it |
| Always show | Keeps the host in a tile at the top instead of in the list |
| Ping this host | Uncheck to pause it |

### Pausing

- **One host or group:** right-click it and choose **Pause** or **Pause group**. It stays paused until you resume it, even after a restart.
- **Everything:** choose **Pause all**. This lasts until you choose **Resume all** or start PingMonster again.

### Groups

Add, rename, remove and reorder groups in **Settings**, on the Groups tab. If you remove a group, its hosts are kept and become ungrouped.

## Scanning a subnet

![The scan dialog with three new hosts checked](images/scan-subnet.png)

A scan pings every address of a subnet and lists the hosts that answer.

1. Choose **Tools > Scan subnet**.
2. Pick one of the networks this computer is on, or type a subnet such as `192.168.1.0/24`. The form `192.168.1.0/255.255.255.0` works too. The largest subnet is a /16.
3. Choose **Scan**. Hosts appear as they are found. You can stop at any time and keep what was found.
4. Uncheck the new hosts you don't want, and choose **Add selected**.

New hosts go into a group named "Scanned". From there you can rename them or move them to other groups. Hosts that are already in your list are shown, but not added again.

- **Time:** a /24, which has 254 addresses, takes about 15 to 20 seconds. A /16 can take an hour or more.
- **Missing devices:** each address gets two pings of up to one second. On your own subnet, ARP also finds devices that ignore pings. Devices that are asleep may still be missed, so scan again when they are in use.
- **Names** come from your router's or network's DNS. Hosts without one are named after their address.
- **WSL2:** the suggested subnet is usually WSL's own virtual network, which won't find much. Type your home or office subnet instead.

Be a good cybercitizen: scan only networks that you are allowed to scan.

## Settings

Nothing changes until you choose **Apply** or **OK**.

### Hosts and Groups tabs

![The Hosts tab](images/settings-hosts.png)

The Hosts tab lists every host. Select several with Ctrl or Shift to pause them, show them as tiles, or remove them together. **Move up** and **Move down** change the order within a group. The Groups tab does the same for groups.

### Colors tab

Choose a color for each state. PingMonster picks black or white text, whichever is easier to read on it. **Restore default colors** brings back the original ones.

### General tab

With logging turned on, on Windows:

![The General tab on Windows](images/settings-general-windows.png)

And on Linux:

![The General tab on Linux](images/settings-general.png)

| Option | Default | Notes |
|---|---|---|
| Interval for new hosts | 360 seconds | Hosts that are already in the list keep their own interval |
| Wait for a reply up to | 2000 milliseconds | From 100 to 60000 |
| Failed pings before a host changes state | 2 | From 1 to 20. Use 1 to react to every missed ping |
| Host list font | System font | Sizes from 6 to 32 points |
| If a ping fails, try ARP | On | See [Hosts that ignore pings](#hosts-that-ignore-pings) |
| Keep the PingMonster window on top | Off | On Linux, this depends on your desktop |
| Write a log of state changes and errors | Off | See [Logging](#logging) |

The last line shows which settings file is in use.

## The text interface

Run `pingmonster-cli` without a command to get the same features in a terminal, including over SSH. It uses the same settings file as the program with a window.

![The text interface](images/text-interface.png)

Press **M** for a menu with every command and its key, or **?** for help.

![The menu of the text interface](images/text-menu.png)

| Key | Action |
|---|---|
| Arrows, PgUp, PgDn, Home, End | Select a host or group |
| Enter | Edit the host; fold or unfold the group |
| Left, Right, Space | Fold or unfold the group |
| + or Ins | Add a host |
| - or Del | Remove the host |
| I | Details of the host |
| N | Ping the selected host or group now |
| R or F5 | Ping all now |
| P | Pause or resume the selected host or group |
| A | Pause or resume everything |
| T | Always show the host at the top, or move it back to the list |
| E, C | Expand or collapse all groups |
| F or Ctrl+N | Scan a subnet |
| S | Settings |
| O or Ctrl+O | Open another settings file |
| Ctrl+S | Save |
| M or F10 | Menu |
| ?, H or F1 | Help |
| Q or Ctrl+C | Quit |

**In a dialog:** Tab moves to the next field, Space checks a box, Enter confirms and Esc closes. In Settings, the Left and Right arrows change tabs while a tab name is selected.

**Mouse:** in terminals that support it, click to select, double-click to edit, and right-click for the menu.

**Colors** use the closest match that the terminal has. Start with `--no-color`, or set the `NO_COLOR` environment variable, to turn them off.

The font and "keep on top" options are not available here, because the terminal controls those.

## Commands for scripts

These commands print a result and exit.

| Command | What it does |
|---|---|
| `pingmonster-cli list` | Lists the hosts without pinging them |
| `pingmonster-cli check` | Pings every host once and prints the results |
| `pingmonster-cli check "TV Boxes" 10.0.0.5` | Checks only these groups, names or addresses. Addresses don't have to be in your list |
| `pingmonster-cli check 10.0.0.5 nas.local --add` | Checks these hosts, and adds the ones that are not in your list to the group "Scanned" |
| `pingmonster-cli scan 192.168.1.0/24` | Scans a subnet |
| `pingmonster-cli scan 192.168.1.0/24 --add` | Scans and adds new hosts to the group "Scanned" |

For example:

```
$ pingmonster-cli check Phones Printer
Host         Group      State    Response  Address
Ann's phone  Phones     Offline            192.168.1.30
Tablet       Phones     Online   25 ms     192.168.1.31
Printer      Computers  Online   4 ms      printer.lan (192.168.1.9)

2 of 3 online
```

`check` retries a failed ping like the other programs do, so a host that is offline takes a few seconds.

**Hosts that are not in your list:** `check` takes any name that it doesn't know as a hostname or IPv4 address, and pings it. This works even without a settings file. A mistyped name is therefore shown as "Name not found".

With `--add`, `check` also saves those hosts in the group "Scanned", even if they are offline. It tells you about the ones it leaves out:

- a name that was not found, because it is probably a typing error
- a host that is already in your list under its other address, such as `192.168.1.9` for `printer.lan`

Without `--add`, `check` does not change your list of hosts, and `list` never does.

### Options

| Option | Effect |
|---|---|
| `--config FILE.ini` | Use this settings file |
| `--json` | Print JSON |
| `--add` | With `check` and `scan`: add hosts that are not in your list yet |
| `--no-arp` | With `scan`: use pings only |
| `--no-color` | Do not use colors |
| `--version`, `--help` | Print the version or a summary of the commands |

### Exit codes

| Code | Meaning |
|---|---|
| 0 | Success. For `check`, every host that is not paused is online |
| 1 | `check`: at least one host is not online. `scan`: no hosts were found |
| 2 | An error, such as an invalid address or a settings file that cannot be read |

### Examples

Linux shell: print a message if the router is down.

```sh
pingmonster-cli check Router > /dev/null
[ $? -eq 1 ] && echo "The router is not online"
```

PowerShell: the same.

```powershell
.\pingmonster-cli.exe check Router > $null
if ($LASTEXITCODE -eq 1) { "The router is not online" }
```

Linux shell with `jq`: names of all hosts that are not online, without the paused ones.

```sh
pingmonster-cli check --json | jq -r '.hosts[] | select(.online == false and .state != "paused") | .name'
```

## Logging

PingMonster can keep a log of what happened while it was running. To turn it on, open Settings, go to the General tab and check **Write a log of state changes and errors**.

```
2026-12-31 19:20:05  START  PingMonster 1.8.0, settings file /home/ann/.config/pingmonster/PingMonster.ini
2026-12-31 19:20:05  STATE  Printer (printer.lan, 192.168.1.9): Online, 4 ms
2026-12-31 19:41:12  STATE  Printer (printer.lan, 192.168.1.9): Offline (was Online)
2026-12-31 19:55:30  STOP   PingMonster was closed
```

| Word | Event |
|---|---|
| START, STOP | Logging began or ended |
| STATE | The first state of a host, and every change after that |
| PING | The result of a single ping; only with **Also log every ping** |
| ERROR | A problem, such as a settings file that cannot be saved |

- **Where:** next to the settings file, with the same name. `PingMonster.ini` logs to `PingMonster.log`. You can choose another file in Settings. A path without a folder is relative to the settings file.
- **Size:** at 1 MB a new file is started. The five previous ones are kept as `PingMonster.1.log` (the newest) to `PingMonster.5.log`.
- **Other files are safe:** PingMonster adds to an existing log, but refuses to write to a file that is not one of its logs.
- **No STOP at the end** means that the program was ended from outside, for example by closing its terminal window.
- **Commands:** `list`, `check` and `scan` do not write to the log.

To see when the printer went offline:

```sh
grep "STATE.*Printer.*Offline" PingMonster.log                       # Linux
```

```powershell
Select-String "STATE.*Printer.*Offline" PingMonster.log              # PowerShell
```

## The settings file

Everything is in one text file, `PingMonster.ini`.

### Where it is

The first of these that applies is used:

1. **The file you name when you start the program,** such as `pingmonster lab.ini` or `PingMonster.exe lab.ini`. `--config lab.ini` does the same. The file is created if it does not exist.
2. **`PingMonster.ini` in the same folder as the program,** if it exists.
3. **The one in your user folder,** which is created if needed:
   - Windows: `%APPDATA%\PingMonster\PingMonster.ini`
   - Linux: `~/.config/pingmonster/PingMonster.ini`

**To carry PingMonster on a USB stick,** put an empty file named `PingMonster.ini` next to the program. Your settings are then kept there.

### Using several settings files

Keep a file for each place, such as `home.ini` and `office.ini`. Switch with **File > Open**, or name the file when you start PingMonster. **File > Save As** saves the current settings under a new name and carries on with that file.

Without a name, PingMonster always starts with the default file, not the last one you opened. On Linux, `lab.ini` and `Lab.ini` are two different files.

Changes are saved right away, so **Save** is only needed to store the window size and folded groups before you exit.

### Editing it by hand

You can edit the file while PingMonster is running. Changes load within a few seconds, or when you close an open dialog. Your comments, and keys that PingMonster doesn't know, are kept.

If a value is not valid, PingMonster says so, uses the default, and saves a copy of your original as `PingMonster.ini.bak`.

```ini
[General]
default_interval = 360
timeout_ms = 2000
misses_before_offline = 2

[Colors]
online = #2E8B57
offline = #C62828

[Group 1]
name = TV Boxes

[Host 1]
name = Living Room TV
address = 192.168.1.20
group = TV Boxes
interval = 15
always_visible = yes
```

You can leave out any key except a host's `address` and a group's `name`. The numbers in `[Host N]` and `[Group N]` are reassigned when the file is saved, so a new section can have any number. A host that names a new group creates it.

**`[General]`**

| Key | Default | Meaning |
|---|---|---|
| `default_interval` | `360` | Interval for hosts that don't have one, in seconds |
| `timeout_ms` | `2000` | Longest wait for a reply, in milliseconds |
| `misses_before_offline` | `2` | Failed pings in a row before a host changes state |
| `arp_check` | `yes` | Try ARP when a ping fails |
| `log` | `no` | Write a log |
| `log_pings` | `no` | Log every ping as well |
| `log_file` | empty | Log file; empty for the default |
| `always_on_top` | `no` | Keep the window on top |
| `ungrouped_collapsed` | `no` | Fold the ungrouped hosts |
| `list_font` | empty | Font of the host list; empty for the system font |
| `list_font_size` | `0` | Size in points; 0 for the system size |
| `list_font_bold`, `list_font_italic` | `no` | Style of that font |

**`[Colors]`** has one key for each state, with a color as `#RRGGBB`: `online`, `online_no_ping`, `offline`, `unreachable`, `unresolved` (Name not found), `error`, `waiting`, `pinging` and `paused`.

**`[Group N]`**

| Key | Default | Meaning |
|---|---|---|
| `name` | required | Name of the group |
| `enabled` | `yes` | `no` to pause the group |
| `collapsed` | `no` | Fold the group |

**`[Host N]`**

| Key | Default | Meaning |
|---|---|---|
| `address` | required | Hostname or IPv4 address |
| `name` | the address | Name shown in the list |
| `group` | empty | Name of its group |
| `interval` | `default_interval` | Time between pings, in seconds |
| `tcp_port` | `0` | TCP port to try when a ping fails; 0 for none |
| `enabled` | `yes` | `no` to pause the host |
| `always_visible` | `no` | Show the host as a tile |

`[Window]` holds the size and position of the window.

## Troubleshooting

### Hosts that ignore pings

Some devices, including many Windows PCs, are set to ignore pings. When a ping fails, PingMonster makes up to two more checks. If either is answered, the host is shown as "Online (no ping)", and the Response column says which one worked.

- **ARP** asks the local network who has the address. It works for hosts on the same subnet as this computer and is on by default. Turn it off in Settings, on the General tab.
- **TCP** tries to connect to a port you set for that host, such as 443 for a web server or 445 for a Windows PC. It works across routers. A refused connection also counts as an answer. No data is sent.

### A device is on, but shows as Offline

- It may be asleep. Phones often are, and then they can miss every check.
- It may ignore pings and be on another subnet, where ARP does not work. Set a TCP port for it.
- Its address may have changed. Scan your subnet to find it, then reserve an address for it in your router or use its hostname.

### A device is off, but shows as Online (no ping)

ARP can keep answering for up to about a minute after a device leaves. A router that is set up for "proxy ARP" answers for addresses that are not in use. If a scan finds a host at every address, turn ARP off in Settings.

### WSL2

In WSL2's default network mode, ARP cannot see your real network, and the suggested subnet is WSL's own. Pings and TCP checks still work as long as there is a route.

### "This account may not send pings" (Linux)

This means that your account isn't allowed to send pings. It appears when you point at a tile, under **Details** in the text interface, and in the log. Most Linux distributions allow everyone to, and PingMonster also tries the system's `ping` command. If both fail, grant the program permission:

```sh
sudo setcap cap_net_raw+ep /usr/bin/pingmonster      # /usr/local/bin if you used "make install"
```

Do the same for `pingmonster-cli` if you use it. Repeat this after you update PingMonster.

### "Cannot write the log" in the status bar

The folder may not be writable, or the disk may be full. PingMonster keeps trying. If you chose a file that isn't a PingMonster log, choose another one in Settings.

### "Changes will not be saved"

PingMonster could not read the settings file, or the file belongs to another program, so it leaves the file alone. Check the file's permissions, or start PingMonster with another settings file.

### Something else

Report a problem or suggest an improvement on the [issues page](https://github.com/kchuvala/PingMonster/issues). Include the PingMonster version, your operating system, and the lines from the log if you have them.
