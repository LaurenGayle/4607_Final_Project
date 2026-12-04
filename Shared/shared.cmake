# Shared components used by every test / demo project.
#
# Each component is a CMake library. A project links only the ones it needs and
# gets the right .c files, include path and SDK libraries automatically, e.g.
#
#     include(${CMAKE_CURRENT_LIST_DIR}/../Shared/shared.cmake)   # after pico_sdk_init()
#     target_link_libraries(My_Test shared_led_matrix shared_buttons)
#
# Components that use another component link it themselves (audio pulls in
# app_state and spectrum, for example), so a project never has to list them all.
#
# shared_audio needs Pico Extras imported before project() (see Demo_Scripts).

if (TARGET shared_config)
    return()   # already included
endif()

set(SHARED_DIR ${CMAKE_CURRENT_LIST_DIR})

# config.h (pins, timings, sizes) and btstack_config.h - headers only
add_library(shared_config INTERFACE)
target_include_directories(shared_config INTERFACE ${SHARED_DIR})

add_library(shared_app_state INTERFACE)
target_sources(shared_app_state INTERFACE ${SHARED_DIR}/app_state.c)
target_link_libraries(shared_app_state INTERFACE shared_config pico_stdlib)

add_library(shared_buttons INTERFACE)
target_sources(shared_buttons INTERFACE ${SHARED_DIR}/buttons.c)
target_link_libraries(shared_buttons INTERFACE shared_config pico_stdlib)

add_library(shared_led_matrix INTERFACE)
target_sources(shared_led_matrix INTERFACE ${SHARED_DIR}/led_matrix.c)
target_link_libraries(shared_led_matrix INTERFACE shared_config pico_stdlib hardware_pio hardware_dma)

add_library(shared_lcd INTERFACE)
target_sources(shared_lcd INTERFACE ${SHARED_DIR}/lcd.c)
target_link_libraries(shared_lcd INTERFACE shared_config pico_stdlib hardware_i2c)

add_library(shared_display INTERFACE)
target_sources(shared_display INTERFACE ${SHARED_DIR}/display.c)
target_link_libraries(shared_display INTERFACE shared_lcd shared_app_state)

add_library(shared_song_title INTERFACE)
target_sources(shared_song_title INTERFACE ${SHARED_DIR}/song_title.c)
target_link_libraries(shared_song_title INTERFACE shared_app_state)

# Audio spectrum (FFT -> 16 bars) and the LED matrix visualizer that draws it
add_library(shared_spectrum INTERFACE)
target_sources(shared_spectrum INTERFACE ${SHARED_DIR}/spectrum.c)
target_link_libraries(shared_spectrum INTERFACE shared_led_matrix pico_stdlib)

add_library(shared_audio INTERFACE)
target_sources(shared_audio INTERFACE ${SHARED_DIR}/audio.c)
target_link_libraries(shared_audio INTERFACE
        shared_app_state
        shared_spectrum
        pico_audio_i2s
        pico_btstack_classic
        pico_btstack_sbc_decoder)

add_library(shared_bt_speaker INTERFACE)
target_sources(shared_bt_speaker INTERFACE ${SHARED_DIR}/bt_speaker.c)
target_link_libraries(shared_bt_speaker INTERFACE
        shared_audio
        shared_song_title
        pico_cyw43_arch_lwip_threadsafe_background
        pico_btstack_cyw43
        pico_btstack_classic)

add_library(shared_webserver INTERFACE)
target_sources(shared_webserver INTERFACE ${SHARED_DIR}/webserver.c)
target_link_libraries(shared_webserver INTERFACE
        shared_config
        pico_cyw43_arch_lwip_threadsafe_background)
