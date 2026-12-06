add_llvm_component_group(Saffron)

set(LLVM_TARGET_DEFINITIONS Saffron.td)

tablegen(LLVM SaffronGenAsmMatcher.inc -gen-asm-matcher)
tablegen(LLVM SaffronGenAsmWriter.inc -gen-asm-writer)
tablegen(LLVM SaffronGenDAGISel.inc -gen-dag-isel)
tablegen(LLVM SaffronGenDisassemblerTables.inc -gen-disassembler)
tablegen(LLVM SaffronGenInstrInfo.inc -gen-instr-info)
tablegen(LLVM SaffronGenMCCodeEmitter.inc -gen-emitter)
tablegen(LLVM SaffronGenRegisterInfo.inc -gen-register-info)
tablegen(LLVM SaffronGenSDNodeInfo.inc -gen-sd-node-info)
tablegen(LLVM SaffronGenSubtargetInfo.inc -gen-subtarget)

add_public_tablegen_target(SaffronCommonTableGen)

add_llvm_target(SaffronCodeGen
  SaffronAsmPrinter.cpp
  SaffronFrameLowering.cpp
  SaffronInstrInfo.cpp
  SaffronISelDAGToDAG.cpp
  SaffronISelLowering.cpp
  SaffronPacketizer.cpp
  SaffronRegisterInfo.cpp
  SaffronSelectionDAGInfo.cpp
  SaffronSubtarget.cpp
  SaffronTargetMachine.cpp

  LINK_COMPONENTS
  Analysis
  AsmPrinter
  CodeGen
  CodeGenTypes
  Core
  MC
  SaffronDesc
  SaffronInfo
  SelectionDAG
  Support
  Target
  TargetParser

  ADD_TO_COMPONENT
  Saffron
  )

add_subdirectory(AsmParser)
add_subdirectory(Disassembler)
add_subdirectory(MCTargetDesc)
add_subdirectory(TargetInfo)
