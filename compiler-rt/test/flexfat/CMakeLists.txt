set(FLEXFAT_LIT_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR})

set(FLEXFAT_TESTSUITES)
set(FLEXFAT_TEST_DEPS ${SANITIZER_COMMON_LIT_TEST_DEPS})
list(APPEND FLEXFAT_TEST_DEPS flexfat)

if(FLEXFAT_SIZES_CFG)
  set(FLEXFAT_CUSTOM_CONFIG_ENABLED "True")
else()
  set(FLEXFAT_CUSTOM_CONFIG_ENABLED "False")
endif()

foreach(arch ${FLEXFAT_SUPPORTED_ARCH})
  set(FLEXFAT_TEST_TARGET_ARCH ${arch})
  # get_test_cc_for_arch does not set the compiler on x86-64.
  set(FLEXFAT_TEST_TARGET_CC ${COMPILER_RT_TEST_COMPILER})
  get_test_cc_for_arch(${arch} _unused FLEXFAT_TEST_TARGET_CFLAGS)

  set(tbi_modes off)
  # Right-align mode does not support AArch64, and TBI requires it.
  set(right_align_modes False True)
  if(arch STREQUAL "aarch64")
    set(right_align_modes False)
    list(APPEND tbi_modes last-byte prior-byte)
    if(NOT FLEXFAT_SIZES_CFG)
      list(APPEND tbi_modes shadow packed-shadow)
    endif()
  endif()

  foreach(FLEXFAT_TEST_TBI ${tbi_modes})
    foreach(FLEXFAT_TEST_RIGHT_ALIGN ${right_align_modes})
      set(FLEXFAT_TEST_SUITE ${arch}-tbi-${FLEXFAT_TEST_TBI})
      if(FLEXFAT_TEST_RIGHT_ALIGN)
        string(APPEND FLEXFAT_TEST_SUITE -right-align)
      endif()
      set(site_dir ${CMAKE_CURRENT_BINARY_DIR}/${FLEXFAT_TEST_SUITE})
      configure_lit_site_cfg(
        ${CMAKE_CURRENT_SOURCE_DIR}/lit.site.cfg.py.in
        ${site_dir}/lit.site.cfg.py
        MAIN_CONFIG "${CMAKE_CURRENT_SOURCE_DIR}/lit.cfg.py"
      )
      list(APPEND FLEXFAT_TESTSUITES ${site_dir})
    endforeach()
  endforeach()
endforeach()

add_lit_testsuite(check-flexfat "Running FlexFat Sanitizer tests"
  ${FLEXFAT_TESTSUITES}
  DEPENDS ${FLEXFAT_TEST_DEPS}
)
set_target_properties(check-flexfat PROPERTIES FOLDER "Compiler-RT/Tests")
