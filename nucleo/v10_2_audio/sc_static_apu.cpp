#include "sc_static_apu.h"
#include "sc_audio_clock_profile.h"
#include "../perfil.h"
#include "static_snes.hpp"
#include "dsp/project_static_dsp.h"
/* PS2 v3j: DSP por amostra (dsp/dsp_rapido.c, padrao) no lugar do de 32 fases. So com o
 * SPC700 rapido (o DSP anda pela diferenca de smp.ciclos, de 32 em 32). Uma escrita ou
 * leitura de registrador no meio de uma amostra vale para a amostra inteira (ate 31 ciclos
 * de diferenca): o som tem as mesmas contas, com notas que podem comecar 1 amostra antes
 * ou depois. -DRNRR_DSP_FASES volta ao de 32 fases. */
#if defined(RNRR_SMP_RAPIDO) && !defined(RNRR_DSP_FASES) && !defined(RNRR_DSP_AMOSTRA)
#define RNRR_DSP_AMOSTRA 1
#endif
#ifdef RNRR_DSP_AMOSTRA
extern "C" {
#include "dsp/dsp_rapido.h"
}
static DspRapido g_dspr;
#endif
#include <cstdio>
#include <cstring>
namespace SC_STATIC_SNES { CPU cpu; }
/* PS2 v3q: ver sc_static_apu.h */
extern "C" { uint16_t sc_pc_atual=0xffc0u; uint8_t sc_programa_iniciado=0u; int sc_rastreio_instrucao=0; }
static void dsp_em_dia();  /* PS2 v3c, mais abaixo */
static void dsp_reinicia();
namespace {
constexpr size_t kScratchSamples=16384u;
constexpr uint64_t kFnvOffset=UINT64_C(1469598103934665603);
constexpr uint64_t kFnvPrime=UINT64_C(1099511628211);
short g_samples[kScratchSamples];
uint8_t g_sample_known[kScratchSamples/2u];
js_dsp_v10_33 g_dsp{};
SCStaticAudioSink g_sink=nullptr;
void *g_sink_context=nullptr;
SCStaticTraceCallbacks g_trace={nullptr,nullptr,nullptr,nullptr,nullptr};
uint64_t g_master=0,g_cycles=0,g_pcm_frames=0;
uint64_t g_pcm_known_frames=0,g_pcm_unknown_frames=0;
uint64_t g_sync_calls=0,g_rendezvous_hash=kFnvOffset;
uint64_t g_cpu_port_event_count=0,g_cpu_port_event_hash=kFnvOffset;
uint32_t g_phase_remainder=0,g_max_sync_master_delta=0,g_first_sync_master_delta=0,g_max_followup_sync_master_delta=0;
uint16_t &g_current_instruction_pc=sc_pc_atual;   /* PS2 v3q: a global do cabecalho */
uint32_t g_code_write_barriers=0;
uint64_t g_sdsp_primitive_steps=0,g_sdsp_primitive_hash=kFnvOffset;
uint64_t g_sdsp_brr_steps=0,g_sdsp_brr_hash=kFnvOffset;
uint8_t g_sdsp_static_failed=0,g_sdsp_fail_phase=0;
uint32_t g_sdsp_fail_reason=0;
uint8_t &g_program_started=sc_programa_iniciado;  /* PS2 v3q: a global do cabecalho */
int g_acquired=0;
struct ApuSnapshotHeader {
  char magic[8]; uint32_t version,smp_size,aram_size,known_size,dsp_size;
  uint8_t cpu_registers[4];
  uint64_t master,cycles,pcm_frames,sync_calls,rendezvous_hash;
  uint64_t pcm_known_frames,pcm_unknown_frames;
  uint64_t cpu_port_event_count,cpu_port_event_hash;
  uint32_t phase_remainder,max_sync_master_delta,first_sync_master_delta;
  uint32_t max_followup_sync_master_delta,current_instruction_pc,code_write_barriers;
  uint64_t sdsp_primitive_steps,sdsp_primitive_hash,sdsp_brr_steps,sdsp_brr_hash;
  uint32_t sdsp_fail_reason;
  uint8_t sdsp_static_failed,sdsp_fail_phase,program_started;
};
#include "smp/sc_smp_aot_code_bitmap.inc"
/* PS2 v3s: sem erro (o caso de toda sincronizacao) so zera a mensagem: o snprintf custava caro no
 * EE e rodava milhares de vezes por quadro quando o 65816 manda dados ao SPC700. */
void copy_error(char *out,size_t cap,const char *text){if(!out||!cap)return;if(!text||!*text){out[0]='\0';return;}std::snprintf(out,cap,"%s",text);}
uint64_t mix8(uint64_t h,uint8_t v){h^=v;return h*kFnvPrime;}
uint64_t mix32(uint64_t h,uint32_t v){for(unsigned i=0;i<4u;++i)h=mix8(h,(uint8_t)(v>>(i*8u)));return h;}
uint64_t mix64(uint64_t h,uint64_t v){for(unsigned i=0;i<8u;++i)h=mix8(h,(uint8_t)(v>>(i*8u)));return h;}
bool is_code_byte(uint16_t address){return(sc_smp_aot_code_bitmap[address>>3]&(uint8)(1u<<(address&7u)))!=0u;}
uint8_t timer_enable_mask(){return (SC_STATIC_SNES::smp.timer0.enable?1u:0u)|(SC_STATIC_SNES::smp.timer1.enable?2u:0u)|(SC_STATIC_SNES::smp.timer2.enable?4u:0u);}
template <typename TimerT> void mix_timer(uint64_t &h,const TimerT &timer){h=mix8(h,timer.target);h=mix8(h,timer.stage1_ticks);h=mix8(h,timer.stage2_ticks);h=mix8(h,timer.stage3_ticks);}
template <typename TimerT> void store_timer(uint8_t *target,uint8_t *stage1,uint8_t *stage2,uint8_t *stage3,unsigned index,const TimerT &timer){target[index]=timer.target;stage1[index]=timer.stage1_ticks;stage2[index]=timer.stage2_ticks;stage3[index]=timer.stage3_ticks;}
void drain_samples(){
  size_t frames;
#ifdef RNRR_DSP_AMOSTRA
  while((frames=dspr_pcm_le(&g_dspr,g_samples,kScratchSamples/2u))!=0u){
   for(size_t i=0;i<frames;i++){
    if(g_sink) g_sink(g_sink_context,g_samples[i*2u],g_samples[i*2u+1u]);
    ++g_pcm_known_frames;++g_pcm_frames;
   }
  }
  return;
#endif
  while((frames=js_dsp_v10_33_pcm_read_with_knownness(&g_dsp,g_samples,g_sample_known,kScratchSamples/2u))!=0u){
   for(size_t i=0;i<frames;i++){
    if(g_sink) g_sink(g_sink_context,g_samples[i*2u],g_samples[i*2u+1u]);
    if(g_sample_known[i])++g_pcm_known_frames;else ++g_pcm_unknown_frames;
    ++g_pcm_frames;
   }
  }
}
void record_rendezvous(uint64_t master,uint64_t target_cycles,uint64_t master_delta){
  const uint32_t bounded_delta=(uint32_t)(master_delta>UINT32_MAX?UINT32_MAX:master_delta);
  if(g_sync_calls==0u)g_first_sync_master_delta=bounded_delta;
  else if(master_delta>g_max_followup_sync_master_delta)g_max_followup_sync_master_delta=bounded_delta;
  ++g_sync_calls;
  if(master_delta>g_max_sync_master_delta)g_max_sync_master_delta=bounded_delta;
#ifndef RNRR_CONFERIR
  (void)target_cycles;return;  /* PS2: hash so de conferencia */
#endif
  uint64_t h=g_rendezvous_hash;
  h=mix64(h,master);h=mix64(h,target_cycles);h=mix32(h,g_phase_remainder);
  h=mix32(h,(uint32_t)SC_STATIC_SNES::smp.clock);
  h=mix8(h,js_dsp_v10_33_phase(&g_dsp));
  h=mix8(h,timer_enable_mask());
  mix_timer(h,SC_STATIC_SNES::smp.timer0);
  mix_timer(h,SC_STATIC_SNES::smp.timer1);
  mix_timer(h,SC_STATIC_SNES::smp.timer2);
  g_rendezvous_hash=h;
}
void record_cpu_port(uint8_t direction,uint64_t master,unsigned port,uint8_t value){
  ++g_cpu_port_event_count;
#ifndef RNRR_CONFERIR
  (void)direction;(void)master;(void)port;(void)value;return;  /* PS2: hash so de conferencia */
#endif
  uint64_t h=g_cpu_port_event_hash;
  h=mix8(h,direction);h=mix8(h,(uint8_t)port);h=mix8(h,value);
  h=mix64(h,master);h=mix64(h,g_cycles);h=mix32(h,g_phase_remainder);
  h=mix32(h,(uint32_t)SC_STATIC_SNES::smp.clock);
  g_cpu_port_event_hash=h;
}
int fail_message(char *error,size_t cap){
  const auto &s=SC_STATIC_SNES::smp;
  char text[224];
  const char *reason=s.sc_aot_fail_reason_value==1u?"unknown exact S-SMP PC":
    s.sc_aot_fail_reason_value==2u?"S-SMP opcode mismatch":
    s.sc_aot_fail_reason_value==3u?"unemitted S-SMP opcode":
    s.sc_aot_fail_reason_value==4u?"write to statically compiled S-SMP code":
    s.sc_aot_fail_reason_value==5u?"unknown ARAM read":"static S-SMP AOT failure";
  std::snprintf(text,sizeof(text),"%s: PC=%04X expected=%02X actual=%02X",reason,
    (unsigned)s.sc_aot_fail_pc_value,(unsigned)s.sc_aot_expected_opcode,(unsigned)s.sc_aot_actual_opcode);
  copy_error(error,cap,text);return 0;
}
int fail_dsp_message(char *error,size_t cap){
  char text[224];
  std::snprintf(text,sizeof(text),
    "Static S-DSP failure: reason=%u phase=%u ARAM=%04X known=%u",
    (unsigned)g_sdsp_fail_reason,(unsigned)g_sdsp_fail_phase,
    (unsigned)g_dsp.last_aram_address,(unsigned)g_dsp.last_aram_known);
  copy_error(error,cap,text);return 0;
}
/* Game-owned audio bytes always come from the live ROM-uploaded ARAM image.
 * This component supplies only S-SMP/S-DSP hardware execution and PCM
 * transport. Its generated exact-PC authority is replaced atomically with the
 * code bitmap and finite opcode dispatcher. */
int sync_impl(uint64_t master,char *error,size_t cap){
  if(!g_acquired){copy_error(error,cap,"Static S-SMP AOT is not acquired.");return 0;}
  if(master<g_master){copy_error(error,cap,"Static S-SMP AOT master clock moved backwards.");return 0;}
  if(SC_STATIC_SNES::smp.sc_aot_failed_value)return fail_message(error,cap);
  if(g_sdsp_static_failed)return fail_dsp_message(error,cap);
  /* PS2 v3s: o mesmo instante da ultima sincronizacao (a leitura da porta logo depois do
   * q_som_em_dia): nada anda; so o registro (o mesmo contador e o mesmo hash de antes). Com delta
   * zero o resto do sync_impl nao faz nada alem disso (o laco nao roda e o resto da fase nao muda,
   * pois g_phase_remainder < 328125). Com -DRNRR_CONFERIR segue o caminho inteiro, com a conferencia. */
#ifndef RNRR_CONFERIR
  if(master==g_master){record_rendezvous(master,g_cycles,0u);if(error&&cap)error[0]='\0';return 1;}
#endif
  const uint64_t master_delta=master-g_master;
  uint64_t delta=sc_audio_clock_advance(master_delta,&g_phase_remainder);
  const uint64_t target=g_cycles+delta;
#ifdef RNRR_CONFERIR
  /* PS2: conferencia da base (divisao de 64 bits, por software no EE). O acumulador
   * acima ja e exato; fica so com -DRNRR_CONFERIR para teste no PC. */
  const uint64_t closed_form=sc_audio_clock_closed_form(master,0u);
  const uint32_t closed_remainder=sc_audio_clock_remainder(master);
  if(target!=closed_form||g_phase_remainder!=closed_remainder){copy_error(error,cap,"Static S-SMP AOT clock accumulator invariant failed.");return 0;}
#endif
  PERFIL_INICIO(perfil_t0);
  struct FimPerfil{uint32_t t;~FimPerfil(){(void)t;PERFIL_FIM(PERFIL_SOM,t);}} perfil_fim{0};
#ifdef RNRR_PERFIL
  perfil_fim.t=perfil_t0;
#endif
  while(delta){
    unsigned chunk=(delta>131072u)?131072u:(unsigned)delta;
    SC_STATIC_SNES::smp.clock-=(int32)chunk;
    SC_STATIC_SNES::smp.enter();
    SC_STATIC_SNES::smp.timers_em_dia();
    dsp_em_dia();
    if(SC_STATIC_SNES::smp.sc_aot_failed_value)return fail_message(error,cap);
    if(g_sdsp_static_failed)return fail_dsp_message(error,cap);
    drain_samples();g_cycles+=chunk;delta-=chunk;
  }
  g_master=master;record_rendezvous(master,target,master_delta);copy_error(error,cap,"");return 1;
}
}
extern "C" int sc_static_apu_acquire(char *error,size_t cap){
  if(g_acquired){copy_error(error,cap,"Only one Full Static S-SMP AOT instance is supported.");return 0;}
  g_acquired=1;sc_static_apu_reset();copy_error(error,cap,"");return 1;
}
extern "C" void sc_static_apu_release(void){g_acquired=0;g_sink=nullptr;g_sink_context=nullptr;std::memset(&g_trace,0,sizeof(g_trace));sc_rastreio_instrucao=0;}
extern "C" void sc_static_apu_reset(void){
  SC_STATIC_SNES::cpu.reset();SC_STATIC_SNES::smp.power();
  js_dsp_v10_33_power_on(&g_dsp,SC_STATIC_SNES::smp.apuram,SC_STATIC_SNES::smp.aram_known);
#ifdef RNRR_DSP_AMOSTRA
  dspr_liga(&g_dspr,SC_STATIC_SNES::smp.apuram);
#endif
  g_master=g_cycles=g_pcm_frames=g_pcm_known_frames=g_pcm_unknown_frames=0;g_phase_remainder=0;
  g_max_sync_master_delta=0;g_first_sync_master_delta=0;
  g_max_followup_sync_master_delta=0;
  g_sync_calls=g_cpu_port_event_count=0;g_rendezvous_hash=g_cpu_port_event_hash=kFnvOffset;
  g_current_instruction_pc=0xffc0u;g_code_write_barriers=0;g_program_started=0u;
  g_sdsp_primitive_steps=g_sdsp_brr_steps=0;g_sdsp_primitive_hash=g_sdsp_brr_hash=kFnvOffset;
  g_sdsp_static_failed=0;g_sdsp_fail_reason=0;g_sdsp_fail_phase=0;
  dsp_reinicia();
}
extern "C" void sc_static_apu_set_sink(SCStaticAudioSink sink,void *context){g_sink=sink;g_sink_context=context;}
extern "C" void sc_static_apu_set_trace_callbacks(const SCStaticTraceCallbacks *callbacks){if(callbacks)g_trace=*callbacks;else std::memset(&g_trace,0,sizeof(g_trace));sc_rastreio_instrucao=g_trace.instruction!=nullptr;}
/* PS2 v3m: o laco ocioso em C (smp/ocioso.cpp) nao gera os eventos por instrucao: so roda sem rastreio */
extern "C" int sc_static_apu_trace_ligado(void){const unsigned char *p=(const unsigned char*)&g_trace;for(size_t i=0;i<sizeof(g_trace);i++)if(p[i])return 1;return 0;}
extern "C" void sc_static_apu_trace_instruction_event(uint16_t pc,uint8_t opcode){
  g_current_instruction_pc=pc;if(pc==SC_PROGRAMA_INICIO)g_program_started=1u;
  if(g_trace.instruction)g_trace.instruction(g_trace.context,pc,opcode);
}
extern "C" int sc_static_apu_trace_aram_write_event(uint16_t address,uint8_t value){
  if(g_program_started&&is_code_byte(address)){++g_code_write_barriers;return 0;}
  if(g_trace.aram_write&&!g_trace.aram_write(g_trace.context,g_current_instruction_pc,address,value))return 0;
  return 1;
}
extern "C" void sc_static_apu_trace_dsp_write_event(uint8_t address,uint8_t value){if(g_trace.dsp_write)g_trace.dsp_write(g_trace.context,g_current_instruction_pc,address,value);}
extern "C" void sc_static_apu_trace_port_event(uint8_t direction,uint8_t port,uint8_t value){if(g_trace.port)g_trace.port(g_trace.context,g_current_instruction_pc,direction,port,value);}
#if !defined(RNRR_CONFERIR)&&!defined(RNRR_DSP_EXATO)
/* PS2 v3c: DSP atrasado. O SPC700 chama o avanco do DSP a cada ciclo; aqui so soma e o
 * DSP anda de uma vez quando alguem precisa dele: antes de o SPC700 ler ou escrever um
 * registrador do DSP ($F3) e no fim de cada sincronizacao (antes de tirar as amostras).
 * Leituras e escritas da ARAM pelo SPC700 no meio do trecho podem ficar fora de ordem
 * com as do DSP (amostras BRR e eco): menos exato, decisao do usuario (v3). Para voltar
 * ao DSP ciclo a ciclo: -DRNRR_DSP_EXATO. */
#define RNRR_DSP_ATRASADO 1
static uint32_t g_dsp_pendente;
#ifdef RNRR_SMP_RAPIDO
static uint32_t g_dsp_ciclos;   /* PS2: ate onde (smp.ciclos) o DSP ja andou */
#endif
static void dsp_em_dia(){
#ifdef RNRR_SMP_RAPIDO
  g_dsp_pendente+=SC_STATIC_SNES::smp.ciclos-g_dsp_ciclos;g_dsp_ciclos=SC_STATIC_SNES::smp.ciclos;
#endif
#ifdef RNRR_DSP_AMOSTRA
  /* amostras inteiras; o resto (< 32 ciclos) fica para a proxima vez */
  if(g_dsp_pendente>=32u){
    PERFIL_INICIO(perfil_a0);
    /* v3r: todas de uma vez (lote por voz em dsp_rapido.c, quando da) */
    const unsigned n_amostras=(unsigned)(g_dsp_pendente/32u);
    dspr_amostras(&g_dspr,n_amostras);g_dsp_pendente-=32u*n_amostras;
    PERFIL_FIM(PERFIL_SOM_DSP,perfil_a0);
  }
  return;
#endif
  uint32_t n=g_dsp_pendente;
  if(!n||g_sdsp_static_failed)return;
  g_dsp_pendente=0;
  PERFIL_INICIO(perfil_d0);
  uint32_t feitos=0;
  while(feitos<n){
    js_stop_reason r;
    if(g_dsp.phase==0u&&n-feitos>=32u){r=js_dsp_v10_33_step_32(&g_dsp);if(r==JS_STOP_NONE)feitos+=32u;}
    else{r=js_dsp_v10_33_step_phase(&g_dsp);if(r==JS_STOP_NONE)feitos++;}
    if(r!=JS_STOP_NONE){g_sdsp_static_failed=1u;g_sdsp_fail_reason=(uint32_t)r;g_sdsp_fail_phase=js_dsp_v10_33_phase(&g_dsp);break;}
  }
  g_sdsp_primitive_steps+=feitos;
  PERFIL_FIM(PERFIL_SOM_DSP,perfil_d0);
}
static void dsp_reinicia(){
  g_dsp_pendente=0;
#ifdef RNRR_SMP_RAPIDO
  g_dsp_ciclos=SC_STATIC_SNES::smp.ciclos;
#endif
}
#else
static void dsp_em_dia(){}
static void dsp_reinicia(){}
#endif
extern "C" void sc_static_sdsp_advance(uint32_t cycles){
  if(g_sdsp_static_failed||cycles==0u)return;
#ifdef RNRR_DSP_ATRASADO
  g_dsp_pendente+=cycles;
  return;
#endif
#ifndef RNRR_CONFERIR
  /* PS2 (v2): caminho curto, chamado a cada ciclo do SPC700 (~17 mil por quadro): passo
   * direto do DSP, sem js_dsp_v10_33_phase/step_smp_cycles no meio e sem o contador de
   * BRR (so usado no estado de diagnostico). Mesmo efeito no DSP e na parada por erro. */
  {
    PERFIL_INICIO(perfil_d0);
    uint32_t feitos=0;
    for(;feitos<cycles;feitos++){
      const js_stop_reason r=js_dsp_v10_33_step_phase(&g_dsp);
      if(r!=JS_STOP_NONE){g_sdsp_static_failed=1u;g_sdsp_fail_reason=(uint32_t)r;g_sdsp_fail_phase=js_dsp_v10_33_phase(&g_dsp);break;}
    }
    g_sdsp_primitive_steps+=feitos;
    PERFIL_FIM(PERFIL_SOM_DSP,perfil_d0);
    return;
  }
#endif
  PERFIL_INICIO(perfil_t0);
  struct FimPerfil{uint32_t t;~FimPerfil(){(void)t;PERFIL_FIM(PERFIL_SOM_DSP,t);}} perfil_fim{0};
#ifdef RNRR_PERFIL
  perfil_fim.t=perfil_t0;
#endif
  const uint8_t first=js_dsp_v10_33_phase(&g_dsp);
  const uint64_t before_brr=g_dsp.brr_groups_decoded;
  const js_stop_reason result=js_dsp_v10_33_step_smp_cycles(&g_dsp,cycles);
  g_sdsp_primitive_steps+=cycles;
  const uint64_t after_brr=g_dsp.brr_groups_decoded;
  g_sdsp_brr_steps+=after_brr-before_brr;
#ifdef RNRR_CONFERIR
  /* PS2: os hashes so servem para conferencia (17 mil vezes por quadro, 13
   * multiplicacoes de 64 bits cada). */
  g_sdsp_primitive_hash=mix8(g_sdsp_primitive_hash,first);g_sdsp_primitive_hash=mix32(g_sdsp_primitive_hash,cycles);
  g_sdsp_brr_hash=mix64(g_sdsp_brr_hash,after_brr);
#else
  (void)first;
#endif
  if(result!=JS_STOP_NONE){g_sdsp_static_failed=1u;g_sdsp_fail_reason=(uint32_t)result;g_sdsp_fail_phase=js_dsp_v10_33_phase(&g_dsp);}
}
extern "C" uint8_t sc_static_sdsp_read(uint8_t address){
  dsp_em_dia();
#ifdef RNRR_DSP_AMOSTRA
  return dspr_le(&g_dspr,(uint8_t)(address&0x7fu));
#endif
  uint8_t value=0u;const js_stop_reason result=js_dsp_v10_33_read_register(&g_dsp,address,&value);
  if(result!=JS_STOP_NONE){g_sdsp_static_failed=1u;g_sdsp_fail_reason=(uint32_t)result;g_sdsp_fail_phase=js_dsp_v10_33_phase(&g_dsp);}return value;
}
extern "C" void sc_static_sdsp_write(uint8_t address,uint8_t value){
  dsp_em_dia();
#ifdef RNRR_DSP_AMOSTRA
  dspr_escreve(&g_dspr,(uint8_t)(address&0x7fu),value);return;
#endif
  const js_stop_reason result=js_dsp_v10_33_write_register(&g_dsp,address,value);
  if(result!=JS_STOP_NONE){g_sdsp_static_failed=1u;g_sdsp_fail_reason=(uint32_t)result;g_sdsp_fail_phase=js_dsp_v10_33_phase(&g_dsp);}
}
extern "C" int sc_static_apu_sync_to_master(uint64_t m,char *e,size_t c){return sync_impl(m,e,c);}
/* PS2 v3t: a leitura da porta logo depois da sincronizacao, como antes: a segunda sync_impl
 * (mesmo instante, delta zero) so registra o encontro; depois le a porta e registra o evento.
 * Se a primeira falha, a segunda falharia igual (as mesmas guardas): devolve 0 com o erro. */
extern "C" uint8_t sc_static_apu_sync_le_porta(uint64_t m,unsigned p,int *ok,char *e,size_t c){
  if(ok) *ok=0;
  if(p>=4u){copy_error(e,c,"Invalid static APUIO port.");return 0;}
  if(!sync_impl(m,e,c)) return 0;
#ifdef RNRR_CONFERIR
  if(!sync_impl(m,e,c)) return 0;
#else
  record_rendezvous(m,g_cycles,0u);
#endif
  const uint8_t value=(uint8_t)SC_STATIC_SNES::smp.port_read(p);
  record_cpu_port(0u,m,p,value);
  if(ok) *ok=1;
  return value;
}
extern "C" int sc_static_apu_cpu_write_port(uint64_t m,unsigned p,uint8_t v,char *e,size_t c){
  if(p>=4u){copy_error(e,c,"Invalid static APUIO port.");return 0;}if(!sync_impl(m,e,c))return 0;
  SC_STATIC_SNES::cpu.port_write((uint8)p,v);record_cpu_port(1u,m,p,v);return 1;
}
#ifndef RNRR_CONFERIR
/* PS2 v3v: a espera do eco do som (o 65816 le a mesma porta a cada `passo` ciclos mestres ate
 * ler `valor`), ate `max` leituras, a primeira em `m0`. Cada leitura e o que
 * sc_static_apu_sync_le_porta faz (sync_impl, os dois registros do encontro, a leitura e o
 * registro do evento), sem o acerto dos timers, do DSP e das amostras a cada volta: os tres
 * andam pela diferenca de ciclos (preguicosos), entao um acerto so no fim da o mesmo estado.
 * O 65816 nao escreve nas portas durante a espera, entao o SPC700 anda igual.
 * Devolve quantas leituras fez (*lido = a ultima). *ok = 0 se o som falhou na ultima leitura
 * (ela devolve 0, como antes); 0 leituras se nao da para usar este caminho. */
extern "C" unsigned sc_static_apu_espera_porta(uint64_t m0,uint32_t passo,unsigned max,unsigned p,uint8_t valor,
                                                uint8_t *lido,int *ok,char *e,size_t c){
  unsigned n=0;
  uint8_t v=0;
  *ok=1;
  /* passo*15664 cabe em 32 bits (passo <= 274.194; na espera sao dezenas de ciclos) */
  if(!g_acquired||p>=4u||!max||m0<g_master||!passo||passo>UINT32_MAX/SC_AUDIO_CLOCK_RATIO_NUMERATOR||
     SC_STATIC_SNES::smp.sc_aot_failed_value||g_sdsp_static_failed)return 0;
  /* teto do lote: as amostras so saem no fim (a fila do DSP tem 8.192); 2^20 ciclos mestres sao
   * ~1.600 amostras, mais o 1o salto (ate 131.072 ciclos do SPC700, ~4.100). Na espera, o
   * limite e o proximo evento (uma linha): dezenas de voltas. */
  if(max>(1u<<20)/passo)max=(1u<<20)/passo;
  if(!max)return 0;
  /* 1o salto: com uma copia do resto; se nao couber num bloco, nada muda e o chamador
   * segue pelo caminho de sempre */
  {
    uint32_t r0=g_phase_remainder;
    if(m0>g_master&&sc_audio_clock_advance(m0-g_master,&r0)>131072u)return 0;
  }
  /* da 2a leitura em diante o delta e sempre `passo`: sc_audio_clock_advance(passo) sem divisao
   * (passo < 328125: o inteiro e 0 e o numerador passo*15664 + resto da qb + vai-um) */
  const uint32_t inc=passo*SC_AUDIO_CLOCK_RATIO_NUMERATOR;
  const uint32_t qb=inc/SC_AUDIO_CLOCK_RATIO_DENOMINATOR,rb=inc%SC_AUDIO_CLOCK_RATIO_DENOMINATOR;
  uint64_t master=m0;
  PERFIL_INICIO(perfil_e0);
  while(n<max){
    const uint64_t master_delta=master-g_master;
    n++;
    if(master_delta){
      uint64_t delta;
      if(master_delta==passo){
        uint32_t r=g_phase_remainder+rb;
        delta=qb;
        if(r>=SC_AUDIO_CLOCK_RATIO_DENOMINATOR){r-=SC_AUDIO_CLOCK_RATIO_DENOMINATOR;delta++;}
        g_phase_remainder=r;
      } else delta=sc_audio_clock_advance(master_delta,&g_phase_remainder);   /* so o 1o (cabe, visto acima) */
      const uint64_t target=g_cycles+delta;
      if(delta){
        SC_STATIC_SNES::smp.clock-=(int32)delta;
        SC_STATIC_SNES::smp.enter();
        /* com a escrita do eco ligada, o DSP pode escrever na ARAM (ate em $F4-$F7, onde fica
         * o valor da porta): ai timers e DSP andam aqui, como na sync_impl. O jogo nunca liga
         * (FLG bit 5 sempre 1); desligada, a ARAM nao muda pelo DSP e eles andam no fim. */
#ifdef RNRR_DSP_AMOSTRA
        if(!(g_dspr.regs[0x6c]&0x20u))
#endif
        { SC_STATIC_SNES::smp.timers_em_dia(); dsp_em_dia(); }
        if(SC_STATIC_SNES::smp.sc_aot_failed_value||g_sdsp_static_failed){*ok=0;break;}
      }
      g_cycles=target;g_master=master;record_rendezvous(master,target,master_delta);
    } else record_rendezvous(master,g_cycles,0u);     /* o mesmo instante: so o registro */
    record_rendezvous(master,g_cycles,0u);            /* a segunda sincronizacao (delta zero) */
    v=(uint8_t)SC_STATIC_SNES::smp.port_read(p);
    record_cpu_port(0u,master,p,v);
    if(v==valor)break;
    master+=passo;
  }
  SC_STATIC_SNES::smp.timers_em_dia();
  dsp_em_dia();
  if(!*ok||SC_STATIC_SNES::smp.sc_aot_failed_value||g_sdsp_static_failed){
    /* como a sync_impl: a leitura que falhou devolve 0 com a mensagem */
    *ok=0;v=0;
    if(SC_STATIC_SNES::smp.sc_aot_failed_value)fail_message(e,c);
    else fail_dsp_message(e,c);
  } else drain_samples();
  PERFIL_FIM(PERFIL_SOM,perfil_e0);
  *lido=v;
  return n;
}
#endif
extern "C" uint8_t sc_static_apu_cpu_read_port(uint64_t m,unsigned p,int *ok,char *e,size_t c){
  if(ok) *ok=0;
  if(p>=4u){copy_error(e,c,"Invalid static APUIO port.");return 0;}
  if(!sync_impl(m,e,c)) return 0;
  const uint8_t value=(uint8_t)SC_STATIC_SNES::smp.port_read(p);
  record_cpu_port(0u,m,p,value);
  if(ok) *ok=1;
  return value;
}
extern "C" int sc_static_apu_status(SCStaticApuStatus *s){
  if(!s||!g_acquired) return 0;
  std::memset(s,0,sizeof(*s));
  s->synchronized_master_clock=g_master;s->smp_cycles=g_cycles;
  s->smp_cycle_overshoot=SC_STATIC_SNES::smp.clock;s->smp_executed_cycles=g_cycles+(uint64_t)(SC_STATIC_SNES::smp.clock<0?0:SC_STATIC_SNES::smp.clock);
  s->smp_instructions=SC_STATIC_SNES::smp.instruction_count;s->aot_validated_instructions=SC_STATIC_SNES::smp.sc_aot_instructions;
  s->pcm_frames=g_pcm_frames;s->pcm_known_frames=g_pcm_known_frames;s->pcm_unknown_frames=g_pcm_unknown_frames;s->smp_pc=SC_STATIC_SNES::smp.regs.pc;
  s->smp_a=SC_STATIC_SNES::smp.regs.B.a;s->smp_x=SC_STATIC_SNES::smp.regs.x;s->smp_y=SC_STATIC_SNES::smp.regs.B.y;s->smp_sp=SC_STATIC_SNES::smp.regs.sp;s->smp_psw=(uint8_t)(unsigned)SC_STATIC_SNES::smp.regs.p;
  s->aot_fail_pc=SC_STATIC_SNES::smp.sc_aot_fail_pc_value;
  s->expected_opcode=SC_STATIC_SNES::smp.sc_aot_expected_opcode;s->actual_opcode=SC_STATIC_SNES::smp.sc_aot_actual_opcode;
  s->aot_failed=(uint8_t)(SC_STATIC_SNES::smp.sc_aot_failed_value!=0u);s->aot_fail_reason=(uint8_t)SC_STATIC_SNES::smp.sc_aot_fail_reason_value;
  s->current_epoch=(uint8_t)(SC_STATIC_SNES::smp.status.iplrom_enable?0u:1u);s->code_write_barriers=g_code_write_barriers;
  s->sdsp_primitive_steps=g_sdsp_primitive_steps;s->sdsp_primitive_hash=g_sdsp_primitive_hash;s->sdsp_brr_steps=g_sdsp_brr_steps;s->sdsp_brr_hash=g_sdsp_brr_hash;
  s->sdsp_static_failed=g_sdsp_static_failed;s->sdsp_fail_reason=g_sdsp_fail_reason;s->sdsp_fail_phase=g_sdsp_fail_phase;
  s->dsp_phase=js_dsp_v10_33_phase(&g_dsp);s->timer_enable_mask=timer_enable_mask();
  store_timer(s->timer_target,s->timer_stage1,s->timer_stage2,s->timer_stage3,0u,SC_STATIC_SNES::smp.timer0);
  store_timer(s->timer_target,s->timer_stage1,s->timer_stage2,s->timer_stage3,1u,SC_STATIC_SNES::smp.timer1);
  store_timer(s->timer_target,s->timer_stage1,s->timer_stage2,s->timer_stage3,2u,SC_STATIC_SNES::smp.timer2);
  s->clock_ratio_numerator=SC_AUDIO_CLOCK_RATIO_NUMERATOR;s->clock_ratio_denominator=SC_AUDIO_CLOCK_RATIO_DENOMINATOR;s->clock_remainder=g_phase_remainder;
  s->maximum_sync_master_delta=g_max_sync_master_delta;s->first_sync_master_delta=g_first_sync_master_delta;s->maximum_followup_sync_master_delta=g_max_followup_sync_master_delta;s->sync_calls=g_sync_calls;s->rendezvous_hash=g_rendezvous_hash;
  s->cpu_port_event_count=g_cpu_port_event_count;s->cpu_port_event_hash=g_cpu_port_event_hash;s->initialized=1u;return 1;
}

extern "C" int sc_static_apu_read_aram(uint32_t offset,void *output,size_t bytes){
  if(!g_acquired||!output||offset>65536u||bytes>65536u-offset)return 0;
  std::memcpy(output,SC_STATIC_SNES::smp.apuram+offset,bytes);
  return 1;
}

extern "C" int sc_static_apu_read_dsp_register(uint8_t address,uint8_t *value){
  if(!g_acquired||!value||address>=128u)return 0;
  /* Every public frame boundary/APUIO rendezvous has synchronized S-DSP, so
     this diagnostic read of the live register file is side-effect free. */
#ifdef RNRR_DSP_AMOSTRA
  *value=dspr_le(&g_dspr,address);return 1;
#endif
  return js_dsp_v10_33_read_register(&g_dsp,address,value)==JS_STOP_NONE;
}

extern "C" size_t sc_static_apu_snapshot_size(void){return sizeof(ApuSnapshotHeader)+sizeof(SC_STATIC_SNES::SMP)+65536u+8192u+sizeof(g_dsp);}
extern "C" int sc_static_apu_snapshot_save(void *data,size_t capacity){
  ApuSnapshotHeader h{};unsigned char *out=(unsigned char*)data;
  if(!g_acquired||!data||capacity<sc_static_apu_snapshot_size())return 0;
  std::memcpy(h.magic,"RNRAPU04",8u);h.version=4u;h.smp_size=(uint32_t)sizeof(SC_STATIC_SNES::SMP);h.aram_size=65536u;h.known_size=8192u;h.dsp_size=(uint32_t)sizeof(g_dsp);
  std::memcpy(h.cpu_registers,SC_STATIC_SNES::cpu.registers,4u);
  h.master=g_master;h.cycles=g_cycles;h.pcm_frames=g_pcm_frames;h.sync_calls=g_sync_calls;h.rendezvous_hash=g_rendezvous_hash;
  h.pcm_known_frames=g_pcm_known_frames;h.pcm_unknown_frames=g_pcm_unknown_frames;
  h.cpu_port_event_count=g_cpu_port_event_count;h.cpu_port_event_hash=g_cpu_port_event_hash;h.phase_remainder=g_phase_remainder;
  h.max_sync_master_delta=g_max_sync_master_delta;h.first_sync_master_delta=g_first_sync_master_delta;h.max_followup_sync_master_delta=g_max_followup_sync_master_delta;
  h.current_instruction_pc=g_current_instruction_pc;h.code_write_barriers=g_code_write_barriers;
  h.sdsp_primitive_steps=g_sdsp_primitive_steps;h.sdsp_primitive_hash=g_sdsp_primitive_hash;h.sdsp_brr_steps=g_sdsp_brr_steps;h.sdsp_brr_hash=g_sdsp_brr_hash;
  h.sdsp_static_failed=g_sdsp_static_failed;h.sdsp_fail_reason=g_sdsp_fail_reason;h.sdsp_fail_phase=g_sdsp_fail_phase;h.program_started=g_program_started?1u:0u;
  std::memcpy(out,&h,sizeof(h));out+=sizeof(h);std::memcpy(out,&SC_STATIC_SNES::smp,sizeof(SC_STATIC_SNES::smp));out+=sizeof(SC_STATIC_SNES::smp);
  std::memcpy(out,SC_STATIC_SNES::smp.apuram,65536u);out+=65536u;std::memcpy(out,SC_STATIC_SNES::smp.aram_known,8192u);out+=8192u;std::memcpy(out,&g_dsp,sizeof(g_dsp));return 1;
}
extern "C" int sc_static_apu_snapshot_load(const void *data,size_t size,char *error,size_t error_capacity){
  ApuSnapshotHeader h;const unsigned char *in=(const unsigned char*)data;uint8 *apuram,*known;
  if(!g_acquired||!data||size!=sc_static_apu_snapshot_size()){copy_error(error,error_capacity,"Static audio snapshot size is invalid.");return 0;}
  std::memcpy(&h,in,sizeof(h));in+=sizeof(h);
  if(std::memcmp(h.magic,"RNRAPU04",8u)!=0||h.version!=4u||h.smp_size!=sizeof(SC_STATIC_SNES::SMP)||h.aram_size!=65536u||h.known_size!=8192u||h.dsp_size!=sizeof(g_dsp)){copy_error(error,error_capacity,"Static audio snapshot is from another build.");return 0;}
  apuram=SC_STATIC_SNES::smp.apuram;known=SC_STATIC_SNES::smp.aram_known;std::memcpy(&SC_STATIC_SNES::smp,in,sizeof(SC_STATIC_SNES::smp));SC_STATIC_SNES::smp.apuram=apuram;SC_STATIC_SNES::smp.aram_known=known;in+=sizeof(SC_STATIC_SNES::smp);
  std::memcpy(apuram,in,65536u);in+=65536u;std::memcpy(known,in,8192u);in+=8192u;std::memcpy(&g_dsp,in,sizeof(g_dsp));g_dsp.aram=apuram;g_dsp.aram_known=known;std::memcpy(SC_STATIC_SNES::cpu.registers,h.cpu_registers,4u);
  g_master=h.master;g_cycles=h.cycles;g_pcm_frames=h.pcm_frames;g_sync_calls=h.sync_calls;g_rendezvous_hash=h.rendezvous_hash;
  g_pcm_known_frames=h.pcm_known_frames;g_pcm_unknown_frames=h.pcm_unknown_frames;
  g_cpu_port_event_count=h.cpu_port_event_count;g_cpu_port_event_hash=h.cpu_port_event_hash;g_phase_remainder=h.phase_remainder;
  g_max_sync_master_delta=h.max_sync_master_delta;g_first_sync_master_delta=h.first_sync_master_delta;g_max_followup_sync_master_delta=h.max_followup_sync_master_delta;
  g_current_instruction_pc=(uint16_t)h.current_instruction_pc;g_code_write_barriers=h.code_write_barriers;
  g_sdsp_primitive_steps=h.sdsp_primitive_steps;g_sdsp_primitive_hash=h.sdsp_primitive_hash;g_sdsp_brr_steps=h.sdsp_brr_steps;g_sdsp_brr_hash=h.sdsp_brr_hash;
  g_sdsp_static_failed=h.sdsp_static_failed;g_sdsp_fail_reason=h.sdsp_fail_reason;g_sdsp_fail_phase=h.sdsp_fail_phase;g_program_started=h.program_started!=0u;
  dsp_reinicia();   /* PS2: o estado e salvo no fim de uma sincronizacao (DSP em dia) */
  copy_error(error,error_capacity,"");return 1;
}
