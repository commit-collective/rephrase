# The deliverable: the program that goes on the stick, copied to out/<APP_NAME> at the project root (freesp16 v2
# cmake/Deliverables.cmake). Release builds copy it stripped with the toolchain's strip (arm-linux-gnueabi-strip);
# build/unit-armel/… keeps the original with its debug info. strip keeps the app-info note the boot menu reads.
set(APP_DELIVERABLES_DIR "${PROJECT_SOURCE_DIR}/out" CACHE PATH "Where the build copies the program for the stick")

# app_deliverable(<executable target>)
function(app_deliverable target)
    set(dest "${APP_DELIVERABLES_DIR}/${target}")
    if(CMAKE_BUILD_TYPE STREQUAL "Release" AND CMAKE_STRIP)
        set(copy "${CMAKE_STRIP}" -o "${dest}" "$<TARGET_FILE:${target}>")
        set(how "stripped")
    else()
        set(copy "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:${target}>" "${dest}")
        set(how "copied")
    endif()
    add_custom_command(OUTPUT "${dest}"
                       COMMAND "${CMAKE_COMMAND}" -E make_directory "${APP_DELIVERABLES_DIR}"
                       COMMAND ${copy}
                       DEPENDS ${target} "$<TARGET_FILE:${target}>"
                       COMMENT "Deliverable (${how}): out/${target}"
                       VERBATIM)
    add_custom_target(${target}_deliverable ALL DEPENDS "${dest}")
endfunction()
