# Shared components used by every test / demo project.
#
# Each component lives in its own folder, Shared/<name>/, with its .c/.h files
# and a tests/ subfolder holding the test projects for that component.
# config.h and btstack_config.h (headers only) are in Shared/config/.
#
# Each component is a CMake library. A project links only the ones it needs and
# gets the right .c files, include paths and SDK libraries automatically, e.g.
#
#     include(${CMAKE_CURRENT_LIST_DIR}/../Shared/shared.cmake)   # after pico_sdk_init()
#     target_link_libraries(My_Test shared_led_matrix shared_buttons)
#
# A test project inside Shared/<name>/tests/<Test>/ includes it with
#     include(${CMAKE_CURRENT_LIST_DIR}/../../../shared.cmake)
#
# Each library adds only its own folder to the include path, so a component can
# only include the headers of the components it links. Components that use
# another component link it themselves (audio pulls in app_state and spectrum,
# for example), so a project never has to list them all.
#
# shared_audio needs Pico Extras imported before project() (see Demo_Scripts).

if (TARGET shared_config)
    return()   # already included
endif()

set(SHARED_DIR ${CMAKE_CURRENT_LIST_DIR})

# config.h (pins, timings, sizes), btstack_config.h and lwipopts.h - headers only
add_library(shared_config INTERFACE)
target_include_directories(shared_config INTERFACE ${SHARED_DIR}/config)

add_library(shared_app_state INTERFACE)
target_sources(shared_app_state INTERFACE ${SHARED_DIR}/app_state/app_state.c)
target_include_directories(shared_app_state INTERFACE ${SHARED_DIR}/app_state)
target_link_libraries(shared_app_state INTERFACE shared_config pico_stdlib)

add_library(shared_buttons INTERFACE)
target_sources(shared_buttons INTERFACE ${SHARED_DIR}/buttons/buttons.c)
target_include_directories(shared_buttons INTERFACE ${SHARED_DIR}/buttons)
target_link_libraries(shared_buttons INTERFACE shared_config pico_stdlib)

# led_matrix.c calls spectrum_reset() and spectrum links led_matrix, so only the
# spectrum header folder is added here (CMake does not allow the two interface
# libraries to link each other). Link shared_spectrum along with shared_led_matrix.
add_library(shared_led_matrix INTERFACE)
target_sources(shared_led_matrix INTERFACE ${SHARED_DIR}/led_matrix/led_matrix.c)
target_include_directories(shared_led_matrix INTERFACE
        ${SHARED_DIR}/led_matrix
        ${SHARED_DIR}/spectrum)
target_link_libraries(shared_led_matrix INTERFACE shared_config pico_stdlib hardware_pio hardware_dma)

add_library(shared_lcd INTERFACE)
target_sources(shared_lcd INTERFACE ${SHARED_DIR}/lcd/lcd.c)
target_include_directories(shared_lcd INTERFACE ${SHARED_DIR}/lcd)
target_link_libraries(shared_lcd INTERFACE shared_config pico_stdlib hardware_i2c)

add_library(shared_display INTERFACE)
target_sources(shared_display INTERFACE ${SHARED_DIR}/display/display.c)
target_include_directories(shared_display INTERFACE ${SHARED_DIR}/display)
target_link_libraries(shared_display INTERFACE shared_lcd shared_app_state)

add_library(shared_song_title INTERFACE)
target_sources(shared_song_title INTERFACE ${SHARED_DIR}/song_title/song_title.c)
target_include_directories(shared_song_title INTERFACE ${SHARED_DIR}/song_title)
target_link_libraries(shared_song_title INTERFACE shared_app_state)

# Audio spectrum (FFT -> 16 bars) and the LED matrix visualizer that draws it
add_library(shared_spectrum INTERFACE)
target_sources(shared_spectrum INTERFACE ${SHARED_DIR}/spectrum/spectrum.c)
target_include_directories(shared_spectrum INTERFACE ${SHARED_DIR}/spectrum)
target_link_libraries(shared_spectrum INTERFACE shared_led_matrix pico_stdlib)

add_library(shared_audio INTERFACE)
target_sources(shared_audio INTERFACE ${SHARED_DIR}/audio/audio.c)
target_include_directories(shared_audio INTERFACE ${SHARED_DIR}/audio)
target_link_libraries(shared_audio INTERFACE
        shared_app_state
        shared_spectrum
        pico_audio_i2s
        pico_btstack_classic
        pico_btstack_sbc_decoder)

add_library(shared_bt_speaker INTERFACE)
target_sources(shared_bt_speaker INTERFACE ${SHARED_DIR}/bt_speaker/bt_speaker.c)
target_include_directories(shared_bt_speaker INTERFACE ${SHARED_DIR}/bt_speaker)
target_link_libraries(shared_bt_speaker INTERFACE
        shared_audio
        shared_song_title
        pico_cyw43_arch_lwip_threadsafe_background
        pico_btstack_cyw43
        pico_btstack_classic)

# webserver.c changes mode / led_mode_pending (defined in app_state.c)
add_library(shared_webserver INTERFACE)
target_sources(shared_webserver INTERFACE ${SHARED_DIR}/webserver/webserver.c)
target_include_directories(shared_webserver INTERFACE ${SHARED_DIR}/webserver)
target_link_libraries(shared_webserver INTERFACE
        shared_config
        shared_app_state
        pico_cyw43_arch_lwip_threadsafe_background)
