# PingMonster Test Plan

This doc describes how PingMonster is tested, what each test case covers, and what things still must be checked by hand. 

This doc is current as of v1.8.0. 

For design and architecture notes on PingMonster (helpful to understand some tests), see [Design and Architecture](architecture.md).

**Contents**

- [Approach](#approach)
- [Running the tests](#running-the-tests)
- [Core tests](#core-tests)
- [Console tests](#console-tests)
- [Manual checks](#manual-checks)
- [What is not covered](#what-is-not-covered)
- [Adding a test](#adding-a-test)

## Approach

There are two automated test programs. They need no test framework, they are written in C++, and compiled with the same compiler used to build PingMonster.

| Program | Source | Tests |
|---|---|---|
| `test_core` | `src/tests/test_core.cpp` | The shared code in `src/core/`, which all four programs use |
| `test_cli` | `src/tests/test_cli.cpp` | The command line, text output and the console/text interface of `pingmonster-cli` |

The approach follows from how the code is divided:

- **Most logic is in the shared core,** so one set of tests covers what the windowed and terminal programs have in common.
- **Fake network:** pinging, scanning and the checks for silent hosts are tested with made-up replies. That makes it possible to test lost packets, missing permissions, and slow or silent hosts on any computer. A few cases send real pings, mostly to this computer.
- **Real files:** tests of settings and logs write to a temporary folder, and remove most of it afterwards. Your own settings are not touched.
- **Real screens:** the console text interface is drawn on a screen in memory. The tests press keys, click on what they see, and read the result from the screen and the settings.
- **Real time:** tests of intervals and retries wait for them to happen, so the whole run takes about 25 seconds.

The same tests run on Linux and on Windows. What only the platform can do, such as drawing a window, is checked [by hand](#manual-checks).

## Running the tests

| Command | Runs |
|---|---|
| `make test` | Both programs, built for this system |
| `make all` | The same, after building everything else |
| `build/linux/test_core` | Only the core tests, once they are built |

Each check that fails prints its line number and condition. Each program ends with a summary, and returns 0 only if every check passed:

```
199 checks, 0 failed
console: 120 checks, 0 failed
```

- **The number of checks** of `test_core` varies with the computer. There is one for each network that the computer is on.
- **Network:** the tests pass without a network connection, as long as the loopback interface (`127.0.0.1`) is up.
- **Permissions:** the account must be allowed to send pings. See [Troubleshooting](users-guide.md#troubleshooting).
- **Busy computers:** several cases depend on timing, so a heavily loaded computer can cause a failure. Run the test again on its own, but look into a failure that comes back. One of these turned out to be a real bug that was fixed in version 1.7.0.

**Windows tests from Linux:** build the test programs with the cross-compiler, then run them on a Windows PC or with Wine. In Wine, use a UTF-8 locale such as `LC_ALL=C.UTF-8`, because one case uses a file name with an accent.

```sh
make build/windows/test_core.exe build/windows/test_cli.exe
```

## Core tests

The name before each colon is a function in `src/tests/test_core.cpp`, in the order in which they run.

### addresses: hostnames and IPv4 addresses

- Accepts valid IPv4 addresses and hostnames, including names with digits, underscores or a final dot.
- Rejects wrong IPv4 addresses, IPv6, addresses with a port, and names with spaces or shell characters.

### ini: reading and writing settings

- Reads a settings file with Windows line endings, comments and sections in any order.
- Applies defaults to missing keys, and creates a group that only a host mentions.
- Keeps comments, unknown keys and unknown sections when it writes the file.
- Gives the same file again after reading what it wrote.
- Reports each invalid value, and uses the default instead or leaves out the host.
- Reads and writes the list font, and keeps the font size within its limits when zooming.
- Has the right default color and name for the "Pinging..." state.

### editing: changing hosts and groups

- Adds hosts in the order of their groups, and matches group names regardless of case.
- Moves hosts and groups up and down, but not past the end of their list.
- Renames a group together with its hosts, and keeps the hosts of a group that is removed.
- Collapses and expands all groups, and saves that.

### tiles: layout of the tiles

- Fits the tiles of always-visible hosts into the window, and makes them smaller when there are many.
- Adjusts their size to the list font.
- Finds the tile under the mouse pointer, and none between or beside the tiles.

### files: the settings file on disk

- Creates the settings file and its folder on the first start, with the example groups.
- Saves a host, including a name with accents, and reads it again after a restart.
- Sorts scan results into new hosts and hosts already in the list.
- Loads a change made by another program once the file has settled, and keeps the identity of known hosts.
- Builds the rows of the main window, with and without collapsed groups.
- Does not overwrite someone else's late edit when it closes.
- Makes a `.bak` copy of a file with invalid values.

### otherFiles: opening and saving other files

- Understands the command line of the windowed programs, and rejects wrong options.
- Opens another settings file, including an empty one.
- Refuses files that are not PingMonster settings, folders and missing files, and keeps the current file.
- Saves under a new name without changing the old file.
- Never writes to a file that belongs to another program.

### monitor: intervals, pausing and retries

Uses fake pings.

- Pings each host at its own interval, and never pings a paused one.
- Pauses and resumes a group, and everything.
- Keeps the state after one missed ping, and changes it after two.
- Shows "Pinging..." long enough to be seen, even if the reply comes at once.

### slowPingEdits: changes during a ping

Uses fake pings that take 700 ms.

- Edits and removes hosts while 100 of them are being pinged. An edited host starts over as Waiting.
- Shuts down without waiting for pings that are still under way.

### scanning: subnet scans

Uses fake pings, except for the last case.

- Reads subnets as a prefix length or a netmask, and rejects invalid and oversized ones.
- Pings every address of a /24, tries again if there is no answer, and lists the hosts in address order with their names.
- Adds new hosts to the group "Scanned", but none that are already in the list.
- Stops a scan at once, starts another, and reports an error such as a missing permission.
- Gets the real subnets of this computer in a form that can be scanned.

### noPing: hosts that ignore pings

- Shows a silent host as "Online (no ping)" when it answers ARP or its TCP port, and as Offline when it stops.
- Leaves ARP out when it is turned off, both in the monitor and in a scan.
- Saves the ARP setting and the TCP port.
- Treats a refused TCP connection as an answer. This uses a real connection to this computer.
- Does not claim an ARP answer for addresses where ARP cannot work.

### logFile: the log file

- Writes the right format, and nothing before the log is opened or after it is closed.
- Replaces control characters in the text.
- Adds to an existing log, but refuses a file that is not a PingMonster log, and leaves it unchanged.
- Starts a new file at the size limit, and keeps five old ones.
- Loses and breaks no line when four threads and two logs write to the same file.
- Carries on after the folder was gone for a while.

### logEvents: what is logged

Uses fake pings.

- Logs the first state of each host, then only changes, with the state before.
- Does not log a single missed ping as a change.
- Logs pausing and resuming.
- Logs every ping only if that is turned on.
- Writes nothing once the log is closed or removed.

### logApp: starting and ending the log

- Writes a log only in programs that stay open, so not for `list`, `check` and `scan`.
- Finds the log file next to the settings file, or at the path in the settings.
- Moves to another log file, and leaves a note about it in the old one.
- Refuses to use the settings file as the log.
- Logs a repeated error only once.
- Notes when logging is turned off and when the program closes.

### realPing: real pings

Uses real pings.

- Gets a reply from `127.0.0.1` and `localhost`.
- Reports a name that does not exist as "Name not found".
- Reports an address that nobody uses as Offline or Unreachable.

## Console tests

The name before each colon is a function in `src/tests/test_cli.cpp`, in the order in which they run.

### options: the command line

- Understands every command and option, `--config`, and names after `--`.
- Rejects mistyped commands, missing or extra arguments, and options that don't belong to the command, such as `list --add`.

### text: text output

- Measures and shortens text with accents, wide characters and combining marks.
- Makes control characters harmless, so that a host's name cannot send commands to the terminal.
- Falls back to plain ASCII for terminals without Unicode.
- Chooses the right escape codes for 16, 256 and all colors, and none without color.
- Writes correctly-formatted JSON output when `--json` is specified.

### mainScreen: the main screen

- Shows the tiles, groups, hosts and totals.
- Adds a host: keeps the dialog open for a wrong address, and offers a list of groups.
- Edits a host: creates a new group, refuses a wrong interval, and changes nothing after Cancel.
- Pauses, shows as a tile, and shows details, by key.
- Pauses, collapses and expands groups, and pauses everything.
- Asks before it removes a host, with Cancel as the default.
- Opens menus by key and by right-click, and edits by double-click.
- Quits with Q, but not with Esc.
- Loads a change made by another program, but not while a dialog is open.

### settings: the Settings window

- Changes nothing until Apply or OK, and nothing at all after Cancel.
- Marks several hosts and pauses them together.
- Moves, adds and removes hosts and groups, and refuses a group name that is in use.
- Accepts a color typed as `#RRGGBB` or chosen from the list, and refuses a wrong one.
- Goes to the tab with the mistake when a number is wrong.
- Turns logging on and off, and refuses a log file that is not a log.
- Saves everything, which is checked by reading the file again.

### filesAndScan: files and scans

- Saves under a new name, and asks before it replaces a file.
- Opens a file by name or from the list, and refuses a file that is not PingMonster's.
- Scans `127.0.0.0/29` with real pings, tells new hosts from known ones, and adds only those that are checked.

### sizes: screen sizes

- Draws every window at 63 screen sizes, from 1 x 1 to 132 x 50, with and without color and Unicode, without crashing.
- Uses only ASCII when the terminal has no Unicode.
- Keeps the buttons of the Settings window in view at 80 x 24.

## Manual checks

These cover the things that the automated tests cannot.  All should be verified before issuing a new release. _Should_ be.  YMMV!

**GUI versions,** on both Linux and Windows:

1. Start with a new settings file. Add, edit and remove a host.
2. Scan a subnet, and add some of the hosts found.
3. Open each tab of Settings. Change a color, the font and the log file, and choose Apply.
4. Pause and resume a host, a group and everything. Collapse and expand the groups.
5. Check the size of the text and tiles at another display scale and list font.
6. Close and restart. The window size, hosts and settings should be back.

**Console versions,** e.g. in Windows Terminal, and on a Linux terminal (whether native or in a console app under a GUI, but I prefer a non-GUI environment to test:

1. Check that the colors and window borders look right.
2. Check the arrow keys, Esc, the function keys and the mouse.
3. Resize the window, also while a dialog is open.
4. Quit with Q and with Ctrl+C. The terminal should be back to normal.

**Commands:**

1. Run `list`, `check` and `scan`, also with `--json`, and compare the exit codes with the [User's Guide](users-guide.md#exit-codes).
2. Run `check` with an address that is not in the list, then again with `--add`. The host should be in the group "Scanned".
3. Run `check --add` with a name that does not exist, and with the IP address of a host that is listed by name. Neither should be added.

**Network:** find a device that ignores pings, such as a Windows PC. It should be shown as "Online (no ping)", on Linux and on Windows.

**Packages:** install both `.deb` packages, start both programs, and remove them again.

**Documentation:** `make docs` should give no warnings.

**Release files:** build them from a fresh copy of `main`. After publishing, download them and compare them with `SHA256SUMS.txt`.

## What is not covered

- **The windowed programs** (`src/gtk/` and `src/win32/`) have no automated tests. They contain little logic, but mistakes in them are only found by hand.
- **Running the commands:** the tests cover the options of `list`, `check` and `scan`, but not their output, exit codes or `check --add`. That code is in `src/cli/main_cli.cpp`.
- **Real terminals:** the tests give keys directly to the console/text interface. They don't show whether a terminal sends the _right_ codes.
- **ARP:** a real ARP answer needs another device, so only the cases without an answer are automated.
- **Long runs:** there is no test of memory use or stability over days.  Need to prove it doesn't leak.
- **Automation:** the tests run only when you run them! (IOW, they are not run by GitHub or any other automation tool).  I should do something about that... someday.

## Adding a test

1. Add the checks to the function that covers the subject, or write a new one and call it in `main()` at the end of the file.
2. Use `CHECK(condition)` for each thing that must be true.
3. Use fake pings where possible. The constructors of pm::Monitor and pm::Scanner accept them.
4. Use TDD!  To fix a bug, first add a check that fails because of it, and only passes when the bug is fixed.
5. Come back here and describe the new case in this document. (Claude is *spectacular* at doing this for you.)
