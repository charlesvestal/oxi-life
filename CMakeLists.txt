cmake_minimum_required(VERSION 3.20)

set(OXI_ONE_SDK ${CMAKE_CURRENT_LIST_DIR}/../oxi-one-sdk CACHE PATH "The OXI ONE MK1 SDK")
set(CMAKE_TOOLCHAIN_FILE ${OXI_ONE_SDK}/cmake/arm-none-eabi.cmake)
project(oxi_life C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_subdirectory(${OXI_ONE_SDK} oxi_one_sdk)

oxi_one_add_firmware(oxi_life
    src/main.c
    src/engine.c
    src/swing.c
    src/transport.c
    src/record.c
    src/params.c
    src/output.c
    src/store.c
    src/gfx.c
    src/ui_input.c
    src/ui_grid.c
    src/ui_screen.c
    src/mirror/mirror.c
    src/mirror/mirror_core.c
    src/synth/pk.c
    src/synth/synth.c
    src/synth/usb_audio.c
    src/synth/cv_audio.c
    ${OXI_ONE_TINYUSB_DIR}/class/audio/audio_device.c
    USB_NAME "Oxi Life"
)
target_include_directories(oxi_life PRIVATE
    src
    src/synth
    src/mirror
    external/plinky-life/src
    ${OXI_ONE_SDK}/examples/common
)
target_compile_options(oxi_life PRIVATE -Wall -Wextra -Werror)
# The synth renders in an interrupt: build it for speed, not size. TinyUSB's
# audio driver is third-party code; it is not held to -Werror.
set_source_files_properties(src/synth/pk.c src/synth/synth.c PROPERTIES COMPILE_OPTIONS "-O2")
set_source_files_properties(${OXI_ONE_TINYUSB_DIR}/class/audio/audio_device.c PROPERTIES COMPILE_OPTIONS "-Wno-error")

# The mirror (src/mirror/mirror.h): lets anything on the computer that can send
# MIDI to the OXI ONE watch and drive it. Turn it off for a release.
option(OXI_MIRROR "Build in the mirror (live view and remote control over USB)" ON)
target_compile_definitions(oxi_life PRIVATE OXI_MIRROR=$<BOOL:${OXI_MIRROR}> OXI_LIFE_VERSION="1.0")

# debug_init(): lets tools/oxi_one_debug.py read memory and restart into the
# bootloader over USB. For development only: anything on USB can read RAM.
option(OXI_LIFE_DEBUG "Build in the SDK's USB debugger" OFF)
if(OXI_LIFE_DEBUG)
    target_compile_definitions(oxi_life PRIVATE OXI_LIFE_DEBUG)
endif()
