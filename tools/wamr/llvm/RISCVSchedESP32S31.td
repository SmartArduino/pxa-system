// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// ESP32-S31 HP scalar core. Keep Espressif's original CPU as the control.
// Measured with tools/game-perf/s31_cpu, using uncompressed instructions,
// data in SRAM and independent chains to distinguish throughput from latency.
// Do not model PSRAM waits as a fixed load latency.
def PXA_S31Model : SchedMachineModel {
  let MicroOpBufferSize = 0;
  let IssueWidth = 1;
  let LoadLatency = 2;
  let MispredictPenalty = 3;
  let CompleteModel = false; // No timing assumptions for vendor/SIMD operations.
}

let SchedModel = PXA_S31Model in {
  let BufferSize = 0 in {
    def S31Integer : ProcResource<1>;
    def S31Memory : ProcResource<1>;
    def S31Branch : ProcResource<1>;
    def S31Multiply : ProcResource<1>;
    def S31Divide : ProcResource<1>;
    def S31FP : ProcResource<1>;
    def S31FPDivide : ProcResource<1>;
  }

  foreach W = [WriteIALU, WriteShiftImm, WriteShiftReg, WriteNop, WriteCSR,
               WriteSHXADD, WriteRotateImm, WriteRotateReg, WriteREV8,
               WriteCLZ, WriteCTZ, WriteCPOP, WriteORCB, WriteIMinMax,
               WriteSingleBit, WriteSingleBitImm, WriteBEXT, WriteBEXTI] in
    def : WriteRes<W, [S31Integer]>;
  foreach W = [WriteJmp, WriteJal, WriteJalr] in
    def : WriteRes<W, [S31Branch]>;
  foreach W = [WriteSTB, WriteSTH, WriteSTW, WriteFST32] in
    def : WriteRes<W, [S31Memory]>;
  let Latency = 2 in {
    foreach W = [WriteLDB, WriteLDH, WriteLDW, WriteFLD32] in
      def : WriteRes<W, [S31Memory]>;
    def : WriteRes<WriteIMul, [S31Multiply]>;
  }
  // DIVU is operand dependent. Use the dependent chain for latency and
  // independent quotient tests for the resource occupancy estimate.
  let Latency = 11, ReleaseAtCycles = [2] in
    foreach W = [WriteIDiv, WriteIRem] in
      def : WriteRes<W, [S31Divide]>;
  let Latency = 4 in {
    def : WriteRes<WriteFAdd32, [S31FP]>;
    def : WriteRes<WriteFMul32, [S31FP]>;
  }
  let Latency = 5 in def : WriteRes<WriteFMA32, [S31FP]>;
  let Latency = 6, ReleaseAtCycles = [6] in
    def : WriteRes<WriteFDiv32, [S31FPDivide]>;

  let Latency = 4 in
    foreach W = [WriteFCvtI32ToF32, WriteFCvtF32ToI32, WriteFClass32, WriteFCmp32,
                 WriteFMinMax32, WriteFSGNJ32, WriteFMovF32ToI32, WriteFMovI32ToF32] in
      def : WriteRes<W, [S31FP]>;
  let Latency = 6 in def : WriteRes<WriteFSqrt32, [S31FPDivide]>;
  let Latency = 3 in
    foreach W = [WriteAtomicW, WriteAtomicLDW, WriteAtomicSTW] in
      def : WriteRes<W, [S31Memory]>;

  foreach R = [ReadIALU, ReadShiftImm, ReadShiftReg, ReadCSR, ReadSHXADD,
               ReadRotateImm, ReadRotateReg, ReadREV8, ReadCLZ, ReadCTZ,
               ReadCPOP, ReadORCB, ReadIMinMax, ReadSingleBit, ReadSingleBitImm,
               ReadJmp, ReadJalr, ReadStoreData, ReadFStoreData, ReadMemBase,
               ReadFMemBase, ReadIMul, ReadIDiv, ReadIRem, ReadFAdd32,
               ReadFMul32, ReadFMA32, ReadFMA32Addend, ReadFDiv32, ReadFSqrt32,
               ReadFCvtI32ToF32, ReadFCvtF32ToI32, ReadFClass32, ReadFCmp32,
               ReadFMinMax32, ReadFSGNJ32, ReadFMovF32ToI32, ReadFMovI32ToF32,
               ReadAtomicWA, ReadAtomicWD, ReadAtomicLDW, ReadAtomicSTW] in
    def : ReadAdvance<R, 0>;

  let Unsupported = true in {
    foreach W = [WriteIALU32, WriteShiftImm32, WriteShiftReg32, WriteIDiv32,
                 WriteIRem32, WriteIMul32, WriteLDD, WriteSTD, WriteAtomicD,
                 WriteAtomicLDD, WriteAtomicSTD, WriteSHXADD32, WriteRotateImm32,
                 WriteRotateReg32, WriteCLZ32, WriteCTZ32, WriteCPOP32,
                 WriteFCvtI64ToF32, WriteFCvtF32ToI64] in
      def : WriteRes<W, []>;
    foreach R = [ReadIALU32, ReadShiftImm32, ReadShiftReg32, ReadIDiv32,
                 ReadIRem32, ReadIMul32, ReadAtomicDA, ReadAtomicDD, ReadAtomicLDD,
                 ReadAtomicSTD, ReadSHXADD32, ReadRotateImm32, ReadRotateReg32,
                 ReadCLZ32, ReadCTZ32, ReadCPOP32, ReadFCvtI64ToF32, ReadFCvtF32ToI64] in
      def : ReadAdvance<R, 0>;
  }
  defm : UnsupportedSchedSFB;
  defm : UnsupportedSchedD;
  defm : UnsupportedSchedV;
  defm : UnsupportedSchedZabha;
  defm : UnsupportedSchedZbc;
  defm : UnsupportedSchedZbkb;
  defm : UnsupportedSchedZbkx;
  defm : UnsupportedSchedZfa;
  defm : UnsupportedSchedZfhmin;
  defm : UnsupportedSchedZvk;
  defm : UnsupportedSchedXsf;
}

// Reorder physical-register dependencies and spill code after allocation.
// Keep the upstream CPU untouched for A/B comparisons.
def ESPRESSIF_ESP32S31_PXA : RISCVProcessorModel<"esp32s31-pxa", PXA_S31Model,
                                                ESPRESSIF_ESP32S31.Features,
                                                [TunePostRAScheduler]>;
