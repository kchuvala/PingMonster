![PingMonster](res/pingmonster-logo.png)

# PingMonster

Watches a list of hosts by pinging each one on its own schedule. Windows (Win32) and Linux (GTK 3), plus a console program for both, sharing one C++17 core.

## Build

| Where | Install | Command | Result |
|---|---|---|---|
| Windows, MSYS2 UCRT64 or MINGW64 shell | `pacman -S make $MINGW_PACKAGE_PREFIX-gcc` | `make` | `build/windows/PingMonster.exe`, `pingmonster-cli.exe` |
| Debian / Ubuntu | `sudo apt install build-essential pkg-config libgtk-3-dev` | `make` | `build/linux/pingmonster`, `pingmonster-cli` |
| Fedora | `sudo dnf install gcc-c++ make pkgconf gtk3-devel` | `make` | `build/linux/pingmonster`, `pingmonster-cli` |
| Linux, console program only | `sudo apt install build-essential` | `make cli` | `build/linux/pingmonster-cli` |
| Linux, building for Windows | `sudo apt install g++-mingw-w64-x86-64` | `make windows` | `build/windows/PingMonster.exe`, `pingmonster-cli.exe` |

In WSL2, follow the Debian / Ubuntu row. Showing the window needs WSLg, which is part of current WSL versions (`wsl --update` in Windows installs it).

The Windows programs are single files with no DLLs to ship. On Linux, `sudo make install` adds the windowed program to the applications menu, and `sudo make install-cli` installs the console program. `make test` runs the tests; some of them need a working network.

## Debian / Ubuntu package

```sh
sudo apt install ./pingmonster_1.6.0_amd64.deb       # windowed program, with anything it needs
sudo apt install ./pingmonster-cli_1.6.0_amd64.deb   # console program; does not need GTK
sudo apt remove pingmonster pingmonster-cli          # uninstall; your settings are kept
```

`make deb` rebuilds both packages into `build/` for the system it runs on (needs `dpkg-dev`).

## Use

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

## Console program

`pingmonster-cli` uses the same settings file as the windowed program and runs anywhere there is a terminal, including over SSH. On Windows, the text interface needs Windows 10 or later.

```sh
pingmonster-cli                              # text interface
pingmonster-cli list                         # list hosts without pinging them
pingmonster-cli check                        # ping every host once and print the results
pingmonster-cli check "TV Boxes" 10.0.0.5    # only these groups, names or addresses
pingmonster-cli scan 192.168.1.0/24 --add    # find hosts and add new ones to "Scanned"
```

- **Text interface:** it does what the windowed program does, except for the font and window options: live status, adding and editing hosts and groups, colors, timing, subnet scans, and opening and saving settings files.
- **Keys:** M opens a menu with every command and its key, and ? shows help. The arrow keys select and Enter edits a host or folds a group. In a window, Tab moves to the next field, Space checks a box, Enter confirms and Esc closes.
- **Mouse:** in terminals that support it, click to select, double-click to edit and right-click for the menu.
- **Scripts:** add `--json` for output that programs can read. `check` exits with 0 if every host that is not paused is online, 1 if one is not, and 2 on an error. `check` and `list` never change the settings file.
- **Another settings file:** `pingmonster-cli lab.ini` for the text interface, or `--config lab.ini` with any command.
- **Colors** use the closest match that the terminal has. `--no-color` or the `NO_COLOR` variable turns them off.

`pingmonster-cli --help` lists every option.

## Scanning a subnet

Enter a subnet such as `192.168.1.0/24` (or `192.168.1.0/255.255.255.0`), or pick one of the networks this computer is on. Hosts that answer appear as they are found. New ones are checked; **Add selected** puts them in a group named "Scanned", which is created if needed. Hosts that are already in your list are shown but not added again. From there you can rename them or move them to other groups.

- The largest subnet is a /16. A /24 takes about ten to twenty seconds, and a /16 can take an hour or more; you can stop at any time and keep what was found.
- Each address gets two pings of up to one second. On your own subnet, ARP also finds devices that ignore pings. Devices that are asleep may still be missed.
- Names come from your router's or network's DNS. Hosts without one are named after their address.
- In WSL2 the suggested subnet is usually WSL's own virtual network. Type your home or office subnet instead.
- Scan only networks you are allowed to scan.

## States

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

Neither check is proof when nothing answers: a phone that is asleep may miss all of them. ARP can also be wrong in two ways. After a device leaves, it can keep showing as online for up to about a minute, and a router set up for "proxy ARP" answers for addresses that are not in use. If a scan finds a host at every address, turn ARP off.

In WSL2's default network mode, ARP cannot see your real network. TCP checks still work there.

## Settings file

Everything is in one text file, `PingMonster.ini`. The first of these that applies is used:

1. The file named on the command line: `pingmonster lab.ini` or `PingMonster.exe lab.ini`. It is created if it does not exist. `--config lab.ini` also works
2. `PingMonster.ini` in the same folder as the program, if it exists (portable use)
3. Windows: `%APPDATA%\PingMonster\PingMonster.ini`. Linux: `~/.config/pingmonster/PingMonster.ini`

Without a file on the command line, PingMonster always starts with the default file, not the last one you opened. It refuses to open a file that is not a PingMonster settings file, so it cannot overwrite one by mistake.

You can edit it while PingMonster is running; changes load within a few seconds. Comments and unknown keys are kept. If a value is invalid, PingMonster says so, uses the default and saves a copy of your original as `PingMonster.ini.bak`.

```ini
[General]
default_interval = 360
timeout_ms = 2000
arp_check = yes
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

## Linux: "This account may not send pings"

Most distributions let every user send pings. PingMonster also falls back to the system `ping` command. If both fail, run `sudo setcap cap_net_raw+ep /usr/local/bin/pingmonster`, or use `/usr/bin/pingmonster` if you installed the .deb. Do the same for `pingmonster-cli` if you use it.

## Source

- `core/`: settings, scheduling and ping, with no UI code
- `win32/`, `gtk/`: the windowed programs
- `cli/`: the console program
- `third_party/ftxui/`: [FTXUI](https://github.com/ArthurSonzogni/FTXUI) 7.0.3, the library behind the text interface. It is included, so there is nothing extra to install
- `tests/`: tests
- `Doxyfile`: settings for the code reference. `make docs` (needs `doxygen`) writes it to `build/docs/html/index.html` and reports anything left undocumented. It leaves out the GTK sources and anonymous namespaces.
- `docs/`: extra pages for the code reference
- `res/`: icons and logo. `pingmonster.svg` is the icon, `pingmonster-small.svg` the simpler drawing used up to 32 pixels, and `pingmonster-logo.svg` and `pingmonster-logo-dark.svg` the logo for light and dark backgrounds.

## License

MIT. See the `LICENSE` file. The console program contains FTXUI, also under the MIT license; see `third_party/ftxui/LICENSE`. Include both files if you pass the program on.
