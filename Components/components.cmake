# Components used by every test / demo project.
#
# Each component lives in its own folder, Components/<name>/, with its .c/.h files
# and a tests/ subfolder holding the test projects for that component.
# config.h and btstack_config.h (headers only) are in Components/config/.
#
# Each component is a CMake library. A project links only the ones it needs and
# gets the right .c files, include paths and SDK libraries automatically, e.g.
#
#     include(${CMAKE_CURRENT_LIST_DIR}/../Components/components.cmake)   # after pico_sdk_init()
#     target_link_libraries(My_Test components_led_matrix components_buttons)
#
# A test project inside Components/<name>/tests/<Test>/ includes it with
#     include(${CMAKE_CURRENT_LIST_DIR}/../../../components.cmake)
#
# Each library adds only its own folder to the include path, so a component can
# only include the headers of the components it links. Components that use
# another component link it themselves (audio pulls in app_state and spectrum,
# for example), so a project never has to list them all.
#
# components_audio needs Pico Extras imported before project() (see Demo_Scripts).

if (TARGET components_config)
    return()   # already included
endif()

set(COMPONENTS_DIR ${CMAKE_CURRENT_LIST_DIR})

# config.h (pins, timings, sizes), btstack_config.h and lwipopts.h - headers only
add_library(components_config INTERFACE)
target_include_directories(components_config INTERFACE ${COMPONENTS_DIR}/config)

add_library(components_app_state INTERFACE)
target_sources(components_app_state INTERFACE ${COMPONENTS_DIR}/app_state/app_state.c)
target_include_directories(components_app_state INTERFACE ${COMPONENTS_DIR}/app_state)
target_link_libraries(components_app_state INTERFACE components_config pico_stdlib)

add_library(components_buttons INTERFACE)
target_sources(components_buttons INTERFACE ${COMPONENTS_DIR}/buttons/buttons.c)
target_include_directories(components_buttons INTERFACE ${COMPONENTS_DIR}/buttons)
target_link_libraries(components_buttons INTERFACE components_config pico_stdlib)

# led_matrix.c calls spectrum_reset() and spectrum links led_matrix, so only the
# spectrum header folder is added here (CMake does not allow the two interface
# libraries to link each other). Link components_spectrum along with components_led_matrix.
add_library(components_led_matrix INTERFACE)
target_sources(components_led_matrix INTERFACE ${COMPONENTS_DIR}/led_matrix/led_matrix.c)
target_include_directories(components_led_matrix INTERFACE
        ${COMPONENTS_DIR}/led_matrix
        ${COMPONENTS_DIR}/spectrum)
target_link_libraries(components_led_matrix INTERFACE components_config pico_stdlib hardware_pio hardware_dma)

add_library(components_lcd INTERFACE)
target_sources(components_lcd INTERFACE ${COMPONENTS_DIR}/lcd/lcd.c)
target_include_directories(components_lcd INTERFACE ${COMPONENTS_DIR}/lcd)
target_link_libraries(components_lcd INTERFACE components_config pico_stdlib hardware_i2c)

add_library(components_display INTERFACE)
target_sources(components_display INTERFACE ${COMPONENTS_DIR}/display/display.c)
target_include_directories(components_display INTERFACE ${COMPONENTS_DIR}/display)
target_link_libraries(components_display INTERFACE components_lcd components_app_state)

add_library(components_song_title INTERFACE)
target_sources(components_song_title INTERFACE ${COMPONENTS_DIR}/song_title/song_title.c)
target_include_directories(components_song_title INTERFACE ${COMPONENTS_DIR}/song_title)
target_link_libraries(components_song_title INTERFACE components_app_state)

# Audio spectrum (FFT -> 16 bars) and the LED matrix visualizer that draws it
add_library(components_spectrum INTERFACE)
target_sources(components_spectrum INTERFACE ${COMPONENTS_DIR}/spectrum/spectrum.c)
target_include_directories(components_spectrum INTERFACE ${COMPONENTS_DIR}/spectrum)
target_link_libraries(components_spectrum INTERFACE components_led_matrix pico_stdlib)

add_library(components_audio INTERFACE)
target_sources(components_audio INTERFACE ${COMPONENTS_DIR}/audio/audio.c)
target_include_directories(components_audio INTERFACE ${COMPONENTS_DIR}/audio)
target_link_libraries(components_audio INTERFACE
        components_app_state
        components_spectrum
        pico_audio_i2s
        pico_btstack_classic
        pico_btstack_sbc_decoder)

add_library(components_bt_speaker INTERFACE)
target_sources(components_bt_speaker INTERFACE ${COMPONENTS_DIR}/bt_speaker/bt_speaker.c)
target_include_directories(components_bt_speaker INTERFACE ${COMPONENTS_DIR}/bt_speaker)
target_link_libraries(components_bt_speaker INTERFACE
        components_audio
        components_song_title
        pico_cyw43_arch_lwip_threadsafe_background
        pico_btstack_cyw43
        pico_btstack_classic)

# webserver.c changes mode / led_mode_pending (defined in app_state.c)
add_library(components_webserver INTERFACE)
target_sources(components_webserver INTERFACE ${COMPONENTS_DIR}/webserver/webserver.c)
target_include_directories(components_webserver INTERFACE
        ${COMPONENTS_DIR}/webserver
        ${CMAKE_BINARY_DIR}/generated)

# Turn webserver/frontend/index.html into generated/index_html.h, a C byte
# array the server sends for "GET /". CMake re-runs whenever the HTML changes.
set(WEB_INDEX_HTML ${COMPONENTS_DIR}/webserver/frontend/index.html)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${WEB_INDEX_HTML})
file(READ ${WEB_INDEX_HTML} index_html_hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," index_html_bytes "${index_html_hex}")
file(WRITE ${CMAKE_BINARY_DIR}/generated/index_html.h.tmp
        "// Generated from webserver/frontend/index.html - do not edit\n"
        "#pragma once\n"
        "static const char index_html[] = {${index_html_bytes}};\n")
configure_file(${CMAKE_BINARY_DIR}/generated/index_html.h.tmp
        ${CMAKE_BINARY_DIR}/generated/index_html.h COPYONLY)

target_link_libraries(components_webserver INTERFACE
        components_config
        components_app_state
        pico_cyw43_arch_lwip_threadsafe_background)
