# media: a track's audio out of its file, read in parts (tests/media_test.cpp). dr_mp3 and dr_flac are in
# third_party/dr_libs, built with the warnings of others' code off.
app_module(media
    SOURCES Clip.cpp FlacFile.cpp Mp3File.cpp PcmFile.cpp TrackFile.cpp
    DEPS app::base)
target_include_directories(app_media SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/dr_libs)

add_library(app_dr_libs STATIC DrLibs.cpp)
target_include_directories(app_dr_libs SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/dr_libs)
target_include_directories(app_dr_libs PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(app_media PRIVATE app_dr_libs)
