add_llvm_component_group(Saffron)

set(LLVM_TARGET_DEFINITIONS Saffron.td)

tablegen(LLVM SaffronGenAsmMatcher.inc -gen-asm-matcher)
tablegen(LLVM SaffronGenAsmWriter.inc -gen-asm-writer)
tablegen(LLVM SaffronGenDisassemblerTables.inc -gen-disassembler)
tablegen(LLVM SaffronGenInstrInfo.inc -gen-instr-info)
tablegen(LLVM SaffronGenMCCodeEmitter.inc -gen-emitter)
tablegen(LLVM SaffronGenRegisterInfo.inc -gen-register-info)
tablegen(LLVM SaffronGenSubtargetInfo.inc -gen-subtarget)

add_public_tablegen_target(SaffronCommonTableGen)

# Code generation is not implemented yet (M3). The CodeGen library only
# provides LLVMInitializeSaffronTarget so that tools which initialise every
# configured target still link.
add_llvm_target(SaffronCodeGen
  SaffronTargetMachine.cpp

  LINK_COMPONENTS
  MC
  SaffronDesc
  SaffronInfo
  Support

  ADD_TO_COMPONENT
  Saffron
  )

add_subdirectory(AsmParser)
add_subdirectory(Disassembler)
add_subdirectory(MCTargetDesc)
add_subdirectory(TargetInfo)
