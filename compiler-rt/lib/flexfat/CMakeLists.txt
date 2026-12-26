include_directories(..)

set(FLEXFAT_COMMON_DEFINITIONS)

#===------------------------------------------------------------------------===
# Custom size-class configuration (non-POW2 support)
#
# Set -DFLEXFAT_SIZES_CFG=/path/to/sizes.cfg at cmake time to enable.
# This builds the flexfat_config_gen host tool, runs it to produce
# flexfat_config_generated.h, and compiles the runtime with FLEXFAT_CUSTOM_CONFIG.
#===------------------------------------------------------------------------===
set(FLEXFAT_SIZES_CFG "" CACHE FILEPATH
  "Path to sizes.cfg for non-POW2 FlexFat size class generation. Empty = POW2-only mode.")

if(FLEXFAT_SIZES_CFG)
  include(FlexFatConfig.cmake)
  add_flexfat_generated_config(flexfat_config_generated)
  set(FLEXFAT_DEPS flexfat_config_generated)

  # Make the generated header visible to all sources in this directory.
  include_directories(${CMAKE_CURRENT_BINARY_DIR})

  # Activate the custom-config code paths in the runtime.
  list(APPEND FLEXFAT_COMMON_DEFINITIONS FLEXFAT_CUSTOM_CONFIG=1)

  message(STATUS "FlexFat: custom config enabled: ${FLEXFAT_SIZES_CFG}")
else()
  message(STATUS "FlexFat: using default POW2-only mode (no FLEXFAT_SIZES_CFG set)")
  set(FLEXFAT_DEPS)
endif()
set(FLEXFAT_SOURCES
  flexfat_rtl.cpp
  flexfat_interceptors.cpp
  flexfat_stack.cpp
)

set(FLEXFAT_HEADERS
  flexfat_allocator.h
  flexfat_lowfat_allocator.inc
  flexfat_config.h
  flexfat_layout.h
  flexfat_interface.h
)

set(FLEXFAT_CFLAGS ${SANITIZER_COMMON_CFLAGS})
append_rtti_flag(OFF FLEXFAT_CFLAGS)

# Static runtime library.
add_compiler_rt_component(flexfat)

if(COMPILER_RT_HAS_FLEXFAT)
  set(FLEXFAT_RUNTIME_ARGS
    SOURCES ${FLEXFAT_SOURCES}
    ADDITIONAL_HEADERS ${FLEXFAT_HEADERS}
    CFLAGS ${FLEXFAT_CFLAGS}
    DEPS ${FLEXFAT_DEPS}
    PARENT_TARGET flexfat)
  set(FLEXFAT_OBJECT_LIBS
    RTInterception
    RTSanitizerCommon
    RTSanitizerCommonLibc
    RTSanitizerCommonSymbolizer
    RTSanitizerCommonSymbolizerInternal)
  # Right-align mode does not support AArch64: see Clang's SanitizerArgs.cpp.
  # It cannot check interior frees, so it has a single runtime.
  set(FLEXFAT_RIGHT_ALIGN_ARCH ${FLEXFAT_SUPPORTED_ARCH})
  list(REMOVE_ITEM FLEXFAT_RIGHT_ALIGN_ARCH aarch64)
  if(FLEXFAT_RIGHT_ALIGN_ARCH)
    add_compiler_rt_runtime(clang_rt.flexfat_right_align
      STATIC
      ARCHS ${FLEXFAT_RIGHT_ALIGN_ARCH}
      OBJECT_LIBS ${FLEXFAT_OBJECT_LIBS}
      DEFS ${FLEXFAT_COMMON_DEFINITIONS} FLEXFAT_RIGHT_ALIGN=1
      ${FLEXFAT_RUNTIME_ARGS})
  endif()
  # Build every other runtime with and without the interior-free check.
  foreach(check_suffix "" _no_interior_free)
    set(defs ${FLEXFAT_COMMON_DEFINITIONS})
    if(NOT check_suffix)
      list(APPEND defs FLEXFAT_CHECK_INTERIOR_FREE=1)
    endif()
    add_compiler_rt_runtime(clang_rt.flexfat${check_suffix}
      STATIC
      ARCHS ${FLEXFAT_SUPPORTED_ARCH}
      OBJECT_LIBS ${FLEXFAT_OBJECT_LIBS}
      DEFS ${defs}
      ${FLEXFAT_RUNTIME_ARGS})
    if("aarch64" IN_LIST FLEXFAT_SUPPORTED_ARCH)
      # The unsuffixed TBI runtime implements direct shadow storage.
      set(FLEXFAT_TBI_VARIANTS _last_byte _prior_byte)
      if(NOT FLEXFAT_SIZES_CFG)
        list(APPEND FLEXFAT_TBI_VARIANTS _shadow _packed_shadow)
      endif()
      foreach(variant ${FLEXFAT_TBI_VARIANTS})
        string(TOUPPER "FLEXFAT_TBI${variant}=1" storage)
        string(REGEX REPLACE "^_shadow$" "" suffix "${variant}")
        add_compiler_rt_runtime(clang_rt.flexfat_tbi${suffix}${check_suffix}
          STATIC
          ARCHS aarch64
          OBJECT_LIBS ${FLEXFAT_OBJECT_LIBS}
          DEFS ${defs} FLEXFAT_TEMPORAL_TBI=1 ${storage}
          ${FLEXFAT_RUNTIME_ARGS})
      endforeach()
    endif()
  endforeach()
endif()
