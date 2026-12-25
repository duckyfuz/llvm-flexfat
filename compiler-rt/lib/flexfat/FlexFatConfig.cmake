# Shared by the runtime and the LLVM pass, which are configured separately.
#
# Generate flexfat_config_generated.h from FLEXFAT_SIZES_CFG in the current
# binary directory, and add <target> to drive it. The generator is compiled
# directly with CMAKE_C_COMPILER rather than add_executable so that it is never
# cross-compiled.
set(FLEXFAT_CONFIG_DIR ${CMAKE_CURRENT_LIST_DIR})

function(add_flexfat_generated_config target)
  set(src ${FLEXFAT_CONFIG_DIR}/tools/flexfat_config_gen.c)
  set(bin ${CMAKE_CURRENT_BINARY_DIR}/flexfat_config_gen${CMAKE_EXECUTABLE_SUFFIX})
  set(header ${CMAKE_CURRENT_BINARY_DIR}/flexfat_config_generated.h)
  add_custom_command(
    OUTPUT ${bin}
    COMMAND ${CMAKE_C_COMPILER} -std=c11 -O2 ${src} -o ${bin}
    DEPENDS ${src} ${FLEXFAT_CONFIG_DIR}/flexfat_layout.h
    COMMENT "Compiling flexfat_config_gen host tool"
    VERBATIM)
  add_custom_command(
    OUTPUT ${header}
    COMMAND ${bin} ${FLEXFAT_SIZES_CFG} ${header}
    DEPENDS ${bin} ${FLEXFAT_SIZES_CFG}
    COMMENT "Generating FlexFat size tables from ${FLEXFAT_SIZES_CFG}"
    VERBATIM)
  add_custom_target(${target} DEPENDS ${header})
endfunction()
