cmake_minimum_required(VERSION 3.22)

#
# This file is generated only once,
# and is not re-generated if converter is called multiple times.
#
# User is free to modify the file as much as necessary.
#

# ============================================================
# 基础编译设置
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

enable_language(C ASM)

# 创建最终可执行目标
add_executable(${CMAKE_PROJECT_NAME})


# ============================================================
# STM32CubeMX生成的工程
# ============================================================

add_subdirectory(cmake/stm32cubemx)


# ============================================================
# 用户代码目录
# ============================================================

set(MYUSERS_DIR
        "${CMAKE_SOURCE_DIR}/Core/Myusers"
)

# 自动搜索Core/Myusers及其子目录中的源文件
file(GLOB_RECURSE MYUSERS_SOURCES
        CONFIGURE_DEPENDS

        "${MYUSERS_DIR}/*.c"
        "${MYUSERS_DIR}/*.cpp"
        "${MYUSERS_DIR}/*.cc"
        "${MYUSERS_DIR}/*.s"
        "${MYUSERS_DIR}/*.S"
)

target_sources(${CMAKE_PROJECT_NAME} PRIVATE
        ${MYUSERS_SOURCES}
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
        "${MYUSERS_DIR}"
)


# ============================================================
# CMSIS-DSP配置
# ============================================================

set(CMSIS_DSP_ROOT
        "${CMAKE_SOURCE_DIR}/Drivers/CMSIS/DSP"
)

set(CMSIS_DSP_INCLUDE_DIR
        "${CMSIS_DSP_ROOT}/Include"
)

set(CMSIS_CORE_INCLUDE_DIR
        "${CMAKE_SOURCE_DIR}/Drivers/CMSIS/Include"
)

#
# STM32H743：
# Cortex-M7
# fpv5-d16
# hard-float ABI
#
# 通常对应：
# libarm_cortexM7lfdp_math.a
#
set(CMSIS_DSP_LIBRARY
        "${CMSIS_DSP_ROOT}/Lib/GCC/libarm_cortexM7lfdp_math.a"
)

# 检查DSP头文件是否存在
if(NOT EXISTS "${CMSIS_DSP_INCLUDE_DIR}/arm_math.h")
    message(FATAL_ERROR
            "CMSIS-DSP header not found:\n"
            "${CMSIS_DSP_INCLUDE_DIR}/arm_math.h"
    )
endif()

# 检查DSP静态库是否存在
if(NOT EXISTS "${CMSIS_DSP_LIBRARY}")
    message(FATAL_ERROR
            "CMSIS-DSP library not found:\n"
            "${CMSIS_DSP_LIBRARY}\n"
            "Please check the actual library filename under:\n"
            "${CMSIS_DSP_ROOT}/Lib/GCC"
    )
endif()

# BEFORE保证优先使用Drivers/CMSIS/DSP/Include中的arm_math.h
target_include_directories(${CMAKE_PROJECT_NAME}
        BEFORE PRIVATE

        "${CMSIS_DSP_INCLUDE_DIR}"
        "${CMSIS_CORE_INCLUDE_DIR}"
)

target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
        ARM_MATH_CM7
        ARM_MATH_MATRIX_CHECK
        ARM_MATH_ROUNDING
        DISABLEFLOAT16
)


# ============================================================
# 浮点printf支持
# ============================================================

#
# 使用snprintf("%.1f", value)时需要启用newlib-nano浮点格式化。
#
target_link_options(${CMAKE_PROJECT_NAME} PRIVATE
        "-u"
        "_printf_float"
)


# ============================================================
# C++兼容处理
# ============================================================

# 使用cpp文件时，避免错误链接libob.a
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)


# ============================================================
# 链接库
# ============================================================

target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE
        stm32cubemx

        # CMSIS-DSP预编译库
        "${CMSIS_DSP_LIBRARY}"

        # sqrtf、cosf等数学函数
        m
)