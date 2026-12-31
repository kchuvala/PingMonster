# PingMonster
#   Linux:          make            -> build/linux/pingmonster and pingmonster-cli
#   Windows/MSYS2:  make            -> build/windows/PingMonster.exe and pingmonster-cli.exe
#   Console only:   make cli        (no GTK needed)
#   Cross-compile:  make windows    (needs g++-mingw-w64-x86-64)
#   Tests:          make test
#   Debian package: make deb        (needs dpkg-dev)
#   Code reference: make docs       (needs doxygen)

CXXFLAGS ?= -O2
WARN     := -std=c++17 -Wall -Wextra -MMD -MP

ifeq ($(OS),Windows_NT)
  all: windows
  cli: build/windows/pingmonster-cli.exe
  WINCXX  ?= g++
  WINAR   ?= ar
  WINDRES ?= windres
else
  all: linux cli
  cli: build/linux/pingmonster-cli
  WINCXX  ?= x86_64-w64-mingw32-g++-posix
  WINAR   ?= x86_64-w64-mingw32-ar
  WINDRES ?= x86_64-w64-mingw32-windres
endif

CORE := core/ini.cpp core/config.cpp core/probe.cpp core/monitor.cpp core/scan.cpp core/app.cpp
L := build/linux
W := build/windows
CLI := cli/options.cpp cli/text.cpp cli/tui_main.cpp cli/tui_dialogs.cpp cli/tui_settings.cpp
FTXUI := $(wildcard third_party/ftxui/src/ftxui/*/*.cpp)
FTXUI_INC := -isystem third_party/ftxui/include
LCORE := $(patsubst %.cpp,$(L)/%.o,$(CORE) core/ping_linux.cpp)
WCORE := $(patsubst %.cpp,$(W)/%.o,$(CORE) core/ping_win.cpp)
LAPP  := $(patsubst %.cpp,$(L)/%.o,$(wildcard gtk/*.cpp)) $(L)/gtk/resources.o
LCLI  := $(patsubst %.cpp,$(L)/%.o,$(CLI) cli/term_linux.cpp) $(L)/libftxui.a
WCLI  := $(patsubst %.cpp,$(W)/%.o,$(CLI) cli/term_win.cpp) $(W)/libftxui.a
WAPP  := $(patsubst %.cpp,$(W)/%.o,$(wildcard win32/*.cpp)) $(W)/win32/rc.o
WINFLAGS := -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -DWINVER=0x0601
# The console program needs Windows 10 for its escape sequences.
WINCLI   := -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00
WINLIBS  := -static -lws2_32 -liphlpapi -lcomctl32 -lcomdlg32 -lgdi32 -lshell32

.PHONY: all linux windows cli install-cli test deb docs check-gtk clean install uninstall
linux: $(L)/pingmonster
windows: $(W)/PingMonster.exe $(W)/pingmonster-cli.exe

$(L)/pingmonster: $(LAPP) $(LCORE)
	$(CXX) $(LDFLAGS) $^ -o $@ $(shell pkg-config --libs gtk+-3.0) -pthread
$(W)/PingMonster.exe: $(WAPP) $(WCORE)
	$(WINCXX) -mwindows -s $(LDFLAGS) $^ -o $@ $(WINLIBS)

$(L)/pingmonster-cli: $(L)/cli/main_cli.o $(LCORE) $(LCLI)
	$(CXX) $(LDFLAGS) $(filter-out %.a,$^) $(L)/libftxui.a -o $@ -pthread
$(W)/pingmonster-cli.exe: $(W)/cli/main_cli.o $(WCORE) $(WCLI)
	$(WINCXX) -mconsole -s $(LDFLAGS) $(filter-out %.a,$^) $(W)/libftxui.a -o $@ -static -lws2_32 -liphlpapi -lshell32

# Stop early with a useful message if the GTK 3 development files are missing.
check-gtk:
	@pkg-config --exists gtk+-3.0 || { \
	  echo "GTK 3 development files were not found. Install them, then run make again:"; \
	  echo "  Debian/Ubuntu:  sudo apt install build-essential pkg-config libgtk-3-dev"; \
	  echo "  Fedora:         sudo dnf install gcc-c++ make pkgconf gtk3-devel"; \
	  echo "Or build only the console program, which does not need GTK:  make cli"; \
	  exit 1; }
$(LAPP): | check-gtk

$(L)/gtk/resources.o: res/pingmonster.gresource.xml $(wildcard res/icons/*.png)
	@mkdir -p $(@D)
	glib-compile-resources --sourcedir=res --generate-source --target=$(L)/gtk/resources.c $<
	$(CC) $(CFLAGS) $(shell pkg-config --cflags gtk+-3.0) -c $(L)/gtk/resources.c -o $@
$(L)/gtk/%.o: gtk/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(WARN) $(CXXFLAGS) $(shell pkg-config --cflags gtk+-3.0) -c $< -o $@
# FTXUI, the library behind the text interface. It is not our code, so its warnings are off.
$(L)/third_party/%.o: third_party/%.cpp
	@mkdir -p $(@D)
	$(CXX) -std=c++17 -w -MMD -MP $(CXXFLAGS) $(FTXUI_INC) -Ithird_party/ftxui/src -pthread -c $< -o $@
$(W)/third_party/%.o: third_party/%.cpp
	@mkdir -p $(@D)
	$(WINCXX) -std=c++17 -w -MMD -MP $(CXXFLAGS) $(FTXUI_INC) -Ithird_party/ftxui/src $(WINCLI) -c $< -o $@
$(L)/libftxui.a: $(patsubst %.cpp,$(L)/%.o,$(FTXUI))
	rm -f $@ && $(AR) rcs $@ $^
$(W)/libftxui.a: $(patsubst %.cpp,$(W)/%.o,$(FTXUI))
	rm -f $@ && $(WINAR) rcs $@ $^
$(L)/cli/%.o: cli/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(WARN) $(CXXFLAGS) $(FTXUI_INC) -pthread -c $< -o $@
$(W)/cli/%.o: cli/%.cpp
	@mkdir -p $(@D)
	$(WINCXX) $(WARN) $(CXXFLAGS) $(FTXUI_INC) $(WINCLI) -c $< -o $@
$(L)/tests/test_cli.o: tests/test_cli.cpp
	@mkdir -p $(@D)
	$(CXX) $(WARN) $(CXXFLAGS) $(FTXUI_INC) -pthread -c $< -o $@
$(W)/tests/test_cli.o: tests/test_cli.cpp
	@mkdir -p $(@D)
	$(WINCXX) $(WARN) $(CXXFLAGS) $(FTXUI_INC) $(WINCLI) -c $< -o $@
$(L)/%.o: %.cpp
	@mkdir -p $(@D)
	$(CXX) $(WARN) $(CXXFLAGS) -pthread -c $< -o $@
$(W)/%.o: %.cpp
	@mkdir -p $(@D)
	$(WINCXX) $(WARN) $(CXXFLAGS) $(WINFLAGS) -c $< -o $@
$(W)/win32/rc.o: win32/pingmonster.rc win32/resource.h win32/app.manifest res/pingmonster.ico
	@mkdir -p $(@D)
	$(WINDRES) -I win32 $< -o $@

ifeq ($(OS),Windows_NT)
test: $(W)/test_core.exe $(W)/test_cli.exe
	$(W)/test_core.exe
	$(W)/test_cli.exe
else
test: $(L)/test_core $(L)/test_cli
	$(L)/test_core
	$(L)/test_cli
endif
$(L)/test_core: $(L)/tests/test_core.o $(LCORE)
	$(CXX) $^ -o $@ -pthread
$(W)/test_core.exe: $(W)/tests/test_core.o $(WCORE)
	$(WINCXX) $^ -o $@ $(WINLIBS)

$(L)/test_cli: $(L)/tests/test_cli.o $(LCORE) $(LCLI)
	$(CXX) $^ -o $@ -pthread
$(W)/test_cli.exe: $(W)/tests/test_cli.o $(WCORE) $(WCLI)
	$(WINCXX) $^ -o $@ $(WINLIBS)

PREFIX ?= /usr/local
install-cli: cli
	install -Dm755 $(L)/pingmonster-cli $(DESTDIR)$(PREFIX)/bin/pingmonster-cli
install: linux
	install -Dm755 $(L)/pingmonster $(DESTDIR)$(PREFIX)/bin/pingmonster
	install -Dm644 res/pingmonster.desktop $(DESTDIR)$(PREFIX)/share/applications/pingmonster.desktop
	install -Dm644 res/pingmonster.svg $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/pingmonster.svg
	for n in 16 24 32 48 64 128 256 512; do \
	  install -Dm644 res/icons/pingmonster-$$n.png $(DESTDIR)$(PREFIX)/share/icons/hicolor/$${n}x$${n}/apps/pingmonster.png || exit 1; done
uninstall:
	rm -f $(DESTDIR)$(PREFIX)/share/icons/hicolor/*/apps/pingmonster.png
	rm -f $(DESTDIR)$(PREFIX)/bin/pingmonster-cli
	rm -f $(DESTDIR)$(PREFIX)/bin/pingmonster $(DESTDIR)$(PREFIX)/share/applications/pingmonster.desktop \
	      $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/pingmonster.svg
deb:
	sh packaging/build-deb.sh
docs:
	@mkdir -p build
	doxygen Doxyfile
clean:
	rm -rf build
-include $(shell find build -name '*.d' 2>/dev/null)
