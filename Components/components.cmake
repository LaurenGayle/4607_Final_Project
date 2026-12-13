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
#
# Wireless chip (CYW43): components_bt_speaker, components_wifi and components_webserver link only the
# base pico_cyw43_arch library. Each APP chooses the variant, which decides whether
# lwIP is built and how the wireless stacks run, e.g.
#     Bluetooth + web server:  pico_cyw43_arch_lwip_threadsafe_background  (sets CYW43_LWIP=1)
#     Bluetooth only:          pico_cyw43_arch_none                        (no lwIP)
# Link exactly one variant. (A plain pico_cyw43_arch_threadsafe_background won't build
# without lwIP: the driver defaults CYW43_LWIP to 1.) The BTstack code assumes a
# background variant; with a *_poll variant the app must call cyw43_arch_poll().

if (TARGET components_config)
    return()   # already included
endif()

set(COMPONENTS_DIR ${CMAKE_CURRENT_LIST_DIR})

# config.h (pins, timings, sizes), btstack_config.h, lwipopts.h and wifi_secrets.h - headers only
add_library(components_config INTERFACE)
target_include_directories(components_config INTERFACE ${COMPONENTS_DIR}/config)

add_library(components_app_state INTERFACE)
target_sources(components_app_state INTERFACE ${COMPONENTS_DIR}/app_state/app_state.c)
target_include_directories(components_app_state INTERFACE ${COMPONENTS_DIR}/app_state)
target_link_libraries(components_app_state INTERFACE components_config pico_stdlib pico_sync)

# printf that is safe from interrupts (BTstack / lwIP callbacks); the main loop prints it
add_library(components_event_log INTERFACE)
target_sources(components_event_log INTERFACE ${COMPONENTS_DIR}/event_log/event_log.c)
target_include_directories(components_event_log INTERFACE ${COMPONENTS_DIR}/event_log)
target_link_libraries(components_event_log INTERFACE pico_stdlib pico_sync)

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
# app_state holds pixel_canvas, the picture mode 1 draws (painted from the web page)
target_link_libraries(components_led_matrix INTERFACE components_config components_app_state pico_stdlib hardware_pio hardware_dma)

# LCD driver, what each line shows (mode, volume, scrolling song title) and the
# UTF-8 -> ASCII song title conversion
add_library(components_lcd INTERFACE)
target_sources(components_lcd INTERFACE ${COMPONENTS_DIR}/lcd/lcd.c)
target_include_directories(components_lcd INTERFACE ${COMPONENTS_DIR}/lcd)
target_link_libraries(components_lcd INTERFACE components_config components_app_state components_event_log pico_stdlib hardware_i2c)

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
        components_lcd
        components_event_log
        pico_cyw43_arch        # base only: the app picks the variant (see the note at the top)
        pico_btstack_cyw43
        pico_btstack_classic)

# Joins a Wi-Fi network without blocking. Needs an lwIP arch variant in the app (wifi.c checks).
add_library(components_wifi INTERFACE)
target_sources(components_wifi INTERFACE ${COMPONENTS_DIR}/wifi/wifi.c)
target_include_directories(components_wifi INTERFACE ${COMPONENTS_DIR}/wifi)
target_link_libraries(components_wifi INTERFACE
        components_config      # wifi_secrets.h (git-ignored; template: wifi_secrets.example.h)
        components_event_log
        pico_stdlib
        pico_cyw43_arch)       # base only: the app picks the variant

# webserver.c requests mode changes and paints the canvas (app_state.c)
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

# The page's JavaScript has constants that must match the firmware (grid size,
# pixels per /pixels/set request, number of modes). Copy them into the header so
# webserver.c can static_assert them: a mismatch then fails the build instead of
# silently breaking the page. -1 means the constant wasn't found (also fails).
file(READ ${WEB_INDEX_HTML} index_html_text)
foreach(js_const N BATCH NUM_MODES)
    if (index_html_text MATCHES "[^A-Za-z0-9_]${js_const} *= *([0-9]+)")
        set(PAGE_${js_const} ${CMAKE_MATCH_1})
    else()
        set(PAGE_${js_const} -1)
    endif()
endforeach()

file(WRITE ${CMAKE_BINARY_DIR}/generated/index_html.h.tmp
        "// Generated from webserver/frontend/index.html - do not edit\n"
        "#pragma once\n"
        "#define INDEX_HTML_GRID_SIZE ${PAGE_N}         /* const N in the page */\n"
        "#define INDEX_HTML_BATCH ${PAGE_BATCH}         /* const BATCH in the page */\n"
        "#define INDEX_HTML_NUM_MODES ${PAGE_NUM_MODES} /* const NUM_MODES in the page */\n"
        "static const char index_html[] = {${index_html_bytes}};\n")
configure_file(${CMAKE_BINARY_DIR}/generated/index_html.h.tmp
        ${CMAKE_BINARY_DIR}/generated/index_html.h COPYONLY)

target_link_libraries(components_webserver INTERFACE
        components_config
        components_app_state
        components_event_log
        pico_cyw43_arch)       # base only; needs an lwIP variant in the app (webserver.c checks)
