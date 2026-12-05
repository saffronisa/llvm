add_llvm_component_library(LLVMSaffronAsmParser
  SaffronAsmParser.cpp

  LINK_COMPONENTS
  MC
  MCParser
  SaffronDesc
  SaffronInfo
  Support

  ADD_TO_COMPONENT
  Saffron
  )
