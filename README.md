![PingMonster](res/pingmonster-logo.png)

# PingMonster

This application monitors a list of network hosts by pinging each one at a particular interval. 

PingMonster compiles in 4 forms:
- Windows Win32 GUI (`PingMonster.exe`)
- Windows console/terminal (`PingMonster-cli.exe`)
- Linux GTK GUI  (`pingmonster`)
- Linux console/terminal (`pingmonster-cli`)

All 4 programs share the same C++17 code for almost everything not related to the user interface.  See [Source Folder Content](#source-folder-content) for the full organization of source code by folder/module.
- `PingMonster.exe` is a native Windows graphical application
- `pingmonster` uses GTK-3 to create the Linux GUI
- `PingMonster-cli.exe` and `pingmonster-cli` use [FTXUI](https://github.com/ArthurSonzogni/FTXUI) 7.0.3 to create the plain text/terminal versions for both operating systems.  Thank you, [Arthur Sonzogni](https://github.com/ArthurSonzogni/FTXUI/commits?author=ArthurSonzogni)!

## Building PingMonster

| Environment | Requires... | Build command | Output(s) |
|---|---|---|---|
| Windows, with MSYS2 or MINGW64 shells | `pacman -S make $MINGW_PACKAGE_PREFIX-gcc` | `make` | `build/windows/PingMonster.exe`, `pingmonster-cli.exe` |
| Debian et al | `sudo apt install build-essential pkg-config libgtk-3-dev` | `make` | `build/linux/pingmonster`, `pingmonster-cli` |
| Fedora | `sudo dnf install gcc-c++ make pkgconf gtk3-devel` | `make` | `build/linux/pingmonster`, `pingmonster-cli` |
| Linux, console program only | `sudo apt install build-essential` | `make cli` | `build/linux/pingmonster-cli` |
| Linux, building for Windows | `sudo apt install g++-mingw-w64-x86-64` | `make windows` | `build/windows/PingMonster.exe`, `pingmonster-cli.exe` |

For WSL2 (which is what I use), follow the Debian row. Showing the window needs WSLg, which is part of current WSL versions (`wsl --update` should install it if missing).

The Windows versions are single-file .EXEs with no DLLs or .Net dependencies (IOW completely portable!) 

On Linux, `sudo make install` adds the GUI program to the applications menu, and `sudo make install-cli` installs the console program. 

`make test` runs the tests; note that some tests require a working network, so if you're in a disconnected VM, the only thing you can ping is localhost.

## Debian / Ubuntu package

```sh
sudo apt install ./pingmonster_1.7.0_amd64.deb       # windowed program, with anything it needs
sudo apt install ./pingmonster-cli_1.7.0_amd64.deb   # console program; does not need GTK
sudo apt remove pingmonster pingmonster-cli          # uninstall; your settings are kept
```

`make deb` rebuilds both packages into `build/` for the system it runs on (needs `dpkg-dev`).

## Using PingMonster

- **Add host** takes a hostname or IPv4 address, a group and an interval in seconds.
- **Always show** keeps a host in the colored tiles at the top. The rest are in the scrolling list below. When space is short the tiles shrink and the list gets smaller, but the tiles stay.
- Right-click a host or tile to ping it now, pause it, edit it or remove it. Right-click a group heading to pause the whole group.
- **Pause all** lasts until you resume or restart. Pausing a host or group is saved.
- **Settings** manages hosts, groups, colors and timing. In the Hosts tab you can select several hosts and pause or pin them together.
- **Tools > Scan subnet** (Ctrl+N) pings every address of a subnet and lists the hosts that answer. See below.
- **File > Open** switches to another settings file, and **Save As** saves the current settings under a new name and carries on with that file. Changes made in the program are saved right away, so **Save** is only needed to store the window size and folded groups before you exit.
- **Expand all groups** and **Collapse all groups** are in the View menu and in every right-click menu.
- **Font size:** hold Ctrl and turn the mouse wheel, or press + and -. Ctrl+0 returns to the system size. Sizes go from 6 to 32 points. Choose the font itself in Settings, on the General tab. The tiles follow the list font but shrink again if they would not fit.
- F5 pings everything now. Ctrl+comma opens Settings.

## Command Line Interface (CLI) Versions

The CLI versions of PingMonster... 
- **Do almost everything** the GUI apps do, except for the font and window options: live status, adding and editing hosts and groups, colors, timing, subnet scans, and opening and saving settings files all seem to work as designed.
- **Use the same settings file** as the GUI app (on each operating system).
- **Can run anywhere** there is a terminal, including over SSH!
- Support **keyboard shortcuts:** `M` opens a menu with every command and its key, and `?` shows help. The `arrow/cursor keys` select items, `Enter` edits a host or folds a group. Generally, `Tab` moves to the next field or item, `Space` checks a box, `Enter` confirms, and `Esc` closes.
- Work with the **Mouse:** in terminals that support it, click to select, double-click to edit and right-click for the menu.
- Support output for **Scripts:** add `--json` for output in  json format (written to stdout). For automation and use in scripts `check` exits with 0 if every host that is not paused is online, 1 if one is not, and 2 on an error. The `check` and `list` functions do not change the settings file.
- Can load an **Alternate settings file:** `pingmonster-cli lab.ini` works for the text interface, or `--config lab.ini` with any version (recommended).
- Approximate **Colors**, using the closest match that the terminal has. `--no-color` or the `NO_COLOR` variable turns them off.

Windows-specific notes:
- The text/console interface runs only under Windows 10 or later.  I have not tested it on Windows Server Core, but I suspect it would work just fine.  If you try it, let me know how it goes!  
- I do not plan to support any earlier versions of Windows. I had an early version that worked on XP (tested in a VM), but candidly, it stunk, and badly needed the FTXUI treatment!

The CLI versions in both operating systems support a number of command line options, including operations to perform and various optional switches. 
Run `pingmonster-cli --help` for details.  

A few useful examples:


```sh
pingmonster-cli                              # text interface
pingmonster-cli list                         # list configured hosts without pinging them
pingmonster-cli check                        # ping every host once and print the results
pingmonster-cli check "TV Boxes" 10.0.0.5    # ping only the specified groups/names/addresses and exit
pingmonster-cli scan 192.168.1.0/24 --add    # scan the specified subnet and add new hosts to the "Scanned" group
pingmonster-cli --help                       # list every command line operation and option
```

## Scanning a subnet

Enter a subnet such as `192.168.1.0/24` (or `192.168.1.0/255.255.255.0` - ewwww!), or pick one of the networks this computer is on. Hosts that answer appear as they are found. New ones are checked; **Add selected** puts them in a group named "Scanned", which is created if needed. Hosts that are already in your list are shown but not added again. From there you can rename them or move them to other groups.

- In my informal home-based testing (with 70+ physical and virtual machines!) a /24 scan takes 15-20 seconds.  I would guess that a /16 would take an hour or more.  You can stop a scan at any time and save what was found.
- Each address gets 2 pings of up to one second. On your own subnet, ARP also finds devices that ignore pings. Devices that are asleep may still be missed.
- Names come from your router's or network's DNS. Hosts without one are named with their address.
- Virtualization: in WSL2 the configured subnet is usually WSL's own virtual network, which won't find much! Scan your home/office subnet instead.
- Be a good cybercitizen; scan only networks that you are allowed to scan!  PingMonster is not nmap, but it could be abused.  Don't do that!

## Logging

PingMonster can keep a log of what happened while it was running. It is off by default. To turn it on, open Settings, go to the General tab and check **Write a log of state changes and errors**.

```
2026-12-31 19:20:05  START  PingMonster 1.7.0, settings file /home/me/.config/pingmonster/PingMonster.ini
2026-12-31 19:20:05  STATE  Printer (printer.lan, 192.168.1.9): Online, 4 ms
2026-12-31 19:41:12  STATE  Printer (printer.lan, 192.168.1.9): Offline (was Online)
2026-12-31 19:55:30  STOP   PingMonster was closed
```

- **What is logged:** the first state of every host, each later change, pausing, and errors such as a settings file that cannot be saved. **Also log every ping** adds a `PING` line for every single ping.
- **Where:** next to the settings file, with the same name: `PingMonster.ini` logs to `PingMonster.log`. You can choose another file. A path without a folder is relative to the settings file.
- **Size:** at 1 MB a new file is started. The five previous ones are kept as `PingMonster.1.log` (the newest) to `PingMonster.5.log`.
- PingMonster adds to an existing log. It refuses to write to a file that is not one of its logs.
- A log that does not end with `STOP` means that the program was ended from outside, for example by closing its terminal window.
- The GUI programs and the text interface write the log. The `list`, `check` and `scan` commands do not. If the GUI program and the text interface run at the same time with the same settings file, both write to the log.

To see when a host went offline: `grep "STATE.*Printer.*Offline" PingMonster.log`

## Host States

| State | Meaning |
|---|---|
| Online | Replied to the last ping |
| Online (no ping) | Did not answer the ping, but answered ARP or a TCP connection. Counts as online |
| Offline | No reply before the timeout |
| Unreachable | A router or this computer reported no route to the host |
| Name not found | The hostname has no IPv4 address |
| Error | The ping could not be sent |
| Waiting | Not checked yet |
| Pinging... | A ping is in progress. Shown for at least half a second; the totals keep counting the last result |
| Paused | The host, its group, or everything is paused |

By default a host changes state after two failed pings in a row, with the second sent one second after the first, so one lost packet does not raise a false alarm. Set this to 1 in Settings to react to every miss.

A switched-off device on your own network normally shows as Offline. The "unreachable" report for it takes about three seconds, which is longer than the default two-second timeout. Raise the timeout to 4000 ms to see Unreachable instead.

## Hosts that ignore pings

Some devices, including many Windows PCs, are set to ignore pings. When a ping fails, PingMonster makes up to two more checks. If either is answered, the host is shown as "Online (no ping)", and the Response column says which one worked.

- **ARP** asks the local network who has the address. It works for hosts on the same subnet as this computer and is on by default; turn it off in Settings, on the General tab. The subnet scan uses it too.
- **TCP** tries to connect to a port you set for that host, such as 443 for a web server or 445 for a Windows PC. It works across routers. A refused connection also counts as an answer. No data is sent.

Neither check is proof when nothing answers: a phone that is asleep may miss all of them. ARP can also be wrong in two ways. After a device leaves, it can keep showing as online for up to about a minute, and a router set up for "proxy ARP" answers for addresses that are not in use. If a scan finds a host at every address, you may want to turn ARP off.

In WSL2's default network mode, ARP cannot see your "real" network, but TCP checks still work as long as you have a route to it.

## The Settings file

All settings, including group names and host specs are contained in a single text file, `PingMonster.ini` by default. This file is in standard .ini file format (yes, even on Linux; this started out as a Windows-only app.).

PingMonster uses the following rules (in order), and opens the first  .ini file that matches one:

1. Filename specified on the command line, e.g. `pingmonster lab.ini` (Linux) or `PingMonster-cli.exe lab.ini` (Windows). 
   **NOTE:** A file specified on the command line will be _created_ if it does not exist.
   You can optionally specify the `--config` switch before this argument, e.g. `PingMonster --config  /path/labhosts.ini`.
2. `PingMonster.ini` located in the same folder as the application (great for portable use!)
3. `PingMonster.ini` located in the user's homedir:
   - Windows: `%APPDATA%\PingMonster\PingMonster.ini`
   - Linux: `~/.config/pingmonster/PingMonster.ini`

If no file matches any of these rules, `PingMonster.ini` will be created in the user's home directory as indicated in rule #3.

It's important to remember that case sensitivity applies to Linux, but not Windows; on Linux `lab.ini` and `Lab.ini` refer to different files, while Windows does not allow you to create two files that differ only in case.  The best practice is to not rely on case sensitivity to differentiate files. 

If no .ini file is specified on the command line, PingMonster starts with the default file, _not the last one you opened_. It will not process an invalid  file (i.e. not a PingMonster-specific file in .ini format), so it cannot overwrite/corrupt the specified file.

_You can edit the .ini while PingMonster is running_; changes will be loaded once the change is detected (which might be a few seconds). Comments and lines with unknown/custom key values are kept, but not processed. If a key value is invalid, PingMonster says so, uses the default and saves a copy of your original file as `PingMonster.ini.bak`.

```ini
[General]
default_interval = 360
timeout_ms = 2000
arp_check = yes
log = no
log_pings = no
log_file = 
misses_before_offline = 2
always_on_top = no
list_font = DejaVu Sans
list_font_size = 12

[Colors]
online = #2E8B57
offline = #C62828

[Group 1]
name = TV Boxes
enabled = yes

[Host 1]
name = Living Room TV
address = 192.168.1.20
group = TV Boxes
interval = 15
tcp_port = 0
enabled = yes
always_visible = yes
```

Numbers in `[Host N]` and `[Group N]` are reassigned on save, so you can add a section with any number. A host that names a new group creates it.

## Linux user permissions to run `ping`

It's possible you will get the message "This account may not send pings" in a host's status details.  This happens when the user running PingMonster does not have sufficient permissions to ping network hosts.

Most Linux distributions allow all users to send pings, but this can and is restricted in some cases. PingMonster detects this problem and falls back to the system `ping` command. If both fail and you have sudo privileges, run `sudo setcap cap_net_raw+ep /usr/local/bin/pingmonster` (or `/usr/bin/pingmonster` if you installed the .deb version). The same applies for `pingmonster-cli`.

## Source Folder Content

- `src/core/`: settings, scheduling and ping, with no UI code
- `src/win32/`, `src/gtk/`: the windowed programs
- `src/cli/`: the console program
- `src/third_party/ftxui/`: [FTXUI](https://github.com/ArthurSonzogni/FTXUI) 7.0.3, the library behind the text interface. It is included, so there is nothing extra to install
- `src/tests/`: tests
- `Doxyfile`: settings for the code reference. `make docs` (needs `doxygen`) writes it to `build/docs/html/index.html` and reports anything left undocumented. It leaves out the GTK sources and anonymous namespaces.
- `docs/`: extra pages for the code reference
- `res/`: icons and logo. `pingmonster.svg` is the icon, `pingmonster-small.svg` the simpler drawing used up to 32 pixels, and `pingmonster-logo.svg` and `pingmonster-logo-dark.svg` the logo for light and dark backgrounds.

## License

PingMonster is released under the MIT license. See the `LICENSE` file in the project's root folder. 
The console program contains FTXUI, also under the MIT license; see `src/third_party/ftxui/LICENSE`. 
Include both files if you pass the program on.
