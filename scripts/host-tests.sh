#!/bin/sh
# The host tests: the plain code that needs no unit (the Pro DJ Link packets and players, the network set-up, the
# takes, their memory and their scheduler, the system meter, the MIDI mapping, the track titles and waveforms, the input monitor), built with the computer's own C++ compiler and run. CXX names another
# compiler.
set -eu
cd "$(dirname "$0")/.."
out=build/host-tests
mkdir -p "$out"
flags="-std=c++20 -O1 -g -Wall -Wextra -Wpedantic -Wshadow -Wdouble-promotion -Werror -fsanitize=address,undefined -Isrc"
# The theme the screens are drawn with, as the build makes it
mkdir -p "$out/gui"
python3 tools/gen/gen_theme.py resources/design/tokens.json "$out/gui/ThemeTokens.h"
${CXX:-c++} $flags tests/link_test.cpp src/link/Packets.cpp src/link/LoopTracker.cpp src/link/Players.cpp \
    -o "$out/link_test"
${CXX:-c++} $flags tests/takes_test.cpp src/engine/BeatGrid.cpp src/engine/Scheduler.cpp src/engine/Takes.cpp src/engine/Effects.cpp \
    -o "$out/takes_test"
${CXX:-c++} $flags -DAPP_RT_CHECKS=1 tests/engine_test.cpp src/engine/Engine.cpp src/engine/BeatGrid.cpp \
    src/engine/Looper.cpp src/engine/Scheduler.cpp src/engine/Takes.cpp src/engine/Effects.cpp src/base/rt/RealtimeContract.cpp src/base/os/posix/Memory.cpp \
    src/base/os/posix/Time.cpp -o "$out/engine_test"
${CXX:-c++} $flags tests/memory_test.cpp src/engine/Engine.cpp src/engine/BeatGrid.cpp src/engine/Scheduler.cpp \
    src/engine/Looper.cpp src/engine/Takes.cpp src/engine/Effects.cpp src/base/os/posix/Memory.cpp src/base/os/posix/Time.cpp -o "$out/memory_test"
${CXX:-c++} $flags tests/looper_test.cpp src/engine/Looper.cpp -o "$out/looper_test"
${CXX:-c++} $flags -isystem third_party/dr_libs tests/media_test.cpp src/media/Clip.cpp src/media/DrLibs.cpp \
    src/media/FlacFile.cpp src/media/Mp3File.cpp src/media/PcmFile.cpp src/media/TrackFile.cpp -o "$out/media_test"
${CXX:-c++} $flags tests/groove_pads_test.cpp -o "$out/groove_pads_test"
${CXX:-c++} $flags tests/loop_pads_test.cpp -o "$out/loop_pads_test"
${CXX:-c++} $flags tests/groove_test.cpp -o "$out/groove_test"
${CXX:-c++} $flags tests/scheduler_test.cpp src/engine/BeatGrid.cpp src/engine/Scheduler.cpp -o "$out/scheduler_test"
${CXX:-c++} $flags tests/system_meter_test.cpp src/app/SystemMeter.cpp src/base/os/linux/File.cpp \
    src/base/os/posix/Process.cpp src/base/os/posix/Time.cpp -o "$out/system_meter_test"
${CXX:-c++} $flags tests/net_test.cpp src/link/NetSetup.cpp -o "$out/net_test"
${CXX:-c++} $flags tests/midi_map_test.cpp src/midi/MidiMap.cpp -o "$out/midi_map_test"
${CXX:-c++} $flags tests/sync_out_test.cpp src/midi/SyncOut.cpp -o "$out/sync_out_test"
${CXX:-c++} $flags tests/lamp_rules_test.cpp src/surface/LampRules.cpp src/platform/imx6/io/PanelCodec.cpp \
    -o "$out/lamp_rules_test"
${CXX:-c++} $flags tests/panel_pads_test.cpp src/platform/imx6/io/PanelCodec.cpp -o "$out/panel_pads_test"
${CXX:-c++} $flags tests/stick_release_test.cpp src/app/StickRelease.cpp src/base/Log.cpp src/base/os/linux/File.cpp \
    src/base/os/posix/Time.cpp -o "$out/stick_release_test"
${CXX:-c++} $flags tests/log_test.cpp src/base/Log.cpp src/base/threads/LogWriter.cpp src/base/threads/Spawn.cpp \
    src/base/threads/ThreadMap.cpp src/base/os/linux/Thread.cpp src/base/os/linux/File.cpp src/base/os/posix/Memory.cpp \
    src/base/os/posix/Time.cpp -o "$out/log_test"
${CXX:-c++} $flags tests/file_writer_test.cpp src/app/FileWriter.cpp src/app/SettingsList.cpp src/app/TakeName.cpp \
    src/base/threads/Spawn.cpp src/base/threads/ThreadMap.cpp src/base/os/linux/Thread.cpp \
    src/base/os/posix/Memory.cpp src/base/os/linux/File.cpp -o "$out/file_writer_test"
${CXX:-c++} $flags tests/settings_page_test.cpp src/app/SettingsPage.cpp src/app/SettingsList.cpp src/app/TakeName.cpp \
    src/app/FileWriter.cpp src/base/Log.cpp src/base/threads/Spawn.cpp src/base/threads/ThreadMap.cpp \
    src/base/os/linux/Thread.cpp src/base/os/linux/File.cpp src/base/os/posix/Memory.cpp src/base/os/posix/Time.cpp \
    -o "$out/settings_page_test"
${CXX:-c++} $flags tests/stem_splitter_test.cpp src/app/StemSplitter.cpp src/app/SessionFile.cpp src/engine/Effects.cpp \
    src/app/SettingsList.cpp src/app/TakeName.cpp src/base/threads/Spawn.cpp src/base/threads/ThreadMap.cpp \
    src/base/os/linux/Thread.cpp src/base/os/linux/Tcp.cpp src/base/os/linux/Udp.cpp src/base/os/posix/Memory.cpp \
    -o "$out/stem_splitter_test"
${CXX:-c++} $flags -isystem third_party/dr_libs tests/direct_cut_test.cpp src/app/TrackReader.cpp src/engine/BeatGrid.cpp \
    src/link/Nfs.cpp src/media/Clip.cpp src/media/DrLibs.cpp src/media/FlacFile.cpp src/media/Mp3File.cpp \
    src/media/PcmFile.cpp src/media/TrackFile.cpp src/base/threads/Spawn.cpp src/base/threads/ThreadMap.cpp \
    src/base/os/linux/File.cpp src/base/os/linux/Thread.cpp src/base/os/linux/Udp.cpp src/base/Log.cpp \
    src/base/os/posix/Memory.cpp src/base/os/posix/Time.cpp \
    -o "$out/direct_cut_test"
${CXX:-c++} $flags tests/track_mode_test.cpp -o "$out/track_mode_test"
${CXX:-c++} $flags tests/home_commands_test.cpp -o "$out/home_commands_test"
${CXX:-c++} $flags tests/delete_holds_test.cpp -o "$out/delete_holds_test"
${CXX:-c++} $flags tests/history_test.cpp -o "$out/history_test"
${CXX:-c++} $flags tests/arranger_test.cpp src/app/Arranger.cpp -o "$out/arranger_test"
${CXX:-c++} $flags tests/drop_gate_test.cpp -o "$out/drop_gate_test"
${CXX:-c++} $flags tests/wear_test.cpp -o "$out/wear_test"
${CXX:-c++} $flags tests/pages_test.cpp -o "$out/pages_test"
${CXX:-c++} $flags tests/stem_swap_test.cpp -o "$out/stem_swap_test"
${CXX:-c++} $flags tests/text_entry_test.cpp -o "$out/text_entry_test"
${CXX:-c++} $flags tests/fit_text_test.cpp src/gui/core/FitText.cpp -o "$out/fit_text_test"
${CXX:-c++} $flags tests/session_file_test.cpp src/app/SessionFile.cpp src/engine/Effects.cpp src/app/SettingsList.cpp src/app/TakeName.cpp \
    -o "$out/session_file_test"
${CXX:-c++} $flags tests/sessions_test.cpp src/app/Sessions.cpp src/app/SessionFile.cpp src/engine/Effects.cpp src/app/FileWriter.cpp \
    src/app/SettingsList.cpp src/app/TakeName.cpp src/base/Log.cpp src/base/threads/Spawn.cpp \
    src/base/threads/ThreadMap.cpp src/base/os/linux/Thread.cpp src/base/os/posix/Memory.cpp \
    src/base/os/posix/Time.cpp src/base/os/linux/File.cpp -o "$out/sessions_test"
${CXX:-c++} $flags tests/mix_file_test.cpp src/app/MixFile.cpp src/app/SessionFile.cpp src/engine/Effects.cpp src/app/FileWriter.cpp \
    src/app/SettingsList.cpp src/app/TakeName.cpp src/base/Log.cpp src/base/threads/Spawn.cpp \
    src/base/threads/ThreadMap.cpp src/base/os/linux/Thread.cpp src/base/os/posix/Memory.cpp \
    src/base/os/posix/Time.cpp src/base/os/linux/File.cpp -o "$out/mix_file_test"
${CXX:-c++} $flags -I"$out" tests/timeline_test.cpp src/app/Timeline.cpp src/app/ShownTakes.cpp src/link/Analysis.cpp -o "$out/timeline_test"
${CXX:-c++} $flags tests/sequence_test.cpp src/app/Sequence.cpp src/app/ShownTakes.cpp -o "$out/sequence_test"
${CXX:-c++} $flags tests/track_sound_test.cpp -o "$out/track_sound_test"
${CXX:-c++} $flags tests/direct_window_test.cpp src/app/DirectWindow.cpp -o "$out/direct_window_test"
${CXX:-c++} $flags tests/past_bars_test.cpp src/app/PastBars.cpp src/app/Timeline.cpp src/app/ShownTakes.cpp src/engine/BeatGrid.cpp \
    src/link/Analysis.cpp -o "$out/past_bars_test"
${CXX:-c++} $flags -I"$out" tests/lanes_draw_test.cpp src/app/Timeline.cpp src/app/ShownTakes.cpp src/link/Analysis.cpp src/gui/core/FitText.cpp \
    src/gui/screens/home/*.cpp src/gui/screens/status/*.cpp src/gui/screens/project/SessionRowDraw.cpp -o "$out/lanes_draw_test"
${CXX:-c++} $flags tests/wave_test.cpp -o "$out/wave_test"
${CXX:-c++} $flags tests/take_name_test.cpp src/app/TakeName.cpp -o "$out/take_name_test"
${CXX:-c++} $flags tests/analysis_test.cpp src/link/Analysis.cpp -o "$out/analysis_test"
${CXX:-c++} $flags tests/monitor_test.cpp -o "$out/monitor_test"
${CXX:-c++} $flags tests/input_pick_test.cpp -o "$out/input_pick_test"
${CXX:-c++} $flags tests/library_tree_test.cpp -o "$out/library_tree_test"
${CXX:-c++} $flags tests/own_clock_test.cpp -o "$out/own_clock_test"
${CXX:-c++} $flags tests/clock_in_test.cpp -o "$out/clock_in_test"
${CXX:-c++} $flags tests/modes_test.cpp -o "$out/modes_test"
${CXX:-c++} $flags tests/effects_test.cpp src/engine/Effects.cpp -o "$out/effects_test"
${CXX:-c++} $flags tests/take_voice_test.cpp -o "$out/take_voice_test"
${CXX:-c++} $flags tests/params_test.cpp -o "$out/params_test"
${CXX:-c++} $flags tests/fx_knobs_test.cpp src/engine/Effects.cpp -o "$out/fx_knobs_test"
${CXX:-c++} $flags tests/fx_pictures_test.cpp src/app/FxPictures.cpp src/engine/Effects.cpp -o "$out/fx_pictures_test"
${CXX:-c++} $flags tests/arc_shape_test.cpp -o "$out/arc_shape_test"
${CXX:-c++} $flags tests/curve_test.cpp -o "$out/curve_test"
${CXX:-c++} $flags tests/wave_shape_test.cpp -o "$out/wave_shape_test"
${CXX:-c++} $flags -DAPP_NAME="\"rephrase\"" tests/settings_list_test.cpp src/app/Settings.cpp src/app/SettingsList.cpp src/app/TakeName.cpp \
    src/base/os/linux/File.cpp -o "$out/settings_list_test"
"$out/settings_page_test"
"$out/take_name_test"
${CXX:-c++} $flags tests/titles_test.cpp src/link/Titles.cpp src/link/Library.cpp src/link/Nfs.cpp src/link/Analysis.cpp \
    src/base/Log.cpp src/base/threads/Spawn.cpp src/base/threads/ThreadMap.cpp src/base/os/linux/Thread.cpp src/base/os/linux/File.cpp \
    src/base/os/linux/Udp.cpp src/base/os/posix/Memory.cpp src/base/os/posix/Time.cpp -o "$out/titles_test"
"$out/link_test"
"$out/takes_test"
"$out/engine_test"
"$out/memory_test"
"$out/groove_test"
"$out/looper_test"
"$out/media_test"
"$out/groove_pads_test"
"$out/loop_pads_test"
"$out/scheduler_test"
"$out/system_meter_test"
"$out/net_test"
"$out/midi_map_test"
"$out/sync_out_test"
"$out/titles_test"
"$out/analysis_test"
"$out/take_name_test"
"$out/timeline_test"
"$out/sequence_test"
"$out/past_bars_test"
"$out/direct_window_test"
"$out/track_sound_test"
"$out/lanes_draw_test"
"$out/wave_test"
"$out/home_commands_test"
"$out/track_mode_test"
"$out/delete_holds_test"
"$out/history_test"
"$out/mix_file_test"
"$out/arranger_test"
"$out/drop_gate_test"
"$out/wear_test"
"$out/pages_test"
"$out/stem_swap_test"
"$out/text_entry_test"
"$out/fit_text_test"
"$out/session_file_test"
"$out/sessions_test"
"$out/stem_splitter_test"
"$out/direct_cut_test"
"$out/monitor_test"
"$out/input_pick_test"
"$out/library_tree_test"
"$out/own_clock_test"
"$out/clock_in_test"
"$out/modes_test"
"$out/effects_test"
"$out/take_voice_test"
"$out/params_test"
"$out/fx_knobs_test"
"$out/fx_pictures_test"
"$out/arc_shape_test"
"$out/curve_test"
"$out/wave_shape_test"
"$out/settings_list_test"
"$out/file_writer_test"
"$out/panel_pads_test"
"$out/lamp_rules_test"
"$out/log_test"
