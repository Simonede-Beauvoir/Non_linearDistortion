cmake_minimum_required(VERSION 3.22)

# ============================================================
# 基础工程设置
# ============================================================

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

set(CMAKE_PROJECT_NAME Non_linearDistortion)

set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

project(${CMAKE_PROJECT_NAME})

message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "C compiler: ${CMAKE_C_COMPILER}")

enable_language(C ASM)


# ============================================================
# 检查是否使用STM32交叉编译器
# ============================================================

if(NOT CMAKE_C_COMPILER MATCHES "arm-none-eabi-gcc")
    message(FATAL_ERROR
            "Wrong compiler detected:\n"
            "${CMAKE_C_COMPILER}\n\n"
            "This STM32 project must use arm-none-eabi-gcc.\n"
            "In CLion, select the STM32 Debug CMake preset instead of "
            "the cmake-build-debug-mingw profile."
    )
endif()


# ============================================================
# 创建最终程序目标
# ============================================================

add_executable(${CMAKE_PROJECT_NAME})


# ============================================================
# 用户代码
# ============================================================

set(MYUSERS_DIR
        "${CMAKE_SOURCE_DIR}/Core/Myusers"
)

file(GLOB_RECURSE MYUSERS_SOURCES
        CONFIGURE_DEPENDS

        "${MYUSERS_DIR}/*.c"
        "${MYUSERS_DIR}/*.s"
        "${MYUSERS_DIR}/*.S"
)


# ============================================================
# CubeMX生成的工程
# ============================================================

add_subdirectory(
        "${CMAKE_SOURCE_DIR}/cmake/stm32cubemx"
)


# ============================================================
# CMSIS-DSP路径
# ============================================================

set(CMSIS_DSP_ROOT
        "${CMAKE_SOURCE_DIR}/Drivers/CMSIS/DSP"
)

set(CMSIS_DSP_INCLUDE_DIR
        "${CMSIS_DSP_ROOT}/Include"
)

set(CMSIS_DSP_PRIVATE_INCLUDE_DIR
        "${CMSIS_DSP_ROOT}/PrivateInclude"
)

set(CMSIS_CORE_INCLUDE_DIR
        "${CMAKE_SOURCE_DIR}/Drivers/CMSIS/Include"
)


# ============================================================
# CMSIS-DSP需要编译的源码
#
# TransformFunctions.c：
# 包含RFFT、CFFT等变换函数实现
#
# CommonTables.c：
# 包含FFT旋转因子表、常量结构等
# ============================================================

set(CMSIS_DSP_SOURCES
        "${CMSIS_DSP_ROOT}/Source/TransformFunctions/TransformFunctions.c"
        "${CMSIS_DSP_ROOT}/Source/CommonTables/CommonTables.c"
)


# ============================================================
# 检查CMSIS-DSP文件是否存在
# ============================================================

if(NOT EXISTS "${CMSIS_DSP_INCLUDE_DIR}/arm_math.h")
    message(FATAL_ERROR
            "CMSIS-DSP header not found:\n"
            "${CMSIS_DSP_INCLUDE_DIR}/arm_math.h"
    )
endif()

if(NOT EXISTS "${CMSIS_DSP_PRIVATE_INCLUDE_DIR}")
    message(FATAL_ERROR
            "CMSIS-DSP PrivateInclude directory not found:\n"
            "${CMSIS_DSP_PRIVATE_INCLUDE_DIR}"
    )
endif()

foreach(DSP_SOURCE_FILE IN LISTS CMSIS_DSP_SOURCES)
    if(NOT EXISTS "${DSP_SOURCE_FILE}")
        message(FATAL_ERROR
                "CMSIS-DSP source file not found:\n"
                "${DSP_SOURCE_FILE}"
        )
    endif()
endforeach()


# ============================================================
# 将用户代码和DSP源码加入主工程
# ============================================================

target_sources(${CMAKE_PROJECT_NAME} PRIVATE
        ${MYUSERS_SOURCES}
        ${CMSIS_DSP_SOURCES}
)


# ============================================================
# 头文件路径
# ============================================================

target_include_directories(${CMAKE_PROJECT_NAME}
        BEFORE PRIVATE

        # 用户代码头文件
        "${MYUSERS_DIR}"

        # CMSIS-DSP公开头文件，如arm_math.h
        "${CMSIS_DSP_INCLUDE_DIR}"

        # CMSIS-DSP内部头文件
        "${CMSIS_DSP_PRIVATE_INCLUDE_DIR}"

        # Cortex-M7核心头文件，如core_cm7.h
        "${CMSIS_CORE_INCLUDE_DIR}"
)


# ============================================================
# 编译宏
# ============================================================

target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
        # STM32H743为Cortex-M7
        ARM_MATH_CM7

        # 不编译float16相关功能
        DISABLEFLOAT16
)


# ============================================================
# 单独优化CMSIS-DSP源码
#
# 主工程Debug模式通常是-O0，
# 4096点FFT在-O0下速度较慢。
# ============================================================

set_source_files_properties(
        ${CMSIS_DSP_SOURCES}

        PROPERTIES
        COMPILE_OPTIONS "-O3;-ffast-math"
)


# ============================================================
# snprintf浮点输出支持
#
# 用于：
# snprintf(buffer, sizeof(buffer), "%.1f%%", value);
# ============================================================

target_link_options(${CMAKE_PROJECT_NAME} PRIVATE
        "-u"
        "_printf_float"
)


# ============================================================
# 链接
# ============================================================

target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE


)