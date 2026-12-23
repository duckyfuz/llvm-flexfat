include(${LLVM_MAIN_SRC_DIR}/../compiler-rt/lib/flexfat/FlexFatConfig.cmake)
set_property(SOURCE FlexFatSanitizer.cpp APPEND PROPERTY INCLUDE_DIRECTORIES
  ${LLVM_MAIN_SRC_DIR}/../compiler-rt/lib)

if(FLEXFAT_SIZES_CFG)
  # Runtimes build after LLVM, so the pass needs its own copy of the header.
  add_flexfat_generated_config(flexfat_pass_config)
  add_dependencies(LLVMInstrumentation flexfat_pass_config)
  set_property(SOURCE FlexFatSanitizer.cpp APPEND PROPERTY
    COMPILE_DEFINITIONS FLEXFAT_CUSTOM_CONFIG=1)
  set_property(SOURCE FlexFatSanitizer.cpp APPEND PROPERTY
    OBJECT_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/flexfat_config_generated.h)
  target_include_directories(LLVMInstrumentation PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
endif()
