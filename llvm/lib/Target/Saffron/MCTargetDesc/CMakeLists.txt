add_llvm_component_library(LLVMSaffronDesc
  SaffronAsmBackend.cpp
  SaffronELFObjectWriter.cpp
  SaffronInstPrinter.cpp
  SaffronMCAsmInfo.cpp
  SaffronMCCodeEmitter.cpp
  SaffronMCTargetDesc.cpp

  LINK_COMPONENTS
  MC
  SaffronInfo
  Support
  TargetParser

  ADD_TO_COMPONENT
  Saffron
  )
