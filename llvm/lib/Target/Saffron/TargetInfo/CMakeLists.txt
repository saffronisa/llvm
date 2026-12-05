add_llvm_component_library(LLVMSaffronInfo
  SaffronTargetInfo.cpp

  LINK_COMPONENTS
  MC
  Support

  ADD_TO_COMPONENT
  Saffron
  )
