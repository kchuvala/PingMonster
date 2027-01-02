![PingMonster](res/pingmonster-logo.png)

# PingMonster
<!-- @cond GITHUB_ONLY
-->
[![GitHub release (latest by date)](https://img.shields.io/github/v/release/kchuvala/PingMonster?include_prereleases)](https://github.com/kchuvala/PingMonster/releases/latest)
<!-- @endcond
-->

**PingMonster** is a simple "aliveness" monitor that pings a user-defined list of network hosts, each at an interval of your choosing. 

## Quick Start
- Windows users can test-drive it by downloading `PingMonster.exe` and running it.  No install required!  No registry required!  No DLLs required!  No .Net (or anything else) required!
- Linux users who can install .deb packages (Debian, Ubuntu, Mint, etc.) can download and install it (`dpkg -i /path/to/pingmonster<release>.deb`)
- New!  Both Windows and Linux versions now have a command line version (`pingmonster-cli.exe` and `pingmonster-cli`, respectively).  Run `pingmonster-cli --help` for a quick start.

## The Details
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

`make test` runs the tests; note that some tests require a working network, so if you're in a disconnected VM, the only thing you can ping is localhost. The [Test Plan](docs/TESTPLAN.md) describes the approach and every test case.

## Debian / Ubuntu package

```sh
sudo apt install ./pingmonster_1.8.0_amd64.deb       # windowed program, with anything it needs
sudo apt install ./pingmonster-cli_1.8.0_amd64.deb   # console program; does not need GTK
sudo apt remove pingmonster pingmonster-cli          # uninstall; your settings are kept
```

`make deb` rebuilds both packages into `build/` for the system it runs on (needs `dpkg-dev`).

On Debian et al, `make all` does everything in one go: the Linux programs, both packages, the Windows programs, the code reference, and the tests. It needs all the tools named above, plus `doxygen`. In MSYS2, it builds the Windows programs and the code reference, and runs the tests.

## Using PingMonster

![The main window](docs/images/main-window.png)

The **[User's Guide](docs/users-guide.md)** covers everything: 
- [Quick start](docs/users-guide.md#quick-start) and [the main window](docs/users-guide.md#the-main-window)
- [Host states](docs/users-guide.md#host-states) and what they mean
- [Scanning a subnet](docs/users-guide.md#scanning-a-subnet) to find your hosts
- [Settings](docs/users-guide.md#settings), [the settings file](docs/users-guide.md#the-settings-file) and [logging](docs/users-guide.md#logging)
- [The text interface](docs/users-guide.md#the-text-interface) and [commands for scripts](docs/users-guide.md#commands-for-scripts)
- [Troubleshooting](docs/users-guide.md#troubleshooting), including [hosts that ignore pings](docs/users-guide.md#hosts-that-ignore-pings) and [ping permissions on Linux](docs/users-guide.md#this-account-may-not-send-pings-linux)

The short version: run the program, then use **Tools > Scan subnet** to find your hosts or **Add host** to enter them yourself. Changes made in the program are saved right away.

## Command Line Interface (CLI) Versions

The CLI versions of PingMonster do almost everything the GUI apps do, use the same settings file, and can run anywhere there is a terminal, including over SSH!

```sh
pingmonster-cli                              # text interface; press M for the menu or ? for help
pingmonster-cli list                         # list configured hosts without pinging them
pingmonster-cli check                        # ping every host once and print the results
pingmonster-cli check "TV Boxes" 10.0.0.5    # ping only the specified groups/names/addresses and exit
pingmonster-cli check 10.0.0.5 --add         # ping any host, and add it to the "Scanned" group if it is new
pingmonster-cli scan 192.168.1.0/24 --add    # scan the specified subnet and add new hosts to the "Scanned" group
pingmonster-cli --help                       # list every command line operation and option
```

Windows-specific notes:
- The text/console interface runs only under Windows 10 or later.  I have not tested it on Windows Server Core, but I suspect it would work just fine.  If you try it, let me know how it goes!  
- I do not plan to support any earlier versions of Windows. I had an early version that worked on XP (tested in a VM), but candidly, it stunk, and badly needed the FTXUI treatment!

Be a good cybercitizen; scan only networks that you are allowed to scan!  PingMonster is not nmap, but it could be abused.  Don't do that!

## Source Folder Content

- `src/core/`: settings, scheduling and ping, with no UI code
- `src/win32/`, `src/gtk/`: the windowed programs
- `src/cli/`: the console program
- `src/third_party/ftxui/`: [FTXUI](https://github.com/ArthurSonzogni/FTXUI) 7.0.3, the library behind the text interface. It is included, so there is nothing extra to install
- `src/tests/`: tests; see the [Test Plan](docs/TESTPLAN.md)
- `Doxyfile`: settings for the code reference. `make docs` (needs `doxygen`) writes it to `build/docs/html/index.html` and reports anything left undocumented. It leaves out the GTK sources and anonymous namespaces.
- `docs/`: the [User's Guide](docs/users-guide.md) with its screenshots, [Design and Architecture](docs/architecture.md) with diagrams of the threads, event loops and main structures, the [Test Plan](docs/TESTPLAN.md), and extra pages for the code reference
- `res/`: icons and logo. `pingmonster.svg` is the icon, `pingmonster-small.svg` the simpler drawing used up to 32 pixels, and `pingmonster-logo.svg` and `pingmonster-logo-dark.svg` the logo for light and dark backgrounds.

## License

PingMonster is released under the MIT license. See the `LICENSE` file in the project's root folder. 
The console program contains FTXUI, also under the MIT license; see `src/third_party/ftxui/LICENSE`. 
Include both files if you pass the program on.
