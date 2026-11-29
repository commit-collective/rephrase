# gui: render (DrawList, damage, the offline glyph atlas, the GLES2 renderer, the software rasteriser), theme
# (generated from resources/design/tokens.json by tools/gen/gen_theme.py), the component contract and the screens.
set(APP_GUI_GENERATED ${CMAKE_BINARY_DIR}/generated)
set(APP_THEME_HEADER ${APP_GUI_GENERATED}/gui/ThemeTokens.h)
add_custom_command(
    OUTPUT ${APP_THEME_HEADER}
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen/gen_theme.py ${PROJECT_SOURCE_DIR}/resources/design/tokens.json
            ${APP_THEME_HEADER}
    DEPENDS ${PROJECT_SOURCE_DIR}/resources/design/tokens.json ${PROJECT_SOURCE_DIR}/tools/gen/gen_theme.py
    COMMENT "Generating the theme from tokens.json"
    VERBATIM)

# Screens: one directory per screen (gui/screens/<screen>/).
file(GLOB_RECURSE APP_GUI_SCREENS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/screens/*.cpp)

app_module(gui
    SOURCES
        ${APP_THEME_HEADER}
        render/Damage.cpp
        render/EmbeddedAtlas.cpp
        render/GlesRenderer.cpp
        render/GlyphAtlas.cpp
        render/SoftRasterizer.cpp
        theme/Draw.cpp
        theme/Glyphs.cpp
        ${APP_GUI_SCREENS}
    DEPS app::hal app::base)
target_include_directories(app_gui PUBLIC ${APP_GUI_GENERATED})
# The 0.625 atlas (the 800 × 480 LCD) inside the program (GlyphAtlas::embedded): the boot menu starts it from a RAM
# disk, where no resources/ folder sits beside it.
set(APP_EMBEDDED_ATLAS ${PROJECT_SOURCE_DIR}/resources/atlas/atlas-inter-4.1-0.625.bin)
set_source_files_properties(render/EmbeddedAtlas.cpp PROPERTIES
    COMPILE_DEFINITIONS "APP_EMBED_ATLAS_0625=\"${APP_EMBEDDED_ATLAS}\""
    OBJECT_DEPENDS ${APP_EMBEDDED_ATLAS})
