/* ocioso.cpp - PS2 v3m: o laco ocioso do driver de som em C (incluido pelo smp.cpp).
 *
 * Na corrida, ~65% das instrucoes do SPC700 sao o laco principal do driver esperando o
 * 65816 (perfil por endereco, -DRNRR_PERFIL_SPC no bench do PC):
 *   0457 MOV X,SP / CMP X,#$12 / BCC / INC X / BNE / CALL $0580
 *   0580 CALL $05C8 -> 05C8 MOV X,$F4 / BEQ $0616 -> 0616 CLRC / RET
 *   0583 MOV A,$F6 / MOV Y,A / AND A,#$C0 / CMP A,$D1 / BNE $05A5 -> 05A5 CLRC / RET
 *   0462 MOV A,$0344 / CLRC / ADC A,$FF / MOV $0344,A / CMP A,#$04 / BCC $0457
 * Uma volta inteira sem comando do 65816 (porta 0 = 0 e porta 2 sem a troca de $D1) e feita
 * aqui com as mesmas leituras (mmio_read, na mesma contagem de ciclos: o T2OUT e lido no
 * 70o ciclo da volta), as mesmas escritas (pilha e $0344), os mesmos ciclos e o mesmo estado
 * no fim. So entra se a volta inteira couber antes do fim da sincronizacao (clock < 0 no
 * comeco de cada instrucao, como no enter) e se o codigo na ARAM for o esperado. Com
 * comando nas portas, o laco segue pelas instrucoes de sempre.
 * -DRNRR_SEM_SMP_OCIOSO desliga. */
#if defined(RNRR_SMP_RAPIDO) && !defined(RNRR_SEM_SMP_OCIOSO)
#define RNRR_SMP_OCIOSO 1

/* O codigo do laco (bytes da listagem do driver carregado). */
static bool rnrr_ocioso_codigo(const uint8 *ram) {
  static const uint8 a[] = {0x9D, 0xC8, 0x12, 0x90, 0x2D, 0x3D, 0xD0, 0x2A, 0x3F, 0x80, 0x05,
                            0xE5, 0x44, 0x03, 0x60, 0x84, 0xFF, 0xC5, 0x44, 0x03, 0x68, 0x04, 0x90, 0xE8};
  static const uint8 b[] = {0x3F, 0xC8, 0x05, 0xE4, 0xF6, 0xFD, 0x28, 0xC0, 0x64, 0xD1, 0xD0, 0x19};
  static const uint8 c[] = {0x60, 0x6F};                        /* 05A5 e 0616 */
  static const uint8 d[] = {0xF8, 0xF4, 0xF0, 0x4A};            /* 05C8 */
  for (unsigned i = 0; i < sizeof(a); i++) if (ram[0x0457u + i] != a[i]) return false;
  for (unsigned i = 0; i < sizeof(b); i++) if (ram[0x0580u + i] != b[i]) return false;
  for (unsigned i = 0; i < 2u; i++) if (ram[0x05A5u + i] != c[i] || ram[0x0616u + i] != c[i]) return false;
  for (unsigned i = 0; i < sizeof(d); i++) if (ram[0x05C8u + i] != d[i]) return false;
  return true;
}

/* Escrita na pilha como o op_writestack (sem o tick). */
#define RNRR_EMPILHA(v) do { const uint16 e_ = (uint16)(0x0100u | regs.sp); const uint8 d_ = (uint8)(v); \
  if (sc_static_apu_trace_aram_write_event(e_, d_)) { apuram[e_] = d_; mark_aram_known(e_); } \
  else sc_aot_fail(4u, regs.pc, 0xffu, d_); regs.sp--; } while (0)

/* Devolve true se fez pelo menos uma volta (o PC fica em 0457, ou em 046F na saida). */
bool SMP::rnrr_ocioso() {
  enum { VOLTA = 81, ANTES_T2 = 70, INSTR = 24 };
  static const uint16 pcs[INSTR] = {0x0457, 0x0458, 0x045A, 0x045C, 0x045D, 0x045F, 0x0580, 0x05C8, 0x05CA, 0x0616,
                                      0x0617, 0x0583, 0x0585, 0x0586, 0x0588, 0x058A, 0x05A5, 0x05A6, 0x0462, 0x0465,
                                      0x0466, 0x0468, 0x046B, 0x046D};
  unsigned voltas = 0;
  /* primeiro o barato: tempo, pilha, portas (nao mudam dentro do enter; $D1 so muda no comando) */
  if (clock + VOLTA >= 0 || regs.p.p || regs.sp != 0xFFu || cpu.port_read(0) != 0u ||
      (uint8)(cpu.port_read(2) & 0xC0u) == apuram[0x00D1u] || sc_aot_failed_value) return false;
  if (sc_static_apu_trace_ligado() || !rnrr_ocioso_codigo(apuram)) return false;
  /* os opcodes do laco ja passaram pelo sc_aot_prepare (o op_step contaria em sc_aot_instructions) */
  for (unsigned i = 0; i < INSTR; i++)
    if (!(aot_ok[pcs[i] >> 3] & (1u << (pcs[i] & 7u))) || aot_op[pcs[i]] != apuram[pcs[i]]) return false;
  while (clock + VOLTA < 0 && !sc_aot_failed_value) {
    /* 0457..045F: X = SP, CMP X,#$12, BCC, INC X (X = 0), BNE, CALL $0580; 0580: CALL $05C8 */
    RNRR_EMPILHA(0x04u); RNRR_EMPILHA(0x62u);
    RNRR_EMPILHA(0x05u); RNRR_EMPILHA(0x83u);
    regs.x = (uint8)mmio_read(0xF4u);           /* 05C8 MOV X,$F4 (0); BEQ; CLRC; RET */
    {
      const uint8 p2 = (uint8)mmio_read(0xF6u);  /* 0583 MOV A,$F6 / MOV Y,A / AND A,#$C0 / CMP A,$D1 */
      regs.B.y = p2;
      (void)op_cmp((uint8)(p2 & 0xC0u), apuram[0x00D1u]);
    }
    regs.sp = 0xFFu;                             /* BNE; CLRC; RET */
    tick(ANTES_T2);                              /* ate o 3o ciclo do ADC A,$FF (le o T2OUT) */
    {
      uint8 a;
      int sai;
      regs.p.c = 0;                              /* CLRC */
      a = op_adc(apuram[0x0344u], (uint8)mmio_read(0xFFu));
      if (sc_static_apu_trace_aram_write_event(0x0344u, a)) apuram[0x0344u] = a;   /* MOV $0344,A */
      else sc_aot_fail(4u, 0x0468u, 0xffu, a);
      (void)op_cmp(a, 0x04u);                    /* CMP A,#$04 */
      regs.B.a = a;
      sai = a >= 0x04u;                          /* BCC nao tomado: 2 ciclos e sai em 046F */
      tick(VOLTA - ANTES_T2 - (sai ? 2u : 0u));
      voltas++;
      instruction_count += INSTR; sc_aot_instructions += INSTR;
#ifdef RNRR_PERFIL_SPC
      for (unsigned i = 0; i < INSTR; i++) ::g_perfil_spc[pcs[i]]++;   /* a volta de saida tambem tem as 24 */
#endif
      regs.pc = sai ? 0x046Fu : 0x0457u;
      if (sai) break;
    }
  }
  if (!voltas) return false;
  current_static_pc = 0x046Du; guard_byte = 0x90u;
  sc_static_apu_trace_instruction_event(0x046Du, 0x90u);
  return true;
}
#undef RNRR_EMPILHA
#endif
