#ifdef RNRR_SOM_SPU2
#include "../spu2/spu2_som.h"
#endif
#include "../sc_static_apu.h"
#ifdef RNRR_SMP_RAPIDO
/* v4h: os acessos do SPC700 em linha no corpo de cada opcode (eram chamadas) */
#ifdef RNRR_SMP_POR_PC
#define SMP_EM_LINHA   /* v4i: os corpos por endereco (outros arquivos) chamam os acessos */
#else
#define SMP_EM_LINHA alwaysinline
#endif
alwaysinline void SMP::tick() { clock++; ciclos++; }
alwaysinline void SMP::tick(unsigned clocks) { clock += clocks; ciclos += clocks; }
void SMP::timers_em_dia() {
  const uint32 n = ciclos - ciclos_timers;
  ciclos_timers = ciclos;
  if (!n) return;
  timer0.avanca(n); timer1.avanca(n); timer2.avanca(n);
}
#else
#define SMP_EM_LINHA
void SMP::timers_em_dia() {}
void SMP::tick() {
  timer0.tick();
  timer1.tick();
  timer2.tick();

  clock++;
  sc_static_sdsp_advance(1u);
}

void SMP::tick(unsigned clocks) {
  timer0.tick(clocks);
  timer1.tick(clocks);
  timer2.tick(clocks);

  clock += clocks;
  sc_static_sdsp_advance(clocks);
}
#endif

SMP_EM_LINHA void SMP::op_io() {
  tick();
}

SMP_EM_LINHA void SMP::op_io(unsigned clocks) {
  tick(clocks);
}

SMP_EM_LINHA uint8 SMP::op_read(uint16 addr) {
  tick();
  if((addr & 0xfff0) == 0x00f0) return mmio_read(addr);
  if(addr >= 0xffc0 && status.iplrom_enable) return iplrom[addr & 0x3f];
#ifdef RNRR_SMP_RAPIDO
  return apuram[addr];
#endif
  if(!aram_is_known(addr)) {
    sc_aot_fail(5u,current_static_pc,(uint8)(addr>>8u),(uint8)addr);
    return 0;
  }
  return apuram[addr];
}

SMP_EM_LINHA void SMP::op_read_discard(uint16 addr) {
  tick();
  if((addr & 0xfff0u) == 0x00f0u) (void)mmio_read(addr);
}

SMP_EM_LINHA void SMP::op_write(uint16 addr, uint8 data) {
  tick();
#ifdef RNRR_SMP_RAPIDO
  /* v4h: a funcao de rastreio so quando ela faz algo (barreira no codigo ou rastreio ligado) */
  if(((sc_programa_iniciado && (sc_codigo_bitmap[addr >> 3] & (uint8)(1u << (addr & 7u)))) || sc_rastreio_aram) &&
     !sc_static_apu_trace_aram_write_event(addr,data)) {
#else
  if(!sc_static_apu_trace_aram_write_event(addr,data)) {
#endif
    sc_aot_fail(4u,regs.pc,0xffu,data);
    return;
  }
  if((addr & 0xfff0) == 0x00f0) mmio_write(addr, data);
  apuram[addr] = data;
#ifdef RNRR_SOM_SPU2
  spu2_som_aram_escrita(addr);   /* v4a: a amostra que o SPC700 escreve enquanto toca fica no EE */
#endif
#ifndef RNRR_SMP_RAPIDO
  mark_aram_known(addr);
#endif
}

SMP_EM_LINHA uint8 SMP::op_readstack()
{
  tick();
  const uint16 addr=(uint16)(0x0100 | ++regs.sp);
#ifdef RNRR_SMP_RAPIDO
  return apuram[addr];
#endif
  if(!aram_is_known(addr)) { sc_aot_fail(5u,current_static_pc,(uint8)(addr>>8u),(uint8)addr); return 0; }
  return apuram[addr];
}

SMP_EM_LINHA void SMP::op_writestack(uint8 data)
{
  tick();
  const uint16 addr=(uint16)(0x0100 | regs.sp);
#ifdef RNRR_SMP_RAPIDO
  if(!((sc_programa_iniciado && (sc_codigo_bitmap[addr >> 3] & (uint8)(1u << (addr & 7u)))) || sc_rastreio_aram) ||
     sc_static_apu_trace_aram_write_event(addr,data)) { apuram[addr]=data; mark_aram_known(addr); }
#else
  if(sc_static_apu_trace_aram_write_event(addr,data)) { apuram[addr]=data; mark_aram_known(addr); }
#endif
  else {
    sc_aot_fail(4u,regs.pc,0xffu,data);
  }
  regs.sp--;
}

void SMP::op_step() {
  #define op_readpc() op_read(regs.pc++)
  #define op_readdp(addr) op_read((regs.p.p << 8) + ((addr) & 0xff))
  #define op_writedp(addr, data) op_write((regs.p.p << 8) + ((addr) & 0xff), data)
  #define op_readaddr(addr) op_read(addr)
  #define op_writeaddr(addr, data) op_write(addr, data)

  if(opcode_cycle == 0)
  {
    const uint16 opcode_pc = regs.pc;
    ++instruction_count;
#ifdef RNRR_PERFIL_SPC
    ::g_perfil_spc[opcode_pc]++;   /* PC: perfil por endereco do SPC700 (bench_pc.c) */
#endif
    current_static_pc=opcode_pc;
    guard_byte = op_readpc();
#ifdef RNRR_SMP_RAPIDO
    /* v3q: sem rastreio de instrucao, so marca a instrucao atual (o mesmo que a funcao faz) */
    if(sc_rastreio_instrucao) sc_static_apu_trace_instruction_event(opcode_pc, guard_byte);
    else { sc_pc_atual = opcode_pc; if(opcode_pc == SC_PROGRAMA_INICIO) sc_programa_iniciado = 1u; }
    if(aot_val[opcode_pc] == (uint16)(0x100u | guard_byte)) ++sc_aot_instructions;
    else {
      if(!sc_aot_prepare(opcode_pc, guard_byte)) return;
      aot_val[opcode_pc] = (uint16)(0x100u | guard_byte);
    }
#else
    sc_static_apu_trace_instruction_event(opcode_pc, guard_byte);
    if(!sc_aot_prepare(opcode_pc, guard_byte)) return;
#endif
  }
#ifdef RNRR_SMP_POR_PC
  switch(current_static_pc>>8u) {
    #include "smp_exact_index.inc"
  }
#else
  /* PS2: um switch pelo opcode (101 casos) no lugar de um corpo por endereco (1.629,
   * ~290 KB): os corpos de cada opcode sao identicos em todos os enderecos (conferido
   * pelo testes/gerar_smp_por_opcode.py) e o opcode de cada endereco ja foi conferido
   * pelo sc_aot_prepare acima. Cabe no cache de instrucoes do EE. */
  #define op_readdp_discard(addr) op_read_discard((uint16)((regs.p.p << 8) + ((addr) & 0xff)))
  #define op_readaddr_discard(addr) op_read_discard((uint16)(addr))
  switch(guard_byte) {
    #include "smp_por_opcode.inc"
  }
  #undef op_readdp_discard
  #undef op_readaddr_discard
#endif
}
