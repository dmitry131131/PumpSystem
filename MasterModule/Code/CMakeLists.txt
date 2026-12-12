cmake_minimum_required(VERSION 4.1.0)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

project(MasterModule C ASM)

set(TARGET MasterModule)
set(FIFO_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../Common/FIFO")

# ---------------------------------------------------------------- sources --
# Application code and support files. New files in Core/Src are picked up
# automatically.
file(GLOB APP_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/*.c
)

# List HAL sources explicitly so package updates cannot silently change what is built.
set(HAL_SOURCES
    stm32f1xx_hal.c
    stm32f1xx_hal_can.c
    stm32f1xx_hal_cortex.c
    stm32f1xx_hal_dma.c
    stm32f1xx_hal_exti.c
    stm32f1xx_hal_flash.c
    stm32f1xx_hal_flash_ex.c
    stm32f1xx_hal_gpio.c
    stm32f1xx_hal_gpio_ex.c
    stm32f1xx_hal_pwr.c
    stm32f1xx_hal_rcc.c
    stm32f1xx_hal_rcc_ex.c
    stm32f1xx_hal_uart.c
)
list(TRANSFORM HAL_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F1xx_HAL_Driver/Src/")

# Provides the reset entry point and the interrupt vector table.
set(ASM_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/startup_stm32f103xb.s)

# ------------------------------------------------------------------ target --
add_executable(${TARGET}
    ${APP_SOURCES}
    "${FIFO_DIR}/FIFO.c"
    ${HAL_SOURCES}
    ${ASM_SOURCES}
)

# clangd discovers the database next to the sources for either build preset.
if(CMAKE_GENERATOR MATCHES "Ninja|Makefiles" AND
   NOT CMAKE_CURRENT_BINARY_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    add_custom_target(publish_compile_commands
        COMMAND ${CMAKE_COMMAND}
            "-DINPUT=${CMAKE_CURRENT_BINARY_DIR}/compile_commands.json"
            "-DOUTPUT=${CMAKE_CURRENT_SOURCE_DIR}/compile_commands.json"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/publish-compile-commands.cmake"
        COMMENT "Updating compile_commands.json for clangd"
        VERBATIM
    )
    add_dependencies(${TARGET} publish_compile_commands)
endif()

# -------------------------------------------------------------- definitions --
target_compile_definitions(${TARGET} PRIVATE
    USE_HAL_DRIVER
    STM32F103xB
)

# ---------------------------------------------------------------- includes --
target_include_directories(${TARGET} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Core/Inc
    ${CMAKE_CURRENT_SOURCE_DIR}/../../Include
    "${FIFO_DIR}"
    ${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F1xx_HAL_Driver/Inc
    ${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F1xx_HAL_Driver/Inc/Legacy
    ${CMAKE_CURRENT_SOURCE_DIR}/Drivers/CMSIS/Device/ST/STM32F1xx/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/Drivers/CMSIS/Include
)

# ------------------------------------------------------------- compile flags --
target_compile_options(${TARGET} PRIVATE
    -mcpu=cortex-m3
    -mthumb
    -Wall
    -fdata-sections
    -ffunction-sections
    # CMake passes absolute paths to the compiler. This option makes __FILE__
    # in assert() relative so the firmware does not embed absolute paths and
    # the build is reproducible. The trailing slash removes the leading slash
    # from the rewritten path.
    -ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}/=
    $<$<CONFIG:Debug>:-Og -g -gdwarf-2>
    $<$<CONFIG:Release>:-Os>
)

# ------------------------------------------------------------------ linking --
set(LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/STM32F103XX_FLASH.ld)

# CMake places linker flags before the object files.
target_link_options(${TARGET} PRIVATE
    -mcpu=cortex-m3
    -mthumb
    -specs=nano.specs
    -T${LINKER_SCRIPT}
    -Wl,--gc-sections
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/${TARGET}.map,--cref
)

# target_link_libraries places libraries after the object files to avoid
# conflicts between -lnosys and _exit/_close/_sbrk in Core/Src/syscalls.c.
# Keep the library order: c -> m -> nosys.
target_link_libraries(${TARGET} PRIVATE c m nosys)

set_target_properties(${TARGET} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    SUFFIX ".elf"
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
    # Keep GNU C extensions enabled because FIFO uses void pointer arithmetic.
    C_EXTENSIONS YES
    LINK_DEPENDS "${LINKER_SCRIPT}"
)

# ------------------------------------------------------------- post-processing --
# Generate HEX and BIN files from the ELF file.
set(FLASH_BIN "${CMAKE_CURRENT_BINARY_DIR}/${TARGET}.bin")
set(FLASH_HEX "${CMAKE_CURRENT_BINARY_DIR}/${TARGET}.hex")
add_custom_command(TARGET ${TARGET} POST_BUILD
    BYPRODUCTS "${FLASH_HEX}" "${FLASH_BIN}"
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:${TARGET}> "${FLASH_HEX}"
    COMMAND ${CMAKE_OBJCOPY} -O binary -S $<TARGET_FILE:${TARGET}> "${FLASH_BIN}"
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${TARGET}>
    COMMENT "Generating HEX/BIN and printing size"
    VERBATIM
)

# -------------------------------------------------------------------- flash --
# Uses st-flash from the stlink utilities.
set(FLASH_ADDRESS 0x08000000)

add_custom_target(flash
    COMMAND st-flash --connect-under-reset write "${FLASH_BIN}" ${FLASH_ADDRESS}
    DEPENDS ${TARGET}
    COMMENT "Flashing ${FLASH_BIN} to ${FLASH_ADDRESS}"
    VERBATIM
)

add_custom_target(erase
    COMMAND st-flash --connect-under-reset erase
    COMMENT "Erasing flash"
    VERBATIM
)

add_custom_target(ram
    COMMAND st-info --probe
    COMMENT "Probing ST-Link"
    VERBATIM
)
