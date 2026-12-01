/* laco.cpp - PS2 v4i: o SPC700 em laco com o estado em variaveis locais (incluido pelo smp.cpp).
 *
 * O op_step interpreta uma instrucao (ou um pedaco dela) por chamada e passa tudo pela
 * memoria do objeto: registradores, clock, ciclos e os contadores de 64 bits a cada acesso
 * (~150 ciclos do EE por instrucao do SPC700). Aqui o mesmo corpo de cada opcode
 * (smp_laco.inc, gerado dos corpos da base com os passos dos opcodes de varios passos em
 * seguida, testes/gerar_smp_por_opcode.py) roda dentro de um laco com os
 * registradores, rd/wr/dp/sp/ya/bit, o opcode_cycle e os ciclos em variaveis locais. Os
 * ciclos sao guardados (clock e ciclos do objeto) antes de todo acesso que olha o tempo ou
 * pode parar o som: registradores $F0-$FF (DSP, portas, temporizadores) e a funcao da
 * barreira de escrita no codigo. Fica igual ao op_step:
 *  - a mesma parada do enter: uma instrucao (ou um passo de um opcode de varios passos,
 *    opcode_cycle) so comeca com clock < 0; parando no meio de um opcode de varios passos,
 *    o estado volta ao objeto e o op_step faz o resto na proxima sincronizacao;
 *  - a mesma conferencia do opcode de cada endereco (aot_val; sem ela, o op_step prepara);
 *  - o laco ocioso (0457) volta para o enter, que tenta o rnrr_ocioso como antes; o mesmo se
 *    um opcode de varios passos chega em 0457 no meio (o enter faria a mesma tentativa);
 *  - com rastreio ligado nao entra (o op_step chama as funcoes de rastreio).
 * -DRNRR_SEM_SMP_LACO desliga (e o -DRNRR_SMP_POR_PC, que volta ao despacho por endereco). */
#if defined(RNRR_SMP_RAPIDO) && !defined(RNRR_SEM_SMP_LACO) && !defined(RNRR_SMP_POR_PC)
#define RNRR_SMP_LACO 1

static alwaysinline unsigned rl_io_n() { return 1u; }
static alwaysinline unsigned rl_io_n(unsigned c) { return c; }

/* as mesmas contas do algorithms.cpp com as flags locais */
static alwaysinline uint8 rl_adc(SMP::Flags &p, uint8 x, uint8 y) {
  int r = x + y + p.c;
  p.n = r & 0x80; p.v = ~(x ^ y) & (x ^ r) & 0x80; p.h = (x ^ y ^ r) & 0x10;
  p.z = (uint8)r == 0; p.c = r > 0xff;
  return r;
}
static alwaysinline uint16 rl_addw(SMP::Flags &p, uint16 x, uint16 y) {
  uint16 r;
  p.c = 0;
  r  = rl_adc(p, x, y);
  r |= rl_adc(p, x >> 8, y >> 8) << 8;
  p.z = r == 0;
  return r;
}
static alwaysinline uint8 rl_and(SMP::Flags &p, uint8 x, uint8 y) { x &= y; p.n = x & 0x80; p.z = x == 0; return x; }
static alwaysinline uint8 rl_cmp(SMP::Flags &p, uint8 x, uint8 y) {
  int r = x - y;
  p.n = r & 0x80; p.z = (uint8)r == 0; p.c = r >= 0;
  return x;
}
static alwaysinline uint16 rl_cmpw(SMP::Flags &p, uint16 x, uint16 y) {
  int r = x - y;
  p.n = r & 0x8000; p.z = (uint16)r == 0; p.c = r >= 0;
  return x;
}
static alwaysinline uint8 rl_eor(SMP::Flags &p, uint8 x, uint8 y) { x ^= y; p.n = x & 0x80; p.z = x == 0; return x; }
static alwaysinline uint8 rl_or(SMP::Flags &p, uint8 x, uint8 y) { x |= y; p.n = x & 0x80; p.z = x == 0; return x; }
static alwaysinline uint8 rl_sbc(SMP::Flags &p, uint8 x, uint8 y) {
  int r = x - y - !p.c;
  p.n = r & 0x80; p.v = (x ^ y) & (x ^ r) & 0x80; p.h = !((x ^ y ^ r) & 0x10);
  p.z = (uint8)r == 0; p.c = r >= 0;
  return r;
}
static alwaysinline uint16 rl_subw(SMP::Flags &p, uint16 x, uint16 y) {
  uint16 r;
  p.c = 1;
  r  = rl_sbc(p, x, y);
  r |= rl_sbc(p, x >> 8, y >> 8) << 8;
  p.z = r == 0;
  return r;
}
static alwaysinline uint8 rl_inc(SMP::Flags &p, uint8 x) { x++; p.n = x & 0x80; p.z = x == 0; return x; }
static alwaysinline uint8 rl_dec(SMP::Flags &p, uint8 x) { x--; p.n = x & 0x80; p.z = x == 0; return x; }
static alwaysinline uint8 rl_asl(SMP::Flags &p, uint8 x) { p.c = x & 0x80; x <<= 1; p.n = x & 0x80; p.z = x == 0; return x; }
static alwaysinline uint8 rl_lsr(SMP::Flags &p, uint8 x) { p.c = x & 0x01; x >>= 1; p.n = x & 0x80; p.z = x == 0; return x; }
static alwaysinline uint8 rl_rol(SMP::Flags &p, uint8 x) {
  unsigned carry = (unsigned)p.c;
  p.c = x & 0x80; x = (x << 1) | carry; p.n = x & 0x80; p.z = x == 0;
  return x;
}
static alwaysinline uint8 rl_ror(SMP::Flags &p, uint8 x) {
  unsigned carry = (unsigned)p.c << 7;
  p.c = x & 0x01; x = carry | (x >> 1); p.n = x & 0x80; p.z = x == 0;
  return x;
}

/* barreira de escrita como no op_write/op_writestack */
#ifndef RL_MINIMO
#define RL_MINIMO 16u   /* ciclos do SPC700 ate o fim da sincronizacao para valer o laco */
#endif
#define RL_BARREIRA(a_) ((sc_programa_iniciado && (sc_codigo_bitmap[(a_) >> 3] & (uint8)(1u << ((a_) & 7u)))) || sc_rastreio_aram)
#define RL_EM_DIA() do { clock += (int32)cic; ciclos += cic; cic = 0u; } while (0)
#ifdef RNRR_SOM_SPU2
#define RL_SPU2(a_) spu2_som_aram_escrita(a_)
#else
#define RL_SPU2(a_) ((void)0)
#endif

#ifdef RNRR_CONTA_LACO
/* PC: quantas instrucoes o laco fez e quantas chamadas (impresso no fim do programa;
 * o <cstdio> vem do smp.cpp) */
static struct ContaLaco { unsigned long long instr = 0, chamadas = 0, vazias = 0, meio = 0, faixa[6] = {0};
  ~ContaLaco() { std::fprintf(stderr, "laco do SPC700: %llu instrucoes em %llu chamadas (%llu vazias, %llu paradas no meio de um opcode)\n",
                              instr, chamadas, vazias, meio);
                 std::fprintf(stderr, "  chamadas por instrucoes feitas: 1 %llu, 2-3 %llu, 4-7 %llu, 8-15 %llu, 16-63 %llu, 64+ %llu\n",
                              faixa[0], faixa[1], faixa[2], faixa[3], faixa[4], faixa[5]); } } g_conta_laco;
#define RL_CONTA_MEIO() (g_conta_laco.meio++)
#else
#define RL_CONTA_MEIO() ((void)0)
#endif

bool SMP::rnrr_laco() {
  /* com pouco tempo ate o fim da sincronizacao (a troca de bytes com o 65816, uma porta
   * por vez) o op_step sai mais barato que guardar e devolver o estado */
  if (clock > -(int32)RL_MINIMO || opcode_cycle || sc_rastreio_instrucao || sc_rastreio_aram || sc_aot_failed_value) return false;
  Regs regs = this->regs;
  uint16 rd = this->rd, wr = this->wr, dp = this->dp, sp = this->sp, ya = this->ya, bit = this->bit;
  unsigned opcode_cycle = 0u;
  uint16 current_static_pc = this->current_static_pc;
  uint8 guard_byte = this->guard_byte;
  uint8 *const ram = apuram;
  uint32 cic = 0u, feitas = 0u;
  (void)wr; (void)bit;

#undef op_readpc
#undef op_readdp
#undef op_writedp
#undef op_readaddr
#undef op_writeaddr
#define RL_LE(addr_) ({ const uint16 a_ = (uint16)(addr_); uint8 v_; cic++; \
    if ((a_ & 0xfff0u) == 0x00f0u) { RL_EM_DIA(); v_ = (uint8)mmio_read(a_); } \
    else if (a_ >= 0xffc0u && status.iplrom_enable) v_ = iplrom[a_ & 0x3f]; \
    else v_ = ram[a_]; \
    v_; })
#define RL_LE_DESCARTA(addr_) ({ const uint16 a_ = (uint16)(addr_); cic++; \
    if ((a_ & 0xfff0u) == 0x00f0u) { RL_EM_DIA(); (void)mmio_read(a_); } (void)0; })
#define RL_ESCREVE(addr_, data_) ({ const uint16 a_ = (uint16)(addr_); const uint8 d_ = (uint8)(data_); int ok_ = 1; cic++; \
    if (RL_BARREIRA(a_)) { RL_EM_DIA(); \
      if (!sc_static_apu_trace_aram_write_event(a_, d_)) { sc_aot_fail(4u, regs.pc, 0xffu, d_); ok_ = 0; } } \
    if (ok_) { if ((a_ & 0xfff0u) == 0x00f0u) { RL_EM_DIA(); mmio_write(a_, d_); } \
      ram[a_] = d_; RL_SPU2(a_); } \
    (void)0; })
#define op_readpc() RL_LE(regs.pc++)
#define op_readdp(addr) RL_LE((regs.p.p << 8) + ((addr) & 0xff))
#define op_writedp(addr, data) RL_ESCREVE((regs.p.p << 8) + ((addr) & 0xff), data)
#define op_readaddr(addr) RL_LE(addr)
#define op_writeaddr(addr, data) RL_ESCREVE(addr, data)
#define op_readdp_discard(addr) RL_LE_DESCARTA((uint16)((regs.p.p << 8) + ((addr) & 0xff)))
#define op_readaddr_discard(addr) RL_LE_DESCARTA((uint16)(addr))
#define op_io(...) ((void)(cic += rl_io_n(__VA_ARGS__)))
#define op_readstack() ({ cic++; regs.sp++; ram[(uint16)(0x0100u | regs.sp)]; })
#define op_writestack(data_) ({ const uint8 d_ = (uint8)(data_); const uint16 a_ = (uint16)(0x0100u | regs.sp); cic++; \
    if (!RL_BARREIRA(a_)) { ram[a_] = d_; mark_aram_known(a_); } \
    else { RL_EM_DIA(); \
      if (sc_static_apu_trace_aram_write_event(a_, d_)) { ram[a_] = d_; mark_aram_known(a_); } \
      else sc_aot_fail(4u, regs.pc, 0xffu, d_); } \
    regs.sp--; (void)0; })
#define op_adc(x, y) rl_adc(regs.p, x, y)
#define op_addw(x, y) rl_addw(regs.p, x, y)
#define op_and(x, y) rl_and(regs.p, x, y)
#define op_cmp(x, y) rl_cmp(regs.p, x, y)
#define op_cmpw(x, y) rl_cmpw(regs.p, x, y)
#define op_eor(x, y) rl_eor(regs.p, x, y)
#define op_or(x, y) rl_or(regs.p, x, y)
#define op_sbc(x, y) rl_sbc(regs.p, x, y)
#define op_subw(x, y) rl_subw(regs.p, x, y)
#define op_inc(x) rl_inc(regs.p, x)
#define op_dec(x) rl_dec(regs.p, x)
#define op_asl(x) rl_asl(regs.p, x)
#define op_lsr(x) rl_lsr(regs.p, x)
#define op_rol(x) rl_rol(regs.p, x)
#define op_ror(x) rl_ror(regs.p, x)
/* entre dois passos de um opcode de varios passos, a parada do enter: no fim da sincronizacao
 * (ou com o som parado) e no laco ocioso (o enter tenta o
 * rnrr_ocioso em 0457 mesmo no meio de um opcode); o op_step faz o resto como antes */
#define RL_PASSO(n_) do { if (clock + (int32)cic >= 0 || regs.pc == 0x0457u || sc_aot_failed_value) { opcode_cycle = (n_); RL_CONTA_MEIO(); goto meio; } } while (0)

  for (;;) {
    const uint16 pc0 = regs.pc;
    uint8 op;
    if (clock + (int32)cic >= 0) break;                 /* fim da sincronizacao, como no enter */
    if (feitas && pc0 == 0x0457u) break;                /* laco ocioso: o enter tenta o rnrr_ocioso */
    if ((pc0 & 0xfff0u) == 0x00f0u) break;              /* opcode num registrador: pelo op_step */
    op = (pc0 >= 0xffc0u && status.iplrom_enable) ? iplrom[pc0 & 0x3f] : ram[pc0];
    if (aot_val[pc0] != (uint16)(0x100u | op)) break;   /* ainda nao conferido: o op_step prepara */
    cic++; regs.pc++;                                   /* o op_readpc do opcode */
    feitas++;
#ifdef RNRR_PERFIL_SPC
    ::g_perfil_spc[pc0]++;
#endif
    current_static_pc = pc0; guard_byte = op;
    sc_pc_atual = pc0; if (pc0 == SC_PROGRAMA_INICIO) sc_programa_iniciado = 1u;
    switch (op) {
/* um corpo que chame o acesso do objeto direto (clock/regs do objeto atrasados aqui) nao compila */
#define op_read(...) RL_PROIBIDO_op_read
#define op_write(...) RL_PROIBIDO_op_write
#define op_read_discard(...) RL_PROIBIDO_op_read_discard
#define tick(...) RL_PROIBIDO_tick
      #include "smp_laco.inc"
#undef op_read
#undef op_write
#undef op_read_discard
#undef tick
    }
    if (sc_aot_failed_value) break;
  }
meio:   /* o RL_PASSO vem para ca parando entre dois passos de um opcode */

#undef op_readpc
#undef op_readdp
#undef op_writedp
#undef op_readaddr
#undef op_writeaddr
#undef op_readdp_discard
#undef op_readaddr_discard
#undef op_io
#undef op_readstack
#undef op_writestack
#undef op_adc
#undef op_addw
#undef op_and
#undef op_cmp
#undef op_cmpw
#undef op_eor
#undef op_or
#undef op_sbc
#undef op_subw
#undef op_inc
#undef op_dec
#undef op_asl
#undef op_lsr
#undef op_rol
#undef op_ror
#undef RL_PASSO
#undef RL_CONTA_MEIO
#undef RL_LE
#undef RL_LE_DESCARTA
#undef RL_ESCREVE

  RL_EM_DIA();
  this->regs = regs;
  this->rd = rd; this->wr = wr; this->dp = dp; this->sp = sp; this->ya = ya; this->bit = bit;
  this->opcode_cycle = opcode_cycle;
  this->current_static_pc = current_static_pc;
  this->guard_byte = guard_byte;
  instruction_count += feitas;
  sc_aot_instructions += feitas;
#ifdef RNRR_CONTA_LACO
  g_conta_laco.instr += feitas; g_conta_laco.chamadas++; if (!feitas) g_conta_laco.vazias++;
  else g_conta_laco.faixa[feitas < 2 ? 0 : feitas < 4 ? 1 : feitas < 8 ? 2 : feitas < 16 ? 3 : feitas < 64 ? 4 : 5]++;
#endif
  return feitas != 0u;
}
#undef RL_BARREIRA
#undef RL_EM_DIA
#undef RL_SPU2
#endif
