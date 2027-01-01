/**
 * @file src/tests/test_core.cpp
 * @brief Tests for the shared core. The exit code is 0 if every check passes.
 */
#include "../core/app.h"
#include <atomic>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>
using namespace pm;
namespace fs = std::filesystem;
static int fails = 0;                      ///< Number of failed checks.
static int checks = 0;                     ///< Number of checks made.

/**
 * @brief Counts a check and reports the line if the condition is false.
 *
 * @param[in] x Condition that should be true.
 */
#define CHECK(x) do { ++checks; if (!(x)) { ++fails; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

/**
 * @brief Sleeps.
 *
 * @param[in] ms Time in milliseconds.
 */
static void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

/**
 * @brief Reads a whole file.
 *
 * @param[in] p File path.
 * @return The contents.
 */
static std::string slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }

/**
 * @brief Replaces the contents of a file.
 *
 * @param[in] p File path.
 * @param[in] s New contents.
 */
static void spit(const fs::path& p, const std::string& s) { std::ofstream f(p, std::ios::binary); f << s; }

/**
 * @brief Tests checkAddress() with valid and invalid addresses.
 */
static void addresses() {
    for (const char* a : {"192.168.1.1", "0.0.0.0", "tv", "living-room.local", "my_tv", "a.b.c.", "3com.com", "10.0.0.5.example"}) CHECK(checkAddress(a).empty());
    for (const char* a : {"", "192.168.1", "192.168.1.300", "1.2.3.4.5", "01.2.3.4", "-tv", "tv-", "a..b", "tv box", "fe80::1", "host:80", "a;rm", "$(x)"}) CHECK(!checkAddress(a).empty());
}

/**
 * @brief Tests reading and writing settings, including comments, unknown keys and invalid values.
 */
static void ini() {
    const std::string text =
        "\xEF\xBB\xBF; my file\r\n\r\n[General]\r\ndefault_interval=45\r\n; note\r\nfuture_key = 7\r\n\r\n"
        "[Colors]\r\nonline = #010203\r\n\r\n"
        "; the phone\r\n[Host 9]\r\nname = Mom's = phone ; x\r\naddress = 10.0.0.9\r\ngroup = phones\r\n\r\n"
        "[Group 1]\r\nname = Phones\r\nenabled = no\r\n\r\n[Host 2]\r\naddress = tv.local\r\ngroup = New Group\r\ninterval = 5\r\nalways_visible = 1\r\n"
        "[Custom]\r\na = b\r\n";
    std::vector<std::string> w;
    Config c = Config::parse(text, w);
    CHECK(w.empty());
    CHECK(c.defaultInterval == 45 && c.hosts.size() == 2 && c.groups.size() == 2);
    CHECK(c.hosts[0].name == "Mom's = phone ; x" && c.hosts[0].group == "Phones" && c.hosts[0].interval == 45);
    CHECK(c.hosts[1].name == "tv.local" && c.hosts[1].interval == 5 && c.hosts[1].pinned);
    CHECK(!c.groups[0].enabled && c.groups[1].name == "New Group");
    CHECK((c.colors[int(State::Online)] == Color{1, 2, 3}));
    std::string out = c.str();
    for (const char* s : {"; my file", "; note", "future_key = 7", "; the phone\n[Host 1]", "[Custom]\na = b"}) CHECK(out.find(s) != std::string::npos);
    Config d = Config::parse(out, w);
    CHECK(w.empty() && d.str() == out);                       // stable round trip
    w.clear();
    Config e = Config::parse("[General]\ntimeout_ms = abc\n[Host 1]\naddress=1.2.3.999\ninterval = 0\n[Host 2]\nname=x\n[Colors]\nonline=red\n", w);
    CHECK(w.size() == 5 && e.timeoutMs == 2000 && e.hosts.size() == 1 && e.hosts[0].interval == 360 && e.defaultInterval == 360);
    w.clear();
    e = Config::parse("[General]\nlist_font = DejaVu Sans Mono\nlist_font_size = 14\nlist_font_bold = yes\n[Colors]\npinging = #112233\n", w);
    CHECK(w.empty() && e.listFont == "DejaVu Sans Mono" && e.listFontSize == 14 && e.listFontBold && !e.listFontItalic);
    e = Config::parse(e.str(), w);
    CHECK(w.empty() && e.listFontSize == 14 && (e.colors[int(State::Pinging)] == Color{0x11, 0x22, 0x33}));
    e = Config(); CHECK((e.colors[int(State::Pinging)] == Color{0, 255, 255}) && std::string(stateName(State::Pinging)) == "Pinging...");
    CHECK(e.zoomFont(1, 10) && e.listFontSize == 11 && e.zoomFont(-2, 10) && e.listFontSize == 9);
    CHECK(e.zoomFont(100, 10) && e.listFontSize == 32 && !e.zoomFont(1, 10) && e.zoomFont(-100, 10) && e.listFontSize == 6 && !e.zoomFont(-1, 10));
    CHECK(e.zoomFont(0, 10) && e.listFontSize == 0 && !e.zoomFont(0, 10));
}

/**
 * @brief Tests adding, moving, renaming and removing hosts and groups.
 */
static void editing() {
    Config c = Config::firstRun();
    Host h; h.address = "a"; h.name = "A"; h.group = "phones"; int a = c.addHost(h);
    h.name = "B"; int b = c.addHost(h);
    h.name = "T"; h.group = "TV Boxes"; int t = c.addHost(h);
    CHECK(c.hosts[0].id == t && c.hosts[1].id == a && c.hosts[1].group == "Phones");
    CHECK(c.moveHost(b, -1) && c.hosts[1].id == b && !c.moveHost(b, -1) && !c.moveHost(t, -1) && !c.moveHost(a, 1));
    CHECK(c.moveGroup("Phones", -1) && c.hosts[0].id == b);
    c.renameGroup(c.groups[0].name, "Mobiles"); CHECK(c.findHost(a)->group == "Mobiles");
    c.removeGroup(c.groups[0].name); CHECK(c.findHost(a)->group.empty() && c.hosts.size() == 3 && c.hosts[0].id == t);
    c.removeHost(t); CHECK(c.hosts.size() == 2);
    c.collapseAll(true); CHECK(c.ungroupedCollapsed && !c.groups.empty() && c.groups[0].collapsed && c.groups.back().collapsed && c.isCollapsed(""));
    std::vector<std::string> w; CHECK(Config::parse(c.str(), w).ungroupedCollapsed && w.empty());
    c.setCollapsed("", false); CHECK(!c.isCollapsed("") && c.isCollapsed(c.groups[0].name));
    c.collapseAll(false); CHECK(!c.ungroupedCollapsed && !c.groups[0].collapsed);
}

/**
 * @brief Tests intervals, pausing and the retry after a missed ping, using a fake ping function.
 */
static void monitor() {
    std::mutex m; std::map<std::string, int> n; std::map<std::string, State> reply;
    auto fn = [&](const std::string& a, int) {
        PingResult r; std::lock_guard<std::mutex> l(m); ++n[a]; r.state = reply.count(a) ? reply[a] : State::Online; r.ms = 3; return r; };
    auto count = [&](const char* a) { std::lock_guard<std::mutex> l(m); return n[a]; };
    auto setR = [&](const char* a, State s) { std::lock_guard<std::mutex> l(m); reply[a] = s; };
    {
        Monitor mon(fn);
        Config c;
        Group g; g.name = "G"; c.groups.push_back(g);
        Host h; h.address = h.name = "fast"; h.interval = 1; int fast = c.addHost(h);
        h.address = "slow"; h.interval = 3; h.group = "G"; int slow = c.addHost(h);
        h.address = "off"; h.enabled = false; h.group = ""; int off = c.addHost(h);
        mon.update(c, false);
        nap(3500);
        CHECK(count("fast") == 4); CHECK(count("slow") == 2); CHECK(count("off") == 0);
        auto s = mon.snapshot();
        CHECK(s[fast].state == State::Online && s[slow].state == State::Online && s[off].state == State::Paused);
        // group pause
        c.findGroup("G")->enabled = false; mon.update(c, false);
        CHECK(mon.snapshot()[slow].state == State::Paused && mon.snapshot()[fast].state == State::Online);
        int before = count("slow"); mon.pingNow(); nap(200); CHECK(count("slow") == before);
        c.findGroup("G")->enabled = true; mon.update(c, false); nap(200);
        CHECK(count("slow") == before + 1 && mon.snapshot()[slow].state == State::Online);
        // one miss is retried quickly, two make it offline
        setR("slow", State::Offline); mon.pingNow(slow); nap(300);
        CHECK(mon.snapshot()[slow].state == State::Online);
        nap(1100); CHECK(mon.snapshot()[slow].state == State::Offline);
        mon.update(c, true); CHECK(mon.snapshot()[fast].state == State::Paused);
        CHECK(!mon.snapshot()[fast].pinging);
        mon.update(c, false); nap(100); CHECK(mon.snapshot()[slow].pinging);          // instant reply, still shown
        nap(kPingingMs); mon.version(); CHECK(!mon.snapshot()[slow].pinging);
        mon.update(c, true);
        before = count("fast"); nap(1200); CHECK(count("fast") == before);
        nap(50);
    }
    nap(100);
}

/**
 * @brief Tests editing and removing hosts while pings are in flight, and that shutting down does
 *     not wait for them.
 */
static void slowPingEdits() {   // edit/remove hosts while pings are in flight; exit does not wait
    auto started = std::chrono::steady_clock::now();
    auto running = std::make_shared<std::atomic<int>>(0);
    {
        Monitor mon([running](const std::string&, int) { ++*running; nap(700); PingResult r; r.state = State::Online; return r; });
        Config c; Host h; h.address = "x"; h.interval = 5;
        for (int i = 0; i < 100; ++i) c.addHost(h);
        mon.update(c, false); nap(900);
        c.hosts[0].address = "y"; c.hosts.erase(c.hosts.begin() + 1, c.hosts.begin() + 50);
        mon.update(c, false); CHECK(mon.snapshot().size() == 51 && mon.snapshot()[c.hosts[0].id].state == State::Waiting);
    }
    CHECK(std::chrono::steady_clock::now() - started < std::chrono::milliseconds(1400));
    nap(900);
}

/**
 * @brief Tests saving, reloading after an outside edit, and backing up a file that has errors.
 */
static void files() {
    fs::path dir = fs::temp_directory_path() / "pm_test"; fs::remove_all(dir);
    fs::path f = dir / "sub" / "PingMonster.ini";
    std::vector<std::string> w;
    {
        App a; CHECK(a.open(f).empty() && fs::exists(f) && a.cfg.groups.size() == 3);
        Config c = a.cfg; Host h; h.name = "T\xC3\xA9l\xC3\xA9"; h.address = "127.0.0.1"; h.group = "Phones"; h.pinned = true; c.addHost(h);
        CHECK(a.commit(c).empty() && !a.changedOnDisk());
        std::vector<FoundHost> hosts(3); hosts[0].ip = 0x7F000001; hosts[1].ip = 0x0A000001; hosts[2].ip = 0x0A000002;
        CHECK(a.newFirst(hosts) == 2 && hosts[0].ip == 0x0A000001 && hosts[2].ip == 0x7F000001);
        int id = a.cfg.hosts[0].id;
        spit(f, slurp(f) + "\n[Host 2]\nname = B\naddress = 127.0.0.2\n");     // edit by hand while running
        CHECK(a.changedOnDisk() && !a.pollReload(w) && a.pollReload(w) && a.cfg.hosts.size() == 2 && a.cfg.hosts[0].id == id);
        View v = a.view(true); CHECK(v.tiles.size() == 1 && v.rows.size() == 3 && v.rows[1].group.empty());
        a.cfg.collapseAll(true); CHECK(a.view(true).rows.size() == 2 && a.view(false).rows.size() == 3 && a.view(true).rows[1].collapsed);
        a.cfg.collapseAll(false);
        spit(f, slurp(f) + "; late edit\n");
        std::string t = slurp(f); a.cfg.winW = 1234; CHECK(a.saveOnExit().empty() && slurp(f) == t);
    }
    { App a; CHECK(a.open(f).empty() && a.cfg.hosts.size() == 2 && a.cfg.hosts[0].name == "T\xC3\xA9l\xC3\xA9"); }
    spit(f, "[General]\ntimeout_ms = x\n");
    { App a; CHECK(a.open(f).size() == 2 && fs::exists(f.string() + ".bak")); }
    fs::remove_all(dir);
}

/**
 * @brief Tests the command line, and opening and saving other settings files.
 */
static void otherFiles() {
    CommandLine c = parseCommandLine({});
    CHECK(c.valid && !c.help && c.file.empty());
    c = parseCommandLine({"lab.ini"}); CHECK(c.valid && c.file == fs::absolute("lab.ini"));
    c = parseCommandLine({"--config", "lab.ini"}); CHECK(c.valid && c.file == fs::absolute("lab.ini"));
    CHECK(parseCommandLine({"--help"}).help);
    CHECK(!parseCommandLine({"--config"}).valid && !parseCommandLine({"--nope"}).valid);
    CHECK(!parseCommandLine({"a.ini", "b.ini"}).valid && !parseCommandLine({""}).valid);

    fs::path dir = fs::temp_directory_path() / "pm_test2"; fs::remove_all(dir); fs::create_directories(dir / "folder.ini");
    spit(dir / "b.ini", "[Host 1]\naddress = 127.0.0.2\n");
    spit(dir / "other.ini", "[boot]\nx = 1\n");
    spit(dir / "notes.txt", "Dear diary\n");
    spit(dir / "empty.ini", "");
    std::vector<std::string> w;
    App a; CHECK(a.open(dir / "a.ini").empty() && a.title() == "a.ini - PingMonster");
    for (const char* bad : {"other.ini", "notes.txt", "folder.ini", "missing.ini"})
        CHECK(!a.openOther(dir / bad, w).empty() && a.file() == dir / "a.ini" && a.cfg.groups.size() == 3);
    CHECK(a.openOther(dir / "b.ini", w).empty() && w.empty() && a.cfg.hosts.size() == 1 && a.cfg.groups.empty());
    a.cfg.timeoutMs = 1234;
    CHECK(a.saveAs(dir / "c.ini").empty() && a.file() == dir / "c.ini" && slurp(dir / "c.ini").find("1234") != std::string::npos);
    CHECK(slurp(dir / "b.ini").find("1234") == std::string::npos);
    CHECK(!a.saveAs(dir / "folder.ini").empty() && a.file() == dir / "c.ini" && a.save().empty());
    CHECK(a.openOther(dir / "empty.ini", w).empty() && a.cfg.hosts.empty());
    { App b; CHECK(b.open(dir / "other.ini").size() == 1 && !b.save().empty() && slurp(dir / "other.ini") == "[boot]\nx = 1\n"); }
    { App b; CHECK(b.open(dir / "folder.ini").size() == 1); }
    fs::remove_all(dir);
}

/**
 * @brief Tests tile layout and hit testing.
 */
static void tiles() {
    TileLayout t = layoutTiles(10, 760, 400); CHECK(!t.compact && t.cols == 4 && t.height == 6 + 3 * 56);
    t = layoutTiles(40, 760, 300); CHECK(t.compact);
    t = layoutTiles(3, 50, 300); CHECK(t.cols == 1);
    t = layoutTiles(4, 1600, 900, 1, 2); CHECK(!t.compact && t.scale == 2 && t.tileH == 100);
    t = layoutTiles(40, 760, 400, 1, 3); CHECK(t.compact && t.scale < 3 && t.height <= 400);         // shrinks to fit
    CHECK(layoutTiles(40, 760, 0, 1, 3).height == layoutTiles(40, 760, 0).height && layoutTiles(4, 760, 0, 1, 0.6).scale == 0.6);
    t = layoutTiles(5, 760, 400); int x, y; t.rect(4, x, y); CHECK(t.hit(x + 2, y + 2, 5) == 4 && t.hit(0, 0, 5) == -1 && t.hit(x + t.tileW + 9, y + 2, 5) == -1);
}

/**
 * @brief Tests reading subnets, scanning with a fake ping function, stopping, and adding the results.
 */
static void scanning() {
    Subnet n;
    CHECK(parseSubnet(" 192.168.1.77/24 ", n).empty() && ipText(n.first) == "192.168.1.1" && n.count == 254);
    CHECK(parseSubnet("10.1.2.3/255.255.255.0", n).empty() && ipText(n.first) == "10.1.2.1" && n.count == 254);
    CHECK(parseSubnet("172.16.5.1/16", n).empty() && ipText(n.first) == "172.16.0.1" && n.count == 65534);
    CHECK(parseSubnet("10.0.0.5/30", n).empty() && ipText(n.first) == "10.0.0.5" && n.count == 2);
    CHECK(parseSubnet("10.0.0.5/31", n).empty() && ipText(n.first) == "10.0.0.4" && n.count == 2);
    CHECK(parseSubnet("255.255.255.255/32", n).empty() && ipText(n.first) == "255.255.255.255" && n.count == 1);
    for (const char* bad : {"", "192.168.1.0", "192.168.1.0/", "192.168.1.0/33", "192.168.1.0/8", "192.168.1.0/x", "192.168.1/24",
                            "10.0.0.0/255.0.255.0", "10.0.0.0/0.0.0.0", "10.0.0.0/-1", "tv/24", "10.0.0.0/24/2"}) CHECK(!parseSubnet(bad, n).empty());

    std::mutex m; std::map<std::string, int> count;
    Scanner sc([&](const std::string& a, int) {
        PingResult r; std::lock_guard<std::mutex> l(m); const int c = ++count[a];
        const bool sleepy = a == "10.0.0.200" && c == 2;           // answers the second ping only
        r.state = a == "10.0.0.9" || a == "10.0.0.20" || a == "10.0.0.254" || sleepy ? State::Online : State::Offline;
        r.ms = 2; return r;
    }, [](const std::string& a) { return a == "10.0.0.20" ? std::string("printer.lan") : std::string(); },
       [](const std::string&, int, bool, int) { return std::string(); });
    CHECK(!sc.progress().running);
    parseSubnet("10.0.0.0/24", n); sc.start(n, true);
    for (int i = 0; i < 200 && sc.progress().running; ++i) nap(10);
    ScanProgress p = sc.progress();
    CHECK(!p.running && p.done == 254 && p.total == 254 && p.found.size() == 4 && p.error.empty());
    CHECK(ipText(p.found[0].ip) == "10.0.0.9" && p.found[1].name == "printer.lan" && ipText(p.found[2].ip) == "10.0.0.200");
    CHECK(count.size() == 254 && count["10.0.0.1"] == 2 && count["10.0.0.9"] == 1);

    Config c; Host h; h.address = h.name = "10.0.0.9"; h.group = "TV Boxes"; c.addHost(h); c.defaultInterval = 45;
    CHECK(addScanned(c, p.found) == 3 && c.hosts.size() == 4 && c.findHost(c.hosts[0].id)->group == "TV Boxes");
    CHECK(c.groups.back().name == "Scanned" && c.hosts[1].name == "printer.lan" && c.hosts[1].address == "10.0.0.20" && c.hosts[1].interval == 45);
    CHECK(c.hosts[2].name == "10.0.0.200" && addScanned(c, p.found) == 0 && c.hosts.size() == 4);

    auto started = std::chrono::steady_clock::now();
    {
        Scanner slow([](const std::string&, int) { nap(400); PingResult r; r.state = State::Error; r.detail = "no permission"; return r; },
                     [](const std::string&) { return std::string(); });
        parseSubnet("10.0.0.0/16", n); slow.start(n, true); nap(1000);
        CHECK(slow.progress().running && slow.progress().error == "no permission");
        slow.stop(); CHECK(!slow.progress().running);
        slow.start(n, true); CHECK(slow.progress().done == 0 && slow.progress().running);       // scan again
    }
    CHECK(std::chrono::steady_clock::now() - started < std::chrono::milliseconds(1300));
    nap(900);
    for (auto& s : localSubnets()) { std::printf("local subnet %s\n", s.c_str()); CHECK(parseSubnet(s, n).empty()); }
}

/**
 * @brief Tests hosts that ignore pings: the fallback in the monitor and the scan, and real TCP checks.
 */
static void noPing() {
    std::atomic<bool> answers{true};
    auto silent = [](const std::string& a, int) { PingResult r; r.state = State::Offline; r.ip = a; return r; };
    {
        Monitor mon(silent, [&](const std::string& ip, int, bool arp, int port) {
            if (!answers) return std::string();
            return arp && ip == "10.0.0.1" ? std::string("ARP") : port ? "TCP " + std::to_string(port) : std::string();
        });
        Config c; Host h; h.interval = 300; h.address = "10.0.0.1"; const int a = c.addHost(h);
        h.address = "10.0.0.2"; h.tcpPort = 443; const int t = c.addHost(h);
        h.address = "10.0.0.3"; h.tcpPort = 0; const int off = c.addHost(h);
        mon.update(c, false); nap(1500);
        auto s = mon.snapshot();
        CHECK(s[a].state == State::OnlineNoPing && s[a].via == "ARP" && s[a].lastSeen && s[a].ms < 0);
        CHECK(s[t].state == State::OnlineNoPing && s[t].via == "TCP 443" && s[off].state == State::Offline && !s[off].lastSeen);
        answers = false; mon.pingNow(); nap(1500);
        CHECK(mon.snapshot()[a].state == State::Offline && mon.snapshot()[a].via.empty());
        answers = true; c.arpCheck = false; mon.update(c, false); mon.pingNow(); nap(300);
        CHECK(mon.snapshot()[a].state == State::Offline && mon.snapshot()[t].state == State::OnlineNoPing);
        std::vector<std::string> w; Config d = Config::parse(c.str(), w);
        CHECK(w.empty() && !d.arpCheck && d.hosts[1].tcpPort == 443);
    }
    for (bool arp : {true, false}) {
        Scanner sc(silent, [](const std::string&) { return std::string(); },
                   [](const std::string& ip, int, bool, int) { return ip == "10.0.0.7" ? std::string("ARP") : std::string(); });
        Subnet n; parseSubnet("10.0.0.0/28", n); sc.start(n, arp);
        for (int i = 0; i < 200 && sc.progress().running; ++i) nap(10);
        const ScanProgress p = sc.progress();
        CHECK(p.done == 14 && p.found.size() == (arp ? 1u : 0u));
        if (arp) CHECK(p.found[0].via == "ARP" && scanNote(p.found[0], true) == "New, no ping");
    }
    pingInit();
    CHECK(answersTcp("127.0.0.1", 1, 1000));                   // refused, which counts
    CHECK(!answersArp("127.0.0.1") && !answersArp("203.0.113.9"));
}

/**
 * @brief Tests real pings.
 *
 * Needs a network for the last check.
 */
static void realPing() {
    pingInit();
    PingResult r = pingAddress("127.0.0.1", 1000); CHECK(r.state == State::Online && r.ip == "127.0.0.1");
    r = pingAddress("localhost", 1000); CHECK(r.state == State::Online);
    r = pingAddress("no-such-host.invalid", 1000); CHECK(r.state == State::Unresolved);
    r = pingAddress("203.0.113.9", 400); std::printf("203.0.113.9 -> %s %s\n", stateName(r.state), r.detail.c_str()); CHECK(r.state == State::Offline || r.state == State::Unreachable);
}

/**
 * @brief Counts how often a text occurs.
 *
 * @param[in] all Text to search.
 * @param[in] what Text to find.
 * @return Number of occurrences.
 */
static int times(const std::string& all, const std::string& what) {
    int n = 0;
    for (size_t at = all.find(what); at != std::string::npos; at = all.find(what, at + 1)) ++n;
    return n;
}

/**
 * @brief Tests the log file: format, size limit, protection of other files, and use by several threads.
 */
static void logFile() {
    const fs::path dir = fs::temp_directory_path() / "pm_log", f = dir / "sub" / fs::u8path("T\xC3\xA9st.log");
    fs::remove_all(dir); fs::create_directories(dir);
    CHECK(Log::oldName(dir / "a.b.log", 2) == dir / "a.b.2.log" && Log::oldName("plain", 1) == "plain.1");
    {
        Log log(f);
        log.write({{LogEvent::State, "too early"}}); CHECK(!fs::exists(f));
        CHECK(log.open("begin").empty() && log.problem().empty());
        log.write({{LogEvent::State, "a\nb\x1b"}, {LogEvent::Ping, "c"}, {LogEvent::Error, "d"}});
        log.close("end"); log.close("end"); log.write({{LogEvent::State, "too late"}});
    }
    std::string s = slurp(f);
    CHECK(times(s, "\n") == 5 && times(s, "  START  begin") == 1 && times(s, "  STATE  a b \n") + times(s, "  STATE  a b \r\n") == 1 && times(s, "  PING   c") == 1);
    CHECK(times(s, "  ERROR  d") == 1 && times(s, "  STOP   end") == 1 && times(s, "too") == 0 && s[4] == '-' && s[13] == ':');
    { Log log(f); CHECK(log.open("again").empty()); }
    CHECK(times(slurp(f), "START") == 2);                      // added to, not replaced

    // files that are not logs are left alone
    for (const char* other : {"[General]\nlog = yes\n", "x", "2026-12-31 10:00:00 my diary, which is not a log", "2026-12-31 10:00:00  LUNCH  with Ann"}) {
        spit(dir / "other.txt", other);
        Log log(dir / "other.txt"); CHECK(!log.open("x").empty() && !log.problem().empty());
        log.write({{LogEvent::State, "x"}}); log.close("x"); CHECK(slurp(dir / "other.txt") == other);
    }
    spit(dir / "empty.log", ""); { Log log(dir / "empty.log"); CHECK(log.open("x").empty()); }
    { Log log(dir); CHECK(!log.open("x").empty()); }           // a folder

    // a full file is renamed and the oldest is deleted
    const fs::path r = dir / "r.log";
    {
        Log log(r, 1000); log.open("x");
        for (int i = 0; i < 200; ++i) log.write({{LogEvent::State, "line " + std::to_string(i) + "."}});
    }
    CHECK(fs::file_size(r) <= 1000 && times(slurp(r), "line 199.") == 1);
    for (int n = 1; n <= kOldLogs; ++n) CHECK(fs::exists(Log::oldName(r, n)) && fs::file_size(Log::oldName(r, n)) <= 1000);
    CHECK(!fs::exists(Log::oldName(r, kOldLogs + 1)));
    { Log log(r, 1000); CHECK(log.open("still a log").empty()); }

    // several threads and two logs on one file: no line is lost or broken
    const fs::path t = dir / "t.log";
    {
        Log a(t), b(t); a.open("x"); b.open("x");
        std::vector<std::thread> all;
        for (int k = 0; k < 4; ++k) all.emplace_back([&, k] { for (int i = 0; i < 100; ++i) (k % 2 ? a : b).write({{LogEvent::Ping, "<0123456789>"}}); });
        for (auto& x : all) x.join();
    }
    s = slurp(t); CHECK(times(s, "  PING   <0123456789>") == 400 && times(s, "\n") == 402);

    // it recovers when the folder comes back
    {
        const fs::path gone = dir / "gone"; Log log(gone / "g.log"); CHECK(log.open("x").empty());
        fs::remove_all(gone); log.write({{LogEvent::State, "lost"}}); CHECK(!log.problem().empty());
        fs::create_directories(gone); log.write({{LogEvent::State, "back"}}); CHECK(log.problem().empty() && times(slurp(gone / "g.log"), "back") == 1);
    }
    fs::remove_all(dir);
}

/**
 * @brief Tests what the monitor logs: changes only, or every ping as well.
 */
static void logEvents() {
    const fs::path f = fs::temp_directory_path() / "pm_events.log";
    std::error_code ec; fs::remove(f, ec);
    std::atomic<int> reply{int(State::Online)};
    Monitor mon([&](const std::string& a, int) { PingResult r; r.state = State(reply.load()); r.ip = a == "tv.lan" ? "10.0.0.7" : a; r.ms = r.state == State::Online ? 3.6 : -1; return r; },
                [](const std::string& ip, int, bool, int) { return ip == "10.0.0.8" ? std::string("ARP") : std::string(); });
    Config c; Host h; h.interval = 300; h.name = "TV"; h.address = "tv.lan"; const int tv = c.addHost(h);
    h.name = "Phone"; h.address = "10.0.0.8"; c.addHost(h);
    mon.update(c, false); nap(200);                            // nothing is logged yet
    auto log = std::make_shared<Log>(f); log->open("x"); mon.logTo(log); mon.update(c, false);
    std::string s = slurp(f);
    CHECK(times(s, "TV (tv.lan, 10.0.0.7): Online, 4 ms") == 1 && times(s, "Phone (10.0.0.8): Online, 4 ms") == 1 && times(s, "(was") == 0);
    mon.pingNow(); nap(200); mon.update(c, false); CHECK(slurp(f) == s);      // no change, no line
    reply = int(State::Offline); mon.pingNow(); nap(300); CHECK(times(slurp(f), "Offline") == 0);       // one miss is not a change
    nap(1200); s = slurp(f);
    CHECK(times(s, "TV (tv.lan, 10.0.0.7): Offline (was Online)") == 1 && times(s, "Phone (10.0.0.8): Online (no ping), answered ARP (was Online)") == 1);
    c.findHost(tv)->enabled = false; mon.update(c, false); CHECK(times(slurp(f), "Paused - This host is paused (was Offline)") == 1);
    reply = int(State::Online); c.findHost(tv)->enabled = true; mon.update(c, false); nap(200);
    CHECK(times(slurp(f), "Online, 4 ms (was Paused)") == 1 && times(slurp(f), "PING") == 0);
    c.logPings = true; mon.update(c, false); mon.pingNow(tv); nap(200); mon.pingNow(tv); nap(200);
    CHECK(times(slurp(f), "  PING   TV (tv.lan, 10.0.0.7): Online, 4 ms") == 2);
    log->close("x"); s = slurp(f); mon.pingNow(); nap(200); CHECK(slurp(f) == s);
    mon.logTo(nullptr); mon.pingNow(); nap(100); CHECK(slurp(f) == s);
    fs::remove(f, ec);
}

/**
 * @brief Tests how App starts, moves and ends the log.
 */
static void logApp() {
    const fs::path dir = fs::temp_directory_path() / "pm_applog";
    fs::remove_all(dir); fs::create_directories(dir);
    const fs::path ini = dir / "lab.ini";
    spit(ini, "[General]\nlog = yes\n");
    { App a; a.pauseAll = true; CHECK(a.open(ini).empty() && a.cfg.log); CHECK(!fs::exists(dir / "lab.log")); }      // list and check do not log
    {
        App a; a.keepsLog = true; a.pauseAll = true; CHECK(a.open(ini).empty() && a.logProblem().empty());
        CHECK(a.logPath("") == dir / "lab.log" && a.logPath("x/y.log") == dir / "x" / "y.log" && a.logPath("../z.log") == dir.parent_path() / "z.log");
        CHECK(a.logPath((dir / "abs.log").u8string()) == dir / "abs.log" && a.logPath("\xFF").has_filename());
        CHECK(times(slurp(dir / "lab.log"), "settings file " + ini.u8string()) == 1);
        Config c = a.cfg; c.logFile = "other.log"; CHECK(a.commit(c).empty());
        CHECK(times(slurp(dir / "lab.log"), "The log continues in") == 1 && times(slurp(dir / "other.log"), "START") == 1);
        c.logFile = "lab.ini"; const std::string err = a.commit(c);                     // must not damage the settings
        CHECK(err.find("is not a PingMonster log") != std::string::npos && Config::recognizes(slurp(ini)) && times(slurp(ini), "START") == 0);
        CHECK(a.view(false).summary.find("Cannot write the log") != std::string::npos);
        c.logFile = ""; CHECK(a.commit(c).empty() && a.view(false).summary.find("log") == std::string::npos);
        CHECK(a.saveAs(dir / "b.ini").empty() && times(slurp(dir / "b.log"), "START") == 1);
        CHECK(!a.saveAs(dir / "b.log" / "x.ini").empty() && !a.saveAs(dir / "b.log" / "x.ini").empty());
        CHECK(times(slurp(dir / "b.log"), "  ERROR  Cannot save") == 1);                 // repeated errors are logged once
        c.log = false; CHECK(a.commit(c).empty() && times(slurp(dir / "b.log"), "Logging was turned off") == 1);
        c.log = true; a.commit(c);
    }
    CHECK(times(slurp(dir / "b.log"), "PingMonster was closed") == 1 && times(slurp(dir / "b.log"), "STOP") == 2);
    std::vector<std::string> w; Config d; d.log = d.logPings = true; d.logFile = "a b.log"; d = Config::parse(d.str(), w);
    CHECK(w.empty() && d.log && d.logPings && d.logFile == "a b.log" && !Config().log);
    fs::remove_all(dir);
}

/**
 * @brief Runs all tests.
 *
 * @return 0 if every check passed, otherwise 1.
 */
int main() {
    addresses(); ini(); editing(); tiles(); files(); otherFiles(); monitor(); slowPingEdits(); scanning(); noPing(); logFile(); logEvents(); logApp(); realPing();
    std::printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
