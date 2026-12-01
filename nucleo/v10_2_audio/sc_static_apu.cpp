#include "sc_static_apu.h"
#include "sc_audio_clock_profile.h"
#include "../perfil.h"
#include "../medida.h"   /* v4d: -DRNRR_MEDE_PARTES */
#ifdef RNRR_MEDE_PARTES
namespace { struct MedParte { unsigned i; uint32_t t; explicit MedParte(unsigned k):i(k),t(med_agora()){} ~MedParte(){ g_medida[i]+=med_agora()-t; g_medida_vezes[i]++; } }; }
#define MED_ESCOPO(i) MedParte med_escopo_##i(i)
#else
#define MED_ESCOPO(i) do{}while(0)
#endif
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
#ifdef RNRR_SOM_SPU2
extern "C" {
#include "spu2/spu2_som.h"   /* v4b: spu2_som_aram_escrita (revisao v4f: com qualquer DSP) */
}
#endif
#include <cstdio>
#include <cstring>
namespace SC_STATIC_SNES { CPU cpu; }
/* PS2 v3q: ver sc_static_apu.h */
extern "C" { uint16_t sc_pc_atual=0xffc0u; uint8_t sc_programa_iniciado=0u; int sc_rastreio_instrucao=0; int sc_rastreio_aram=0; }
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
  MED_ESCOPO(MED_DRENO);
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
static int sync_base(uint64_t master,char *error,size_t cap);
/* PS2 v4b: fila da voz do locutor (veja locutor_byte): cada byte entra na ARAM no instante em
 * que entraria pelo protocolo; o SPC700 e o DSP andam ate esse instante antes da escrita (o DSP
 * le a amostra BRR do anel enquanto ela e escrita: sem isso ele leria bytes antes da hora). */
enum{LOCUTOR_FILA=128u};
/* sessao: aberta por locutor_pronto, fechada no reset, na carga do retrato e em toda escrita do
 * 65816 nas portas 0 e 1 (o fim do envio ou qualquer outra conversa com o driver); sem sessao o
 * byte nao entra na fila. A fila ja posta e aplicada mesmo assim (os bytes ja foram enviados). */
static struct{uint64_t quando[LOCUTOR_FILA];uint8_t valor[LOCUTOR_FILA];unsigned ini,n;uint64_t minimo;uint16_t proximo;uint8_t sessao;}g_loc_fila;
static uint16_t locutor_ponteiro(void){
  const uint8 *r=SC_STATIC_SNES::smp.apuram;
  return (uint16_t)(r[0xDBu]|((uint16_t)r[0xDCu]<<8));
}
static void locutor_aplica(uint8_t v){
  uint8 *r=SC_STATIC_SNES::smp.apuram;
  const uint16_t a=locutor_ponteiro();
  if(a<0x3900u||a>=0x3C17u||is_code_byte(a))return;   /* nao acontece: conferido na fila */
  r[a]=v;
#ifdef RNRR_SOM_SPU2
  spu2_som_aram_escrita(a);   /* v4a: a amostra escrita enquanto toca fica no EE */
#endif
#ifndef RNRR_SMP_RAPIDO
  SC_STATIC_SNES::smp.mark_aram_known(a);
#endif
  r[0xDBu]=(uint8)(a+1u);r[0xDCu]=(uint8)((a+1u)>>8);
}
int sync_impl(uint64_t master,char *error,size_t cap){

  while(g_loc_fila.n&&g_loc_fila.quando[g_loc_fila.ini]<=master){
    const unsigned i=g_loc_fila.ini;
    if(!sync_base(g_loc_fila.quando[i],error,cap))return 0;
    locutor_aplica(g_loc_fila.valor[i]);
    g_loc_fila.ini=(i+1u)%LOCUTOR_FILA;g_loc_fila.n--;
  }
  return sync_base(master,error,cap);
}
static int sync_base(uint64_t master,char *error,size_t cap){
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
#ifdef RNRR_MEDE_PARTES
    { const uint32_t d0=g_medida[MED_DSP],t0=med_agora();
      SC_STATIC_SNES::smp.enter();
      SC_STATIC_SNES::smp.timers_em_dia();
      g_medida[MED_SPC]+=(med_agora()-t0)-(g_medida[MED_DSP]-d0); g_medida_vezes[MED_SPC]++; }
#else
    SC_STATIC_SNES::smp.enter();
    SC_STATIC_SNES::smp.timers_em_dia();
#endif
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
extern "C" void sc_static_apu_release(void){std::memset(&g_loc_fila,0,sizeof(g_loc_fila));g_acquired=0;g_sink=nullptr;g_sink_context=nullptr;std::memset(&g_trace,0,sizeof(g_trace));sc_rastreio_instrucao=0;sc_rastreio_aram=0;}
extern "C" void sc_static_apu_reset(void){
  std::memset(&g_loc_fila,0,sizeof(g_loc_fila));   /* v4b */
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
extern "C" void sc_static_apu_set_trace_callbacks(const SCStaticTraceCallbacks *callbacks){if(callbacks)g_trace=*callbacks;else std::memset(&g_trace,0,sizeof(g_trace));sc_rastreio_instrucao=g_trace.instruction!=nullptr;sc_rastreio_aram=g_trace.aram_write!=nullptr;}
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
  MED_ESCOPO(MED_DSP);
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
#ifdef RNRR_CONTA_DSP
extern "C" unsigned long g_cd_le[128];
unsigned long g_cd_le[128];
extern "C" unsigned long g_cd[24];
#endif
#if defined(RNRR_DSP_AMOSTRA)&&defined(RNRR_SMP_RAPIDO)&&defined(RNRR_SOM_SPU2)&&!defined(RNRR_DSP_SEM_ATRASO)&&!defined(RNRR_CONFERIR)&&!defined(RNRR_DSP_EXATO)
/* v4j: o SPC700 le e escreve os registradores do DSP ~110 vezes por passo, e cada vez o DSP
 * andava antes (lotes de 1 amostra em 60% das vezes); o driver so le registradores que o DSP nao
 * muda (volume, pitch, SRCN, GAIN, MVOL, KOF) e 90% das escritas repetem o valor. Quando o DSP
 * pode ficar para depois (dspr_pode_atrasar), essas leituras e escritas nao o fazem andar: so o
 * relogio do SPU2 (paginas da ARAM escritas) vai para onde iria, para as escritas do SPC700 na
 * ARAM terem a mesma marca. -DRNRR_DSP_SEM_ATRASO volta ao de antes. */
#define RNRR_DSP_ATRASO 1
static bool dsp_atrasa(){
  if(!dspr_pode_atrasar(&g_dspr))return false;
  const uint32_t p=g_dsp_pendente+(SC_STATIC_SNES::smp.ciclos-g_dsp_ciclos);
  spu2_som_tempo(g_dspr.amostra+p/32u);
#ifdef RNRR_CONTA_DSP
  g_cd[22]++;
#endif
  return true;
}
static inline bool dsp_registrador_do_dsp(uint8_t a){a&=0x7fu;return (a&0x0fu)==0x08u||(a&0x0fu)==0x09u||a==0x7cu;}
#endif
extern "C" uint8_t sc_static_sdsp_read(uint8_t address){
#ifdef RNRR_CONTA_DSP
  g_cd_le[address&0x7fu]++;
#endif
#ifdef RNRR_DSP_ATRASO
  if(dsp_registrador_do_dsp(address)||!dsp_atrasa())
#endif
  dsp_em_dia();
#ifdef RNRR_DSP_AMOSTRA
  return dspr_le(&g_dspr,(uint8_t)(address&0x7fu));
#endif
  uint8_t value=0u;const js_stop_reason result=js_dsp_v10_33_read_register(&g_dsp,address,&value);
  if(result!=JS_STOP_NONE){g_sdsp_static_failed=1u;g_sdsp_fail_reason=(uint32_t)result;g_sdsp_fail_phase=js_dsp_v10_33_phase(&g_dsp);}return value;
}
extern "C" void sc_static_sdsp_write(uint8_t address,uint8_t value){
#if defined(RNRR_CONTA_DSP)&&defined(RNRR_DSP_AMOSTRA)
  g_cd[20]++; if(dspr_le(&g_dspr,address)==value&&(address&0x7fu)!=0x4cu&&(address&0x7fu)!=0x7cu)g_cd[21]++;
#endif
#ifdef RNRR_DSP_ATRASO
  /* o mesmo valor (fora KON, que dispara de novo, e os que o DSP muda): nada muda no DSP */
  if(!dsp_registrador_do_dsp(address)&&(address&0x7fu)!=0x4cu&&dspr_le(&g_dspr,address)==value&&dsp_atrasa())return;
#endif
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
  if(p<2u)g_loc_fila.sessao=0;   /* v4b: o fim do envio (ou outra conversa) fecha a sessao do locutor */
  SC_STATIC_SNES::cpu.port_write((uint8)p,v);record_cpu_port(1u,m,p,v);return 1;
}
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

/* PS2 v4b: voz do locutor sem a troca byte a byte (80:FC4F e 80:FC94 do 65816).
 * No driver, S_05C8 recebe cada byte pela porta 1 com um contador na porta 0 e grava em [$DB]
 * (anel 3900-3C17, a amostra BRR que a voz 0 toca); quando o contador volta a 0 ele confere a
 * volta do anel, marca o bloco final (3C0F) e, no primeiro pedaco, toca a voz (S_04D6).
 * O driver fica dentro da recepcao o envio inteiro: no SNES ele nao le o temporizador 2 nesse
 * tempo (contador de 4 bits, estoura) e o tempo da musica depende disso; tem de continuar igual.
 * Entao o primeiro byte vai pelo protocolo, e
 * locutor_pronto(x) confere que o driver recebeu o contador x (eco e porta 0 iguais a x, X = x,
 * Y = 0) e esta na espera do proximo (05DA/05DC, CMP X,$F4 / BEQ) ou a caminho dela sem desvio
 * (05D6 MOV [$DB]+Y,A / 05D8 INCW $DB, que rodam antes do primeiro byte da fila); os bytes do meio sao gravados por
 * locutor_byte onde a recepcao gravaria (MOV [$DB]+Y,A / INCW $DB, com Y = 0) sem o driver
 * rodar, e o ultimo volta pelo protocolo (o driver recebe e faz o fim). */
extern "C" int sc_static_apu_locutor_pronto(uint8_t x){
  g_loc_fila.sessao=0;
  if(!g_acquired||!sc_programa_iniciado||sc_rastreio_instrucao||!x||g_loc_fila.n)return 0;
  const uint16_t pc=sc_pc_atual;
  /* o INCW do byte x ainda vai rodar: em 05D6 (gravacao feita ou nao) ou no meio do 05D8;
   * com opcode_cycle 0 a instrucao sc_pc_atual ja terminou */
  const unsigned falta_gravar=(pc==0x05D6u||(pc==0x05D8u&&SC_STATIC_SNES::smp.opcode_cycle!=0u))?1u:0u;
  if(pc!=0x05D6u&&pc!=0x05D8u&&pc!=0x05DAu&&pc!=0x05DCu)return 0;
  if(SC_STATIC_SNES::smp.regs.x!=x||SC_STATIC_SNES::smp.regs.B.y!=0u)return 0;
  if(SC_STATIC_SNES::cpu.port_read(0)!=x||SC_STATIC_SNES::smp.apuram[0xF4u]!=x)return 0;
  const uint16_t p=locutor_ponteiro(),a=(uint16_t)(p+falta_gravar);
  if(p<0x3900u||a<0x3900u||a>=0x3C17u||is_code_byte(a))return 0;
  /* o primeiro byte da fila so depois de 05D6/05D8 (13 ciclos do SPC700, ~273 do relogio mestre) */
  g_loc_fila.minimo=g_master+(falta_gravar?320u:0u);
  g_loc_fila.proximo=a;g_loc_fila.sessao=1;
  return 1;
}
/* Poe o byte na fila para o instante master (crescente; a fila e aplicada pelo sync_impl).
 * O ponteiro do driver ($DB/$DC) anda quando o byte e aplicado, como no MOV [$DB]+Y,A /
 * INCW $DB; o driver esta parado esperando o contador e nao o le ate o ultimo byte. */
extern "C" int sc_static_apu_locutor_byte(uint64_t master,uint8_t v){
  const uint16_t a=g_loc_fila.proximo;
  if(!g_loc_fila.sessao||g_loc_fila.n>=LOCUTOR_FILA||master<g_master||master<g_loc_fila.minimo||a<0x3900u||a>=0x3C17u||is_code_byte(a))return 0;   /* o ultimo byte do anel fica com o driver */
  if(g_loc_fila.n&&master<g_loc_fila.quando[(g_loc_fila.ini+g_loc_fila.n-1u)%LOCUTOR_FILA])return 0;
  const unsigned k=(g_loc_fila.ini+g_loc_fila.n)%LOCUTOR_FILA;
  g_loc_fila.quando[k]=master;g_loc_fila.valor[k]=v;g_loc_fila.n++;
  g_loc_fila.proximo=(uint16_t)(a+1u);
  return 1;
}
extern "C" int sc_static_apu_locutor_sessao(void){return g_loc_fila.sessao&&g_loc_fila.proximo<0x3C17u;}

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
  if(g_loc_fila.n)return 0;   /* v4b: bytes do locutor ainda na fila (no meio de um envio): tente no proximo quadro */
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
  std::memset(&g_loc_fila,0,sizeof(g_loc_fila));   /* v4b: o retrato e gravado sem fila do locutor */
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
/* v4h: bytes de codigo do driver, para a escrita rapida do SPC700 (fora do namespace anonimo) */
extern "C" { extern const uint8_t *const sc_codigo_bitmap; const uint8_t *const sc_codigo_bitmap=sc_smp_aot_code_bitmap; }
