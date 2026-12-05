add_llvm_component_library(LLVMSaffronDisassembler
  SaffronDisassembler.cpp

  LINK_COMPONENTS
  MC
  MCDisassembler
  SaffronDesc
  SaffronInfo
  Support

  ADD_TO_COMPONENT
  Saffron
  )
