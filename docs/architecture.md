# Design and Architecture

This page shows how the major parts of PingMonster work together: its threads, event loops, and main data structures. It is for people who read or change the code. To learn how to use the program, see the [User's Guide](users-guide.md).

The design comes down to three rules:

1. **One UI thread** does all the drawing and handles all settings.
2. **Background threads** do everything that can block on the network.
3. The two sides meet only in **a few objects that are protected by a mutex**. Background threads never call into the user interface.

**Contents**

- [Components and threads](#components-and-threads)
- [The ping workers](#the-ping-workers)
- [The UI thread](#the-ui-thread)
- [Main data structures](#main-data-structures)
- [Locking rules](#locking-rules)
- [Starting and closing](#starting-and-closing)
- [Testing without a network](#testing-without-a-network)

## Components and threads

![The front ends call App on the UI thread. App shares data with the ping and scan workers through Monitor::Shared, Log and Scanner::Shared. The workers call the network functions.](images/arch-components.svg)

- **Front ends** are the only code that draws. Each is a thin layer over pm::App and holds no monitoring logic.
- **App** reads and writes the settings file, starts and ends the log, and builds what the main window shows.
- **Monitor** pings every host at its own interval.
- **Scanner** pings every address of a subnet once. The scan window or the `scan` command owns it, not App.
- **Network functions** are declared in src/core/ping.h. Each platform has its own version of them. Only one of `ping_linux.cpp` and `ping_win.cpp` is compiled.

| Folder | Runs on | Event loop |
|---|---|---|
| `src/gtk/` | UI thread | `gtk_main()`, with a 200 ms timer |
| `src/win32/` | UI thread | `GetMessageW()`, with a 200 ms `WM_TIMER` |
| `src/cli/`, text interface | UI thread | FTXUI's `RunOnce()` every 20 ms, checking for results every 100 ms |
| `src/cli/`, commands | Main thread | None. `check` and `scan` look at the results repeatedly until all are in |
| `src/core/` | Both | None |

## The ping workers

There is no scheduler thread. The workers share one list of hosts, and each idle worker waits for the host that is due next. There are as many workers as hosts, but never more than 32.

![One round of a ping worker: choose a host, wait until it is due, ping it, try ARP and TCP if that failed, check that the result is still wanted and the state certain, update the status, and write the log.](images/arch-worker.svg)

- **Waking up:** a worker sleeps on a condition variable until its host is due. A change to the settings, or "ping now", wakes all of them to look at the list again.
- **Epoch:** a host gets a new number whenever its address or TCP port is edited, or it is paused or resumed. A ping that was already under way still carries the old number, so its late result is dropped.
- **Lost packets:** one failed ping does not change the state. The host is tried again within a second, and changes state after `misses_before_offline` failures in a row.

The scan workers are simpler. They take addresses from a counter until none are left or the scan is stopped. Each address gets up to two pings, then ARP, and a name lookup if it answered.

## The UI thread

![On the left, a timer tick checks for a new version number, builds the View and redraws. On the right, an edit is committed, passed to the monitor and saved.](images/arch-ui-thread.svg)

- **Showing results:** the workers only raise a version number. The timer compares it with the last one it saw, so nothing is redrawn while nothing changes. The scan window follows its scan in a similar way, with a timer of its own.
- **Applying a change:** dialogs work on a copy of the settings. Nothing takes effect until pm::App::commit() is called, so Cancel only has to throw the copy away.
- **Saving:** the settings are written to a temporary file, which then replaces the old one. A crash cannot leave half a file.
- **Edits from outside:** about once a second, the timer also calls pm::App::pollReload(). It loads the settings file again if another program changed it, but waits until the file has stopped changing.

## Main data structures

| Structure | Holds | Used by |
|---|---|---|
| pm::IniDoc | The sections and lines of an INI file, with comments | Config, while reading and writing |
| pm::Config | All settings, with the lists of groups and hosts | UI thread only. The monitor copies what it needs |
| pm::Group, pm::Host | One group or host, as the user set it up | UI thread only |
| pm::HostStatus | Live status of a host: state, response time, last seen | Workers write it. The UI gets a copy from pm::Monitor::snapshot() |
| pm::PingResult | The outcome of one ping | One worker at a time |
| pm::View | Tiles, rows and the status text, ready to draw | UI thread only |
| pm::ScanProgress, pm::FoundHost | How far a scan is, and what it found | Workers write it. The UI gets a copy from pm::Scanner::progress() |
| pm::LogLine | One event for the log | Any thread |

Settings and live status are kept apart on purpose. pm::Host never holds a result, and pm::HostStatus is never saved. They are matched by pm::Host::id, which exists only while the program runs. Reloading the settings file keeps the ids of hosts whose name and address are unchanged, so their status is not lost.

## Locking rules

| Mutex | Protects | Held for |
|---|---|---|
| In `Monitor::Shared` | The schedule and the status of every host | Short steps in memory. It is released during pings and log writes |
| In `Scanner::Shared` | The next address and the results of a scan | Short steps in memory. It is released during pings and name lookups |
| In pm::Log | The log file and its state | One write to the file |

If you change this code:

- Never hold the monitor's or scanner's mutex while something can block, such as a ping, a name lookup, or a file.
- After taking the mutex again, look the host up again by its epoch. The list may have been replaced in the meantime.
- Give the UI copies, never pointers into shared data.

## Starting and closing

**Starting:** the program chooses a settings file and calls pm::App::open(). That reads the file, opens the log if it is turned on, and passes the settings to the monitor, which starts the workers. Then the event loop begins.

**Closing:** the workers are detached, and each holds a `std::shared_ptr` to the shared data. The destructor of Monitor only sets a stop flag, so the program does not wait for pings that are still under way. App writes the last line of the log before the monitor is destroyed.

## Testing without a network

Monitor and Scanner get their ping functions as constructor arguments. The tests in src/tests/test_core.cpp pass in fake ones, so most of them need no network. src/tests/test_cli.cpp draws the text interface on a screen in memory and types keys into it.

The [Test Plan](TESTPLAN.md) describes the overall approach, every test case, and what is checked by hand.
