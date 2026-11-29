# surface: the panel's lamp states and colours, resolved and staged on hal::Panel (LampRules).
app_module(surface
    SOURCES LampRules.cpp
    DEPS app::hal app::base)
