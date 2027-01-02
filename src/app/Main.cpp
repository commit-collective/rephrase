// The app: start the unit's hardware, then one loop per display frame (60 Hz).
//
//   1. the settings (command line, <PREFIX>_<KEY> variables, <data>/<name>.conf) and the platform (hal::createPlatform:
//      the SP-16's i.MX6 board)
//   2. the display, with the start screen on it while the engine starts on the codecs (LINE IN kept and measured, the
//      takes out), the panel and the strip. Then MIDI and Pro DJ Link
//   3. every frame: control and strip events → the home screen, its model → the screen's DrawList → the renderer
//      (GLES2, or the software fallback), the lamps
//   4. quit on SHIFT + BACK or SIGTERM / SIGINT (the boot menu stops apps that way): exit code 0
//      brings the boot menu back. POWER: the boot menu's standby handoff (exit code 76: the menu switches the unit off)
#include "app/Faults.h"
#include "app/FileWriter.h"
#include "app/Gui.h"
#include "app/Home.h"
#include "app/LibraryPage.h"
#include "app/MidiSync.h"
#include "app/Navigator.h"
#include "app/PanelInput.h"
#include "app/ProjectPage.h"
#include "app/SessionFile.h"
#include "app/Settings.h"
#include "app/SettingsList.h"
#include "app/SettingsPage.h"
#include "app/SnapshotsPage.h"
#include "app/StandbyHandoff.h"
#include "app/StickRelease.h"
#include "app/StripInput.h"
#include "app/SystemMeter.h"
#include "app/TrackReader.h"
#include "base/Log.h"
#include "base/os/File.h"
#include "base/os/Process.h"
#include "base/os/Signals.h"
#include "base/os/Time.h"
#include "base/threads/LogWriter.h"
#include "base/threads/Spawn.h"
#include "engine/Engine.h"
#include "gui/screens/home/HomeScreen.h"
#include "gui/screens/keyboard/KeyboardScreen.h"
#include "gui/screens/library/LibraryScreen.h"
#include "gui/screens/project/ProjectScreen.h"
#include "gui/screens/settings/SettingsScreen.h"
#include "gui/screens/snapshots/SnapshotsScreen.h"
#include "gui/screens/start/StartScreen.h"
#include "gui/theme/Theme.h"
#include "hal/Platform.h"
#include "link/Link.h"
#include "midi/MidiMap.h"
#include "midi/Ports.h"
#include "surface/LampRules.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace app
{
namespace
{
constexpr std::size_t kLargestMidiMap = 64u << 10; // bytes
constexpr auto kFrameNs = static_cast<std::int64_t>(1e9 / 60.0);

double nowMs() noexcept
{
    return static_cast<double>(base::os::monotonicNs()) / 1e6;
}

base::LogLevel levelFrom(const std::string& name)
{
    if (name == "debug")
        return base::LogLevel::Debug;
    if (name == "warn")
        return base::LogLevel::Warn;
    if (name == "error")
        return base::LogLevel::Error;
    return base::LogLevel::Info;
}

std::string upper(std::string_view s)
{
    std::string out(s);
    for (char& c : out)
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
    return out;
}

void logLines(const std::vector<std::string>& lines)
{
    for (const auto& l : lines)
        APP_LOG_INFO("midi", "%s", l.c_str());
}

// The display surface: GLES2 unless render=soft, the software renderer when GLES2 cannot start.
std::unique_ptr<hal::RenderSurface> openSurface(hal::Display& display, Gui& gui, bool soft)
{
    APP_LOG_INFO("display", "opening the screen (%s)", soft ? "software renderer" : "GLES2");
    if (! soft)
    {
        auto s = display.createSurface(hal::RenderBackend::Gles2);
        std::string error;
        if (s && gui.open(*s.value(), error))
            return std::move(s.value());
        APP_LOG_WARN("display", "GLES2: %s — using the software renderer",
                     s ? error.c_str() : (s.error().message + " (" + s.error().detail + ")").c_str());
    }
    auto s = display.createSurface(hal::RenderBackend::Soft);
    if (! s)
    {
        APP_LOG_ERROR("display", "no surface: %s (%s)", s.error().message.c_str(), s.error().detail.c_str());
        return nullptr;
    }
    std::string error;
    if (! gui.open(*s.value(), error))
    {
        APP_LOG_ERROR("display", "software renderer: %s", error.c_str());
        return nullptr;
    }
    return std::move(s.value());
}

// The codecs, with the engine on them. None when they are off or cannot be had: Rephrase then runs without sound.
std::unique_ptr<hal::AudioDevice> startAudio(hal::Platform& platform, const hal::PlatformSettings& settings,
                                             engine::Engine& engine)
{
    std::unique_ptr<hal::AudioDevice> audio;
    if (get(settings, "audio", "1") != "1")
        return audio;
    hal::AudioRequest request;
    request.id = "default";
    request.rate = 44100.0;
    request.periodFrames = std::atoi(settingOf(settings, "audio_period").c_str());
    request.periods = std::atoi(settingOf(settings, "audio_periods").c_str());
    // Every stream of the codec group by default (−1), as freesp16 opens them: MAIN, OUT 3-8, PHONES and the
    // analog filter's send. LINE IN and the filter's return. The engine plays the takes on MAIN and PHONES and
    // silence elsewhere. audio_outputs=10 / audio_inputs=0 open fewer.
    request.inputChannels = static_cast<int>(getNumber(settings, "audio_inputs", -1));
    request.outputChannels = static_cast<int>(getNumber(settings, "audio_outputs", -1));
    auto opened = platform.audio().open(request);
    if (opened)
    {
        const auto inputs = opened.value()->inputs();
        int left = -1, right = -1;
        for (std::size_t i = 0; i < inputs.size(); ++i)
        {
            if (inputs[i].name == "LINE IN L")
                left = static_cast<int>(i);
            else if (inputs[i].name == "LINE IN R")
                right = static_cast<int>(i);
        }
        engine.setLineIn(left, right);
        const auto outputs = opened.value()->outputs();
        std::array<int, 4> out{-1, -1, -1, -1};
        static constexpr const char* kOut[] = {"MAIN L", "MAIN R", "PHONES L", "PHONES R"};
        for (std::size_t i = 0; i < outputs.size(); ++i)
            for (std::size_t k = 0; k < out.size(); ++k)
                if (outputs[i].name == kOut[k])
                    out[k] = static_cast<int>(i);
        engine.setOutputs(out[0], out[1], out[2], out[3]);
        // A take plays ahead by the round trip, so what leaves the unit is in time with the deck.
        const auto st = opened.value()->stats();
        engine.setLatency(static_cast<int>(st.inputLatencyFrames),
                          static_cast<int>(st.inputLatencyFrames + st.outputLatencyFrames));
        APP_LOG_INFO("audio", "AUDIO latency in %lld frames, out %lld frames",
                     static_cast<long long>(st.inputLatencyFrames), static_cast<long long>(st.outputLatencyFrames));
    }
    if (! opened)
        APP_LOG_WARN("audio", "AUDIO unavailable: %s (%s)", opened.error().message.c_str(),
                     opened.error().detail.c_str());
    else if (auto r = opened.value()->start(engine); ! r)
        APP_LOG_WARN("audio", "AUDIO start failed: %s (%s)", r.error().message.c_str(), r.error().detail.c_str());
    else
    {
        audio = std::move(opened.value());
        const auto& f = audio->format();
        APP_LOG_INFO("audio", "AUDIO ok %s: %.0f Hz, %d frames x %d, out %d, in %d", audio->info().name.c_str(), f.rate,
                     f.periodFrames, f.periods, f.outputChannels, f.inputChannels);
        APP_LOG_INFO("audio", "AUDIO streams: %s", audio->describe().c_str());
        // The analog filter board sits in MAIN's path: put it in THRU with the limiter on, as freesp16 does. Left
        // alone, its select line can be in "filter in the loop" (the line is active low), and MAIN then plays
        // only what returns through FILTER SEND, which the app leaves silent.
        if (auto* loop = audio->analogLoop())
        {
            loop->setLimiter(true);
            loop->setRouting(false);
            APP_LOG_INFO("audio", "analog filter board: THRU, limiter on");
        }
    }
    return audio;
}

void startControls(hal::Platform& platform)
{
    if (auto* panel = platform.panel())
    {
        const auto r = panel->start(nullptr); // the pads reach the takes through the frame loop
        APP_LOG_INFO("input", "INPUT panel %s%s", r ? "ok" : "FAILED ", r ? "" : r.error().message.c_str());
    }
    if (auto* strip = platform.strip())
    {
        const auto r = strip->start();
        APP_LOG_INFO("input", "INPUT strip %s%s", r ? "ok" : "FAILED ", r ? "" : r.error().message.c_str());
    }
}

// Runs `work` beside the start screen, which moves until it is done. The screen never makes the start longer.
void startBehindScreen(const base::threads::ThreadMap& map, Gui& gui, const std::function<void()>& work)
{
    std::atomic<bool> done{false};
    auto worker = base::threads::spawn(
        map, base::threads::Role::Files,
        [&]
        {
            work();
            done.store(true, std::memory_order_release);
        },
        "start");
    if (! worker)
    {
        work();
        return;
    }
    const std::int64_t from = base::os::monotonicNs();
    std::int64_t next = from;
    while (! done.load(std::memory_order_acquire))
    {
        const std::int64_t now = base::os::monotonicNs();
        gui.frame(
            [&](gui::DrawList& dl)
            { gui::start::build(dl, gui::theme::palette(), gui.measure(), static_cast<double>(now - from) / 1e6); });
        next = std::max(next + kFrameNs, now);
        base::os::sleepUntilNs(next);
    }
    worker.value().join();
}

int run(hal::PlatformSettings settings)
{
    if (settings.contains("help"))
    {
        std::fputs(usage().c_str(), stdout);
        return 0;
    }
    // <PREFIX>_<KEY> variables (the boot menu's prefix for the app's id when it started us), under the command line.
    const auto appId = base::os::environment("BOOTMENU_APP_ID");
    const auto prefix = environmentPrefix(appId && ! appId->empty() ? *appId : APP_NAME);
    mergeEnvironment(base::os::environmentWithPrefix(prefix), prefix, settings);

    // Before any thread exists: termination signals become a pollable handle for the frame loop.
    base::os::TerminationRequests termination;
    auto& log = base::Log::instance();
    log.setLevel(levelFrom(get(settings, "log_level", "info")));
    static const char* crashContext = "start-up";
    base::os::installCrashReporter(2, &crashContext);
    const double start = nowMs();

    // 1. The platform, then its data folder's settings file (under the command line and the environment).
    auto created = hal::createPlatform(settings);
    if (! created)
    {
        APP_LOG_ERROR("app", "%s (%s)", created.error().message.c_str(), created.error().detail.c_str());
        return 1;
    }
    auto& platform = *created.value();
    settings["unit"] = std::string(platform.board().id); // the unit's own fallbacks (app/SettingsList.h)
    const auto paths = platform.storage().paths();
    const std::string settingsFile = paths.data.empty() ? std::string{} : paths.data + "/" APP_NAME ".conf";
    if (! settingsFile.empty())
        if (auto r = mergeConfigFile(settingsFile, settings); ! r)
            APP_LOG_WARN("app", "settings file %s: %s", settingsFile.c_str(), r.error().message.c_str());
    const std::string logFile =
        settingOf(settings, "log_file") == "1" && ! paths.logs.empty() ? paths.logs + "/" APP_NAME ".log" : "";
    if (! logFile.empty())
        log.openFile(logFile);
    log.setLevel(levelFrom(get(settings, "log_level", "info")));
    APP_LOG_INFO("app", "START %s %s (%s) pid=%lld", APP_DISPLAY_NAME, APP_VERSION, APP_ID,
                 static_cast<long long>(base::os::processId()));
    APP_LOG_INFO("app", "PLATFORM %s", platform.describe().c_str());
    APP_LOG_INFO("app", "SETTINGS file=%s prefix=%s", settingsFile.c_str(), prefix.c_str());
    Faults faults;
    if (! paths.data.empty())
        if (auto text = base::os::readFile(paths.data + "/faults.conf", 4096); text)
            faults = parseFaults({reinterpret_cast<const char*>(text.value().data()), text.value().size()});
    if (faults.any())
        APP_LOG_WARN("app", "FAULTS on purpose: write_delay_ms=%d ui_stall_ms=%d ui_stall_every_ms=%d",
                     faults.writeDelayMs, faults.uiStallMs, faults.uiStallEveryMs);

    // System tuning (CPU governor, IRQ affinity, real-time limits), then every thread is spawned with the fitted map.
    auto& map = platform.threadMap();
    map = platform.tuning().threadMap();
    const auto tuning = platform.tuning().apply(map);
    const base::threads::LogWriter logWriter(map); // a slow stick holds up no thread that logs. Written out at the end
    for (std::string_view text = tuning.text; ! text.empty();)
    {
        const auto nl = text.find('\n');
        const auto line = text.substr(0, nl);
        APP_LOG_INFO("tuning", "%.*s", static_cast<int>(line.size()), line.data());
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
    }

    (void)base::threads::adopt(map, base::threads::Role::Ui, "app-main");

    // 2. The screen first, then the parts.
    Gui gui;
    std::unique_ptr<hal::RenderSurface> surface;
    if (auto* display = platform.display())
        surface = openSurface(*display, gui, get(settings, "render") == "soft");
    if (! surface)
    {
        APP_LOG_ERROR("app", "FATAL no display");
        return 2;
    }
    APP_LOG_INFO("display", "DISPLAY %s", gui.describe().c_str());

    engine::Engine engine;
    std::unique_ptr<hal::AudioDevice> audio;
    startBehindScreen(map, gui,
                      [&]
                      {
                          audio = startAudio(platform, settings, engine);
                          startControls(platform);
                      });

    std::optional<midi::Ports> midi;
    if (get(settings, "midi", "1") == "1")
    {
        midi.emplace(platform.midi(), map);
        std::vector<std::string> lines;
        midi->refresh(lines);
        logLines(lines);
    }
    // The MIDI mapping: <data>/midi-map.txt on the stick, or the file midi_map names. None: the actions send nothing.
    midi::MidiMap midiMap;
    std::vector<midi::MappedMessage> mapped;
    {
        std::string file = settingOf(settings, "midi_map");
        if (file == "off")
            file.clear();
        else if (file.find('/') == std::string::npos) // a name alone: in the data folder
            file = paths.data.empty() ? std::string{} : paths.data + "/" + file;
        std::error_code ec;
        if (file.empty() || ! std::filesystem::exists(file, ec))
            APP_LOG_INFO("midi", "MIDI map: none (%s)", file.empty() ? "no data folder" : file.c_str());
        else if (const auto bytes = base::os::readFile(file, kLargestMidiMap); ! bytes)
            APP_LOG_WARN("midi", "MIDI map not read: %s (%s)", bytes.error().message.c_str(),
                         bytes.error().detail.c_str());
        else
        {
            const std::string text(reinterpret_cast<const char*>(bytes.value().data()), bytes.value().size());
            std::vector<std::string> errors;
            midiMap.parse(text, errors);
            for (const auto& e : errors)
                APP_LOG_WARN("midi", "MIDI map %s, %s", file.c_str(), e.c_str());
            APP_LOG_INFO("midi", "MIDI map %s: %zu mappings", file.c_str(), midiMap.size());
        }
    }

    const std::string stick = base::os::environment("BOOTMENU_STICK").value_or("");
    // Pro DJ Link on its own thread: Rephrase follows the players and announces itself outside their numbers.
    std::unique_ptr<prolink::Link> link;
    if (get(settings, "link", "1") == "1")
    {
        prolink::LinkSettings ls;
        ls.interface = get(settings, "link_interface", ls.interface);
        ls.address = get(settings, "link_address");
        ls.broadcast = get(settings, "link_broadcast");
        ls.number = std::clamp(static_cast<int>(getNumber(settings, "link_number", ls.number)), 7, 15);
        ls.setup = get(settings, "link_setup", "1") == "1";
        ls.switchPort = platform.board().id == "djs1000";
        link = std::make_unique<prolink::Link>(ls);
        link->titles().benchAnalysis = get(settings, "bench_analysis");
        link->titles().stick = get(settings, "bench_stick", stick);
        if (auto r = link->start(map); ! r)
        {
            APP_LOG_WARN("link", "LINK unavailable: %s (%s)", r.error().message.c_str(), r.error().detail.c_str());
            link.reset();
        }
    }

    gui::home::HomeScreen screen;
    HomeSettings homeSettings;
    if (audio)
        homeSettings.sampleRate = audio->format().rate;
    homeSettings.lengthBeats = static_cast<int>(getNumber(settings, "take_length", homeSettings.lengthBeats));
    homeSettings.gridBeats = static_cast<int>(getNumber(settings, "take_grid", homeSettings.gridBeats));
    homeSettings.offsetMs = static_cast<int>(std::lround(getNumber(settings, "take_offset_ms", 0)));
    homeSettings.timelineBackBars = std::atoi(settingOf(settings, "timeline_back").c_str());
    // The layout and the input monitor: as last left, kept in the config folder, else from the settings
    const std::string layoutFile = paths.config.empty() ? std::string{} : paths.config + "/layout.conf";
    {
        hal::PlatformSettings kept;
        if (! layoutFile.empty())
            (void)mergeConfigFile(layoutFile, kept);
        homeSettings.inputMonitor = get(kept, "input_monitor", get(settings, "input_monitor", "0")) == "1";
        homeSettings.mainFx.read([&kept](const std::string& key) { return get(kept, key, ""); });
        homeSettings.lastSessions = app::keptSessions(get(kept, "last_session", ""));
        homeSettings.layout = app::layoutNamed(get(kept, "view", get(settings, "home_layout", "")));
    }
    homeSettings.takeName = settingOf(settings, "take_name");
    homeSettings.pitchRange = std::atoi(settingOf(settings, "pitch_range").c_str());
    homeSettings.waveStyle =
        static_cast<gui::home::WaveStyle>(app::settingChoice("waveform", settingOf(settings, "waveform")));
    homeSettings.showSelected = settingOf(settings, "selected_take") == "1";
    auto lampBrightness = static_cast<surface::LampBrightness>(
        app::settingChoice("pad_brightness", settingOf(settings, "pad_brightness")));
    homeSettings.halfDouble = settingOf(settings, "tempo_match") == "halfdouble";
    homeSettings.launchBeats = std::atoi(settingOf(settings, "launch_quantize").c_str());
    homeSettings.cueQuantize = settingOf(settings, "cue_quantize") == "1";
    homeSettings.warp = app::newTakeWarp(settingOf(settings, "warp"), settingOf(settings, "warp_marker"),
                                         settingOf(settings, "slice_gap"));
    homeSettings.stemsAhead = settingOf(settings, "stems_ahead") == "1";
    homeSettings.syncSource =
        static_cast<app::SyncSource>(app::settingChoice("sync_source", settingOf(settings, "sync_source")));
    homeSettings.timelineAheadBars = std::atoi(settingOf(settings, "timeline_ahead").c_str());
    homeSettings.arrangementsFolder = paths.data.empty() ? std::string{} : paths.data + "/" + kArrangementsFolder;
    homeSettings.sessionsFolder = paths.data.empty() ? std::string{} : paths.data + "/" + kSessionsFolder;
    FileWriter files(map, faults.writeDelayMs);
    auto stemService = StemService::parse(get(settings, "stems_host"), get(settings, "stems_token"));
    if (! stemService && ! get(settings, "stems_host").empty())
        APP_LOG_WARN("stems", "stems_host is not an address such as 192.168.1.20 or 192.168.1.20:4790");
    Home home(engine, link.get(), homeSettings, files, std::make_unique<StemSplitter>(map, std::move(stemService)),
              std::make_unique<TrackReader>(map));
    const auto sendAction = [&](const Home::Action& a)
    {
        mapped.clear();
        midiMap.fire(a.name, a.arg, mapped);
        for (const auto& m : mapped)
        {
            if (midi)
                midi->send({m.bytes.data(), m.size}, m.port);
            APP_LOG_INFO("midi", "MIDI %s %d: %02X %02X %02X to %s", a.name.c_str(), a.arg, m.bytes[0], m.bytes[1],
                         m.bytes[2], m.port.empty() ? "every output" : m.port.c_str());
        }
    };
    home.setActionSink(sendAction);
    std::optional<MidiSync> midiSync; // before the ports go
    if (midi)
        midiSync.emplace(map, engine, *midi, midiSyncMode(settingOf(settings, "midi_sync")));
    // The settings page writes the file the boot menu hands the settings from, <stick>/<id>.conf, else the data
    // folder's
    SettingsPage settingsPage(settings,
                              ! stick.empty()
                                  ? stick + "/" + (appId && ! appId->empty() ? *appId : std::string{APP_NAME}) + ".conf"
                                  : settingsFile,
                              files);
    gui::settings::SettingsScreen settingsScreen;
    ProjectPage projectPage(home);
    SnapshotsPage snapshotsPage(home);
    LibraryPage libraryPage(home, link.get());
    gui::keyboard::KeyboardScreen keyboardScreen;
    Navigator navigator(home, settingsPage, projectPage, snapshotsPage, libraryPage);
    home.setStatus(upper(gui.rendererName()));
    crashContext = "running";

    const auto keep = [&] // the layout, the input monitor, the sessions used last and MAIN's effects
    {
        if (! layoutFile.empty())
            files.replace(layoutFile,
                          app::keptText(home.view().layout, {home.view().sampling, home.view().inputMonitor},
                                        home.sessions().used()) +
                              home.mainFx().kept());
    };
    StandbyHandoff standby(base::os::environment(StandbyHandoff::kVariable).value_or(""));
    // Every write that waits, each one checked, for POWER and USB STOP
    const auto writeWhatWaits = [&]() -> base::Result<void>
    {
        if (home.takeLastKeptChange())
            keep();
        if (const auto failed = settingsPage.flush(); ! failed.empty())
            return base::Result<void>::failure("Settings not saved", failed);
        return {};
    };
    StickRelease usbStop(StickRelease::kMenuFolder, {writeWhatWaits,
                                                     [&](bool on)
                                                     {
                                                         if (! on)
                                                             base::Log::instance().closeFile();
                                                         else if (! logFile.empty())
                                                             base::Log::instance().openFile(logFile);
                                                     },
                                                     [&](bool on) { return platform.storage().setStickWritable(on); }});
    StripInput stripInput;
    gui::FocusState focus;
    surface::LampFrame lampFrame;

    // 3. The frame loop: 60 Hz, paced by the clock (the GLES2 swap also waits for vsync).
    const double statMs = 1000.0 * getNumber(settings, "stat", 10);
    const double runMs = 1000.0 * getNumber(settings, "run_seconds", 0);
    auto next = base::os::monotonicNs();
    double lastStat = start, lastMidiScan = start, fpsFrom = start;
    long frames = 0, fpsFrames = 0;
    bool audioLostLogged = false;
    float fps = 0;
    int signal = 0;
    std::vector<midi::InMessage> midiIn;
    // The system meter: once a second, and in the log file once a minute with each thread's share of a core.
    SystemMeter meter;
    const bool logSystem = settingOf(settings, "log_file") == "1";
    ThreadMeter threadMeter;
    if (logSystem)
        (void)threadMeter.read(start);
    double lastMeter = start, lastSystemLog = start, lastAudioLog = start, lastXrunAt = -1e12;
    std::uint64_t xrunsSeen = 0;
    float minuteDspPeak = 0, ramPeakMb = 0;
    double frameSumMs = 0, frameMaxMs = 0, minuteFrameMaxMs = 0;
    double loopAt = nowMs(), minuteLoopMaxMs = 0; // the longest gap between two turns of the loop in the minute
    int frameCount = 0;
    long panelDropped = 0; // the panel's lost events, as last seen
    double stalledAt = start;
    while (! home.quitRequested())
    {
        if (faults.uiStallMs > 0 && nowMs() - stalledAt >= faults.uiStallEveryMs)
        {
            stalledAt = nowMs();
            base::os::sleepForNs(std::int64_t{faults.uiStallMs} * 1'000'000);
            APP_LOG_INFO("app", "FAULT ui stall %d ms done", faults.uiStallMs);
        }
        const double now = nowMs();
        minuteLoopMaxMs = std::max(minuteLoopMaxMs, now - loopAt);
        loopAt = now;
        if (auto* panel = platform.panel())
            drainPanel(
                *panel, panelDropped,
                [&](const hal::ControlEvent& e)
                {
                    const auto kind = hal::kindName(e.kind), control = hal::nameOf(e.control);
                    APP_LOG_DEBUG("input", "%.*s %.*s %d", static_cast<int>(kind.size()), kind.data(),
                                  static_cast<int>(control.size()), control.data(), e.value);
                    if (e.control == hal::Control::Power && e.kind == hal::ControlEvent::Kind::Press)
                    {
                        APP_LOG_INFO("app", "POWER key: standby");
                        standby.request();
                        return;
                    }
                    if (! settingsPage.control(e, now) && ! navigator.control(e, now))
                        home.control(e, now);
                },
                [&](long lost)
                {
                    APP_LOG_WARN("input", "%ld panel events lost", lost);
                    settingsPage.inputLost();
                    navigator.inputLost();
                    home.inputLost();
                });
        if (auto* strip = platform.strip())
            for (hal::StripEvent s; strip->pop(s);)
                if (hal::ControlEvent e; stripInput.translate(s, e))
                    home.control(e, now);
        if (auto* touch = platform.touch())
            for (hal::TouchEvent t; touch->pop(t);)
            {
                if (t.kind == hal::TouchEvent::Kind::Move && settingsPage.isOpen())
                    settingsPage.drag(t.y);
                if (t.kind != hal::TouchEvent::Kind::Down)
                    continue;
                if (settingsPage.isOpen())
                    settingsPage.touch(t.x, t.y, now);
                else if (projectPage.isOpen() || snapshotsPage.isOpen() || libraryPage.isOpen())
                {
                    const bool taken = projectPage.isOpen() ? projectPage.touch(t.x, t.y, navigator.shiftHeld(), now)
                                       : snapshotsPage.isOpen() ? snapshotsPage.touch(t.x, t.y, now)
                                                                : libraryPage.touch(t.x, t.y, navigator.shiftHeld());
                    if (! taken) // the knobs' strip is Home's
                        home.touchKnob(t.x, t.y);
                }
                else if (! navigator.touch(t.x, t.y))
                    home.touch(t.x, t.y);
            }
        if (const auto page = settingsPage.takePage())
            navigator.open(*page);
        settingsPage.set("input_monitor", home.view().inputMonitor ? "1" : "0"); // one state: the live one
        settingsPage.frame(now);
        if (projectPage.isOpen())
            projectPage.frame(now, navigator.shiftHeld());
        if (snapshotsPage.isOpen())
            snapshotsPage.frame();
        if (libraryPage.isOpen())
            libraryPage.frame(now, navigator.shiftHeld());
        navigator.frame();
        for (const auto& key : settingsPage.takeChanged())
        {
            const auto& v = settingsPage.value(key);
            if (key == "input_monitor")
                home.setInputMonitor(v == "1");
            else if (key == "take_name")
                home.setTakeName(v);
            else if (key == "tempo_match")
                home.setTempoMatch(v == "halfdouble");
            else if (key == "waveform")
                home.setWaveStyle(static_cast<gui::home::WaveStyle>(app::settingChoice(key, v)));
            else if (key == "selected_take")
                home.setShowSelected(v == "1");
            else if (key == "pad_brightness")
                lampBrightness = static_cast<surface::LampBrightness>(app::settingChoice(key, v));
            else if (key == "launch_quantize")
                home.setLaunchQuantize(std::atoi(v.c_str()));
            else if (key == "cue_quantize")
                home.setCueQuantize(v == "1");
            else if (key == "warp" || key == "warp_marker" || key == "slice_gap")
                home.setWarp(app::newTakeWarp(settingsPage.value("warp"), settingsPage.value("warp_marker"),
                                              settingsPage.value("slice_gap")));
            else if (key == "stems_ahead")
                home.setStemsAhead(v == "1");
            else if (key == "sync_source")
                home.setSyncSource(static_cast<app::SyncSource>(app::settingChoice(key, v)));
            else if (key == "midi_sync" && midiSync)
                midiSync->setMode(midiSyncMode(v));
            else if (key == "pitch_range")
                home.setPitchRange(std::atoi(v.c_str()));
            else if (key == "timeline_back" || key == "timeline_ahead")
                home.setTimelineSpan(std::atoi(settingsPage.value("timeline_back").c_str()),
                                     std::atoi(settingsPage.value("timeline_ahead").c_str()));
        }
        if (home.takeKeptChange())
            keep();
        if (midi)
        {
            if (now - lastMidiScan >= 1000.0) // MIDI hot-plug
            {
                std::vector<std::string> lines;
                midi->refresh(lines);
                logLines(lines);
                lastMidiScan = now;
            }
            midiIn.clear();
            midi->poll(midiIn);
            for (const auto& m : midiIn)
                home.midiIn({m.bytes, m.size}, m.port, static_cast<double>(m.timeNs) / 1e6);
        }
        for (const auto& a : home.takeActions())
            sendAction(a);

        // A standby: written and checked, then quit for the boot menu; refused, the unit stays on and says why.
        if (standby.takeRequest())
        {
            const auto persist = [&]() -> base::Result<void>
            {
                if (home.sessions().writing())
                    return base::Result<void>::failure("Wait, a session is being written", "a session is written");
                usbStop.takeBack();
                if (auto r = writeWhatWaits(); ! r)
                    return r;
                platform.storage()
                    .syncAll(); // the app keeps nothing but the log, the settings and the touch calibration
                return {};
            };
            if (const auto r = standby.prepare(persist); r)
                break;
            else
            {
                APP_LOG_WARN("app", "standby refused: %s (%s)", r.error().message.c_str(), r.error().detail.c_str());
                home.notify(upper(r.error().message));
            }
        }

        std::string stickNote;
        if (home.takeUsbStop())
            stickNote = usbStop.press({home.writesStick(), home.records(), home.unsaved()}, now);
        if (stickNote.empty() && usbStop.letsGo())
            stickNote = usbStop.step({home.writesStick(), home.records(), home.changed()}, now);
        if (! stickNote.empty())
            home.notify(stickNote);
        home.setStickReleased(usbStop.released());

        home.frame(now);
        if (! gui.frame(
                [&](gui::DrawList& dl)
                {
                    const gui::UiContext ctx{gui::theme::palette(), gui.measure(), now, focus};
                    if (settingsPage.isOpen())
                        settingsScreen.build(dl, settingsPage.view(), home.view(), ctx);
                    else if (projectPage.isOpen() && projectPage.keyboard() != nullptr)
                        keyboardScreen.build(dl, *projectPage.keyboard(), home.view(), ctx);
                    else if (projectPage.isOpen())
                        gui::project::build(dl, projectPage.view(), home.view(), ctx);
                    else if (snapshotsPage.isOpen())
                        gui::snapshots::build(dl, snapshotsPage.focus(), home.view(), ctx);
                    else if (libraryPage.isOpen() && libraryPage.keyboard() != nullptr)
                        keyboardScreen.build(dl, *libraryPage.keyboard(), home.view(), ctx);
                    else if (libraryPage.isOpen())
                        gui::library::build(dl, libraryPage.view(), home.view(), ctx);
                    else
                        screen.build(dl, home.view(), ctx);
                }))
        {
            APP_LOG_ERROR("app", "FATAL the display surface is gone");
            break;
        }
        frameSumMs += gui.lastFrameMs();
        frameMaxMs = std::max(frameMaxMs, gui.lastFrameMs());
        minuteFrameMaxMs = std::max(minuteFrameMaxMs, gui.lastFrameMs());
        ++frameCount;
        if (auto* panel = platform.panel())
        {
            home.lamps(lampFrame);
            navigator.lamps(lampFrame);
            if (! stick.empty())
                lampFrame[hal::Control::UsbConnect].mode = usbStop.released() ? surface::LampMode::Off
                                                           : home.writesStick() || usbStop.letsGo()
                                                               ? surface::LampMode::BlinkSlow
                                                               : surface::LampMode::On;
            surface::apply(lampFrame, now, lampBrightness, *panel);
        }
        base::Log::instance().drainRealtime();

        ++frames;
        if (frames == 1 || frames == 60)
        {
            const auto st = audio ? audio->stats() : hal::AudioStats{};
            APP_LOG_INFO("app", "FRAME %ld ok (%.0f ms after start); audio periods=%llu xruns=%llu errors=%llu", frames,
                         nowMs() - start, static_cast<unsigned long long>(st.periods),
                         static_cast<unsigned long long>(st.xruns), static_cast<unsigned long long>(st.errors));
        }
        if (audio && audio->lost() && ! audioLostLogged)
        {
            const auto st = audio->stats();
            APP_LOG_ERROR("audio",
                          "AUDIO lost after %llu periods: %s (xruns=%llu errors=%llu); no sound until a restart",
                          static_cast<unsigned long long>(st.periods),
                          st.lastError != 0 ? std::strerror(-st.lastError) : "no error code",
                          static_cast<unsigned long long>(st.xruns), static_cast<unsigned long long>(st.errors));
            audioLostLogged = true;
        }
        ++fpsFrames;
        if (nowMs() - fpsFrom >= 1000.0)
        {
            fps = static_cast<float>(1000.0 * static_cast<double>(fpsFrames) / (nowMs() - fpsFrom));
            fpsFrom = nowMs();
            fpsFrames = 0;
        }
        if (now - lastMeter >= 1000.0)
        {
            const auto r = meter.read();
            const auto load = engine.takeMeterLoad();
            const auto st = audio ? audio->stats() : hal::AudioStats{};
            if (st.xruns != xrunsSeen)
                lastXrunAt = now;
            xrunsSeen = st.xruns;
            gui::home::SystemView v;
            v.valid = r.valid;
            v.cpu = r.cpu.total;
            v.busiestCore = r.cpu.busiest;
            v.ramUsedMb = static_cast<float>(r.ram.usedKb) / 1024.0f;
            v.ramTotalMb = static_cast<float>(r.ram.totalKb) / 1024.0f;
            ramPeakMb = std::max(ramPeakMb, v.ramUsedMb);
            v.ramPeakMb = ramPeakMb;
            v.frameMs = frameCount > 0 ? static_cast<float>(frameSumMs / frameCount) : 0.0f;
            v.frameMaxMs = static_cast<float>(frameMaxMs);
            v.fps = fps;
            frameSumMs = frameMaxMs = 0;
            frameCount = 0;
            v.dsp = load.average;
            v.dspPeak = load.peak;
            v.xruns = st.xruns;
            v.xrunLately = now - lastXrunAt < 60000.0;
            v.celsius = r.celsius.value_or(0.0f);
            home.setSystem(v);
            minuteDspPeak = std::max(minuteDspPeak, load.peak);
            if (logSystem && now - lastSystemLog >= 60000.0)
            {
                APP_LOG_INFO(
                    "app",
                    "SYS cpu=%.0f%% core=%.0f%% (cpu%d) ram=%.0f MB of %.0f (peak %.0f) app_peak=%.0f MB "
                    "dsp=%.1f%% dsp_peak=%.1f%% (minute %.1f%%) frame=%.1f ms fps=%.0f xruns=%llu temp=%.0f page=%s",
                    static_cast<double>(v.cpu * 100), static_cast<double>(v.busiestCore * 100), r.cpu.busiestCore,
                    static_cast<double>(v.ramUsedMb), static_cast<double>(v.ramTotalMb),
                    static_cast<double>(v.ramPeakMb), static_cast<double>(r.appPeakKb) / 1024.0,
                    static_cast<double>(v.dsp * 100), static_cast<double>(v.dspPeak * 100),
                    static_cast<double>(minuteDspPeak * 100), static_cast<double>(v.frameMs),
                    static_cast<double>(v.fps), static_cast<unsigned long long>(v.xruns),
                    static_cast<double>(v.celsius), home.pageName());
                // The minute's spread: the engine's part of each period, the period's whole work, the UI's longest
                // frame and its longest gap between two turns of the loop, which any stall on the UI thread shows.
                const auto dsp = engine.takeLoadSpread();
                const auto period = audio ? audio->takePeriodSpread() : base::rt::LoadHistogram::Spread{};
                APP_LOG_INFO("app",
                             "TIMING dsp_p99=%s%.0f%% dsp_late=%u period_p99=%s%.0f%% period_late=%u of %u "
                             "frame_max=%.1f ms loop_max=%.1f ms",
                             dsp.beyond ? ">=" : "", static_cast<double>(dsp.p99 * 100), dsp.late,
                             period.beyond ? ">=" : "", static_cast<double>(period.p99 * 100), period.late,
                             period.periods, minuteFrameMaxMs, minuteLoopMaxMs);
                minuteFrameMaxMs = minuteLoopMaxMs = 0;
                const auto threads = threadMeter.read(now);
                APP_LOG_INFO("app", "THREADS %s", ThreadMeter::describe(threads).c_str());
                lastSystemLog = now;
                minuteDspPeak = 0;
            }
            if (audio && now - lastAudioLog >= 60000.0) // always, so the log tells where the sound stops
            {
                APP_LOG_INFO("audio", "AUDIO minute %s", audio->watch().c_str());
                if (auto* panel = platform.panel())
                    APP_LOG_INFO("panel", "PADS %ld dips held through, %ld events lost", panel->padDips(),
                                 panel->dropped());
                lastAudioLog = now;
            }
            lastMeter = now;
        }
        if (statMs > 0 && now - lastStat >= statMs)
        {
            const auto st = audio ? audio->stats() : hal::AudioStats{};
            APP_LOG_INFO("app",
                         "STAT fps=%.0f dsp=%.1f%% dsp_max=%.1f%% midi_in=%d midi_out=%d | audio periods=%llu "
                         "xruns=%llu errors=%llu last_error=%s aux_drops=%llu capture_gaps=%llu%s",
                         static_cast<double>(fps), static_cast<double>(engine.loadAverage() * 100),
                         static_cast<double>(engine.takeLoadMax() * 100), midi ? midi->inputCount() : 0,
                         midi ? midi->outputCount() : 0, static_cast<unsigned long long>(st.periods),
                         static_cast<unsigned long long>(st.xruns), static_cast<unsigned long long>(st.errors),
                         st.lastError != 0 ? std::strerror(-st.lastError) : "none",
                         static_cast<unsigned long long>(st.auxDrops), static_cast<unsigned long long>(st.captureGaps),
                         audio && audio->lost() ? " LOST" : "");
            lastStat = now;
        }
        if (const int sig = termination.consume(); sig != 0)
        {
            signal = sig;
            break;
        }
        if (runMs > 0 && now - start >= runMs)
            break;
        next += kFrameNs;
        const auto t = base::os::monotonicNs();
        if (t - next > 4 * kFrameNs)
            next = t; // fell behind: do not run a burst of frames
        base::os::sleepUntilNs(next);
    }

    // 4. Shut down: lamps off, then audio, MIDI, inputs. The boot menu switches the unit off only on the receipt and
    // exit status 76 (a signal since then: a plain quit).
    crashContext = "shutdown";
    const bool powerOff = standby.ready() && signal == 0;
    if (powerOff)
        platform.power().muteOutputs(true); // silent before anything stops: no click when the power goes
    APP_LOG_INFO("app", "STOP after %.1f s, %ld frames (%s)", (nowMs() - start) / 1000.0, frames,
                 powerOff      ? "standby"
                 : signal != 0 ? "signal"
                               : "quit");
    if (auto* panel = platform.panel())
        surface::apply(surface::LampFrame{}, nowMs(), surface::LampBrightness::Normal, *panel);
    midiSync.reset(); // its stop goes out before the ports close
    if (audio)
        audio->stop();
    if (link)
        link->stop();
    if (midi)
        midi->stop();
    if (auto* strip = platform.strip())
        strip->stop();
    if (auto* panel = platform.panel())
        panel->stop();
    if (signal == 0) // a pulled stick ends the program with one
        usbStop.takeBack();
    if (const auto r = writeWhatWaits(); ! r)
        APP_LOG_WARN("app", "STOP with a file not written: %s", r.error().detail.c_str());
    gui.close(); // the renderer before its surface
    surface.reset();
    if (auto* display = platform.display())
        display->restore();
    platform.tuning().restore();
    return powerOff ? StandbyHandoff::kExitCode : 0;
}
} // namespace
} // namespace app

int main(int argc, char** argv)
{
    auto settings = app::parseCommandLine(std::span<const char* const>(argv + 1, static_cast<std::size_t>(argc - 1)));
    if (! settings)
    {
        std::fprintf(stderr, APP_NAME ": %s: %s\n%s", settings.error().message.c_str(), settings.error().detail.c_str(),
                     app::usage().c_str());
        return 2;
    }
    return app::run(std::move(settings.value()));
}
