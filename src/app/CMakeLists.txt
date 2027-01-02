# app: the program — settings, the platform, the frame loop, the home screen's behaviour, the boot menu's standby handoff —
# and the app-info note the boot menu reads (name, version, id, icon) without running it.
set(APP_INFO_SOURCE ${CMAKE_BINARY_DIR}/generated/AppInfo.cpp)
set(APP_ICON ${PROJECT_SOURCE_DIR}/resources/icons/app-icon.png)
add_custom_command(
    OUTPUT ${APP_INFO_SOURCE}
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen/gen_app_info.py ${APP_ICON} ${APP_INFO_SOURCE}
            ${APP_DISPLAY_NAME} ${APP_VERSION} ${APP_ID}
    DEPENDS ${APP_ICON} ${PROJECT_SOURCE_DIR}/tools/gen/gen_app_info.py
    COMMENT "Generating the app-info note"
    VERBATIM)

add_executable(${APP_NAME}
    Arranger.cpp
    FileWriter.cpp
    FxPictures.cpp
    Gui.cpp
    Home.cpp
    HomeArranger.cpp
    HomeDirect.cpp
    DirectWindow.cpp
    HomeFlow.cpp
    HomeLoop.cpp
    Main.cpp
    MidiSync.cpp
    MixFile.cpp
    Navigator.cpp
    PastBars.cpp
    LibraryPage.cpp
    ProjectPage.cpp
    SnapshotsPage.cpp
    Sequence.cpp
    SessionFile.cpp
    SessionRows.cpp
    Sessions.cpp
    ShownTakes.cpp
    StemSplitter.cpp
    Settings.cpp
    SettingsList.cpp
    SettingsPage.cpp
    StandbyHandoff.cpp
    StickRelease.cpp
    SystemMeter.cpp
    TakeName.cpp
    Timeline.cpp
    TrackReader.cpp
    ${APP_INFO_SOURCE})
target_link_libraries(${APP_NAME} PRIVATE app::gui app::midi app::surface app::engine app::link app::media app::platform app::hal app::base)
app_target_defaults(${APP_NAME})
target_compile_definitions(${APP_NAME} PRIVATE APP_DISPLAY_NAME="${APP_DISPLAY_NAME}" APP_ID="${APP_ID}"
                                               APP_VERSION="${APP_VERSION}")
app_deliverable(${APP_NAME})
