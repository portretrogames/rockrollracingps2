template<unsigned cycle_frequency>
void SMP::Timer<cycle_frequency>::tick() {
  if(++stage1_ticks < cycle_frequency) return;

  stage1_ticks = 0;
  if(enable == false) return;

  if(++stage2_ticks != target) return;

  stage2_ticks = 0;
  stage3_ticks = (stage3_ticks + 1) & 15;
}

template<unsigned cycle_frequency>
void SMP::Timer<cycle_frequency>::tick(unsigned clocks) {
  stage1_ticks += clocks;
  if(stage1_ticks < cycle_frequency) return;

  stage1_ticks -= cycle_frequency;
  if(enable == false) return;

  if(++stage2_ticks != target) return;

  stage2_ticks = 0;
  stage3_ticks = (stage3_ticks + 1) & 15;
}

template<unsigned cycle_frequency>
void SMP::Timer<cycle_frequency>::avanca(unsigned clocks) {
  /* conta fechada (cycle_frequency e potencia de 2): passos do estagio 2 e, deles, quantas
   * vezes chegou no alvo (target 0 = 256, como o ++ de 8 bits no tick) */
  const unsigned s1 = (unsigned)stage1_ticks + clocks;
  unsigned passos = s1 / cycle_frequency, ate_alvo;
  stage1_ticks = (uint8)(s1 % cycle_frequency);
  if(!enable || !passos) return;
  ate_alvo = (uint8)(target - stage2_ticks);
  if(!ate_alvo) ate_alvo = 256u;
  if(passos < ate_alvo) { stage2_ticks = (uint8)(stage2_ticks + passos); return; }
  passos -= ate_alvo;
  {
    const unsigned periodo = target ? (unsigned)target : 256u;
    stage3_ticks = (uint8)((stage3_ticks + 1u + passos / periodo) & 15u);
    stage2_ticks = (uint8)(passos % periodo);
  }
}
