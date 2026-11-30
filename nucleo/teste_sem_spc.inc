/* teste_sem_spc.inc - PS2 v4c (TESTE, -DRNRR_TESTE_SEM_SPC; incluido pelo quadro.c).
 *
 * Teste pedido pelo Guilherme (30/11): o modelo das coletaneas do Mega Man no PS2 (a Capcom
 * nao emula o processador de som; o MM7 troca boot_APU por MM7_HaltAudio e snd_CONTROL por
 * return). Aqui as 5 rotinas do 65816 que falam com o processador de som (as unicas que tocam
 * $2140-$2143, build/mapa/hardware.csv) voltam na hora, deixando a WRAM como se o driver
 * tivesse respondido na hora; o SPC700 e o DSP nao rodam (q_som_em_dia nao faz nada). O jogo
 * fica MUDO: serve para medir quanto o jogo anda sem a emulacao do som e se as travadas
 * continuam. Nao e para o port de verdade.
 *   80:F9F6 comando de som: com fila ($1A5C != $1A5E) tira um comando (como o ack imediato do
 *           driver: $1A60 ^= $C0, $1A5C = ($1A5C + 1) & $3F) e volta com C = 0; sem fila, C = 1.
 *   80:FA38 carga do programa/amostras: volta com $1A60 = $80 e $1A5C = $1A5E = 1 (o fim normal).
 *   80:FC4F fala do locutor: anda o ponteiro [$D9] 88 bytes (LoROM), $1AE7 -= $58 e, se ficou
 *           negativo, $DB = 0 e INC $1AE6 (como a rotina).
 *   80:FC94 silencio do locutor: INC $1AE6.
 *   80:FCAE comando direto na porta 0: nada.
 * Os registradores e flags na volta seguem a saida de cada rotina onde o chamador pode olhar
 * (C do F9F6; o resto e restaurado pela propria rotina com PHP/PLP ou nao e lido).
 * Limites (so teste): se a guarda recusar um desses PCs (pilha ou DBR fora da WRAM baixa) o jogo
 * ficaria esperando um driver que nao roda (nao aconteceu: 7200 quadros no PC, 80 s no console);
 * a FA38 da primeira carga (fim em $FFC0) tambem reinicia a fila de comandos (vazia nessa hora). */
#ifdef RNRR_CONFERIR
#error "RNRR_TESTE_SEM_SPC pula instrucoes e o som: nao combina com RNRR_CONFERIR"
#endif

static inline uint8_t ts_le(const uint8_t *w, uint32_t a) { return w[a & 0x1FFFu]; }

/* RTS: o JSR empilhou PC-1 (alto, depois baixo) */
static void ts_rts(JSV10_2Machine *m, JSCPU *cpu) {
    uint16_t s = cpu->s;
    uint8_t lo = ts_le(m->wram, (uint16_t)(s + 1u)), hi = ts_le(m->wram, (uint16_t)(s + 2u));
    cpu->s = (uint16_t)(s + 2u);
    cpu->pc = (uint16_t)((((uint16_t)hi << 8) | lo) + 1u);
}

static void ts_nz8(JSCPU *cpu, uint8_t v) {
    cpu->p = (uint8_t)((cpu->p & (uint8_t)~(JS_P_N | JS_P_Z)) | (v ? 0u : JS_P_Z) | ((v & 0x80u) ? JS_P_N : 0u));
}

static int q_sem_spc(JSV10_2Machine *m, JSCPU *cpu) {
    uint8_t *w = m->wram;
    uint32_t custo = 40u;   /* ciclos do relogio mestre: o JSR/RTS e algumas instrucoes */
    if (cpu->e || cpu->s > 0x1FFDu || (cpu->dbr & 0x40u)) return 0;   /* pilha (S+1, S+2) e dados na WRAM baixa */
    switch (cpu->pc) {
    case 0xF9F6u: {
        uint8_t ini = w[0x1A5Cu], fim = w[0x1A5Eu];
        if (ini == fim) cpu->p |= JS_P_C;
        else {
            w[0x1A60u] ^= 0xC0u;
            w[0x1A5Cu] = (uint8_t)((ini + 1u) & 0x3Fu);
            cpu->p &= (uint8_t)~JS_P_C;
        }
        break;
    }
    case 0xFA38u:
        w[0x1A60u] = 0x80u;
        w[0x1A5Cu] = 1u; w[0x1A5Du] = 0u;
        w[0x1A5Eu] = 1u; w[0x1A5Fu] = 0u;
        custo = 400u;
        break;
    case 0xFC4Fu: {
        const uint32_t dp = (uint32_t)cpu->d + 0xD9u;
        uint16_t r;
        unsigned i;
        if (dp + 2u > 0x1FFFu) return 0;
        cpu->p |= (uint8_t)(JS_P_M | JS_P_X);                         /* SEP #$30: X e Y de 8 bits */
        cpu->x &= 0x00FFu; cpu->y &= 0x00FFu;
        if (!w[dp + 2u]) { cpu->a = (uint16_t)(cpu->a & 0xFF00u); ts_nz8(cpu, 0); break; }   /* LDA $DB / BEQ */
        for (i = 0; i < 0x58u; i++)                                   /* INC $D9 / $DA / $DB + $80 */
            if (++w[dp] == 0u && ++w[dp + 1u] == 0u) { w[dp + 2u]++; w[dp + 1u] = 0x80u; }
        r = (uint16_t)((w[0x1AE7u] | ((uint16_t)w[0x1AE8u] << 8)) - 0x58u);
        w[0x1AE7u] = (uint8_t)r; w[0x1AE8u] = (uint8_t)(r >> 8);
        cpu->x = 0x59u; cpu->y = 0u; cpu->a = r;
        cpu->p &= (uint8_t)~(JS_P_M | JS_P_X);                        /* REP #$30 */
        if (r & 0x8000u) {
            w[dp + 2u] = 0u;                                          /* STZ $DB */
            w[0x1AE6u]++;
            cpu->p |= JS_P_M;                                         /* SEP #$20 */
            ts_nz8(cpu, w[0x1AE6u]);
        } else cpu->p = (uint8_t)((cpu->p & (uint8_t)~(JS_P_N | JS_P_Z)) | (r ? 0u : JS_P_Z));
        custo = 200u;
        break;
    }
    case 0xFC94u:
        cpu->x = 0x59u; cpu->y = 0u;
        w[0x1AE6u]++;
        ts_nz8(cpu, w[0x1AE6u]);
        break;
    case 0xFCAEu:
        cpu->p |= (uint8_t)(JS_P_M | JS_P_Z | JS_P_C);
        break;
    default:
        return 0;
    }
    ts_rts(m, cpu);
    Q.vclock += custo;
    Q.info.instrucoes++;
    return 1;
}
