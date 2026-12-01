#include "v10_2_ppu.h"
#include <string.h>
#include "perfil.h"

/* Current-state SNES renderer adapted from the mature Top Gear static-core
 * architecture. Rock n' Roll Racing's own PPU register/VRAM/OAM/CGRAM state is
 * the only rendering input; reference-game constants and gameplay knowledge
 * are not present here. Modes 0-6, Mode 7, OBJ, windows, main/sub screen,
 * color math, brightness and forced blank share this target-owned path. */

typedef struct TgPixel { uint16_t color; uint8_t palette_index,priority,layer,obj_palette,transparent; } TgPixel;
typedef struct TgObject { uint16_t x; uint8_t y,character,name_select,palette,priority,hflip,vflip,width,height,index; } TgObject;
typedef struct TgObjectLine { TgObject object; uint8_t line; } TgObjectLine;
typedef struct TgObjectTile { uint16_t x; uint8_t priority,palette,hflip; uint32_t data; } TgObjectTile;

static JSV10_2Ppu *g_i;
static uint8_t regv(uint16_t a){return g_i->registers[a-0x2100u];}
static uint16_t vr16(uint32_t a){return (uint16_t)(g_i->vram[a&0xffffu]|((uint16_t)g_i->vram[(a+1u)&0xffffu]<<8));}
static uint16_t cg(unsigned n){return (uint16_t)(g_i->cgram[n&255u]&0x7fffu);}
static uint16_t bright(uint16_t c,unsigned b){unsigned r=c&31u,g=(c>>5)&31u,bl=(c>>10)&31u;r=r*b/15u;g=g*b/15u;bl=bl*b/15u;return(uint16_t)(r|(g<<5)|(bl<<10));}
static uint16_t cadd(uint16_t a,uint16_t b,int half){unsigned ar=a&31u,ag=(a>>5)&31u,ab=(a>>10)&31u,br=b&31u,bg=(b>>5)&31u,bb=(b>>10)&31u;unsigned r=ar+br,g=ag+bg,bl=ab+bb;if(half){r>>=1;g>>=1;bl>>=1;}else{if(r>31)r=31;if(g>31)g=31;if(bl>31)bl=31;}return(uint16_t)(r|(g<<5)|(bl<<10));}
static uint16_t csub(uint16_t a,uint16_t b,int half){int r=(int)(a&31u)-(int)(b&31u),g=(int)((a>>5)&31u)-(int)((b>>5)&31u),bl=(int)((a>>10)&31u)-(int)((b>>10)&31u);if(r<0)r=0;if(g<0)g=0;if(bl<0)bl=0;if(half){r>>=1;g>>=1;bl>>=1;}return(uint16_t)(r|(g<<5)|(bl<<10));}
static unsigned bpp(unsigned mode,unsigned l){static const uint8_t t[7][4]={{2,2,2,2},{4,4,2,0},{4,4,0,0},{8,4,0,0},{8,2,0,0},{4,2,0,0},{4,0,0,0}};return mode<7&&l<4?t[mode][l]:0;}
static uint8_t bgpri(unsigned mode,unsigned l,unsigned hi,int bg3hi){static const uint8_t m0[4][2]={{8,11},{7,10},{2,5},{1,4}},m1[4][2]={{6,9},{5,8},{1,3},{0,0}},mx[4][2]={{3,9},{1,7},{0,0},{0,0}},m6[4][2]={{3,9},{0,0},{0,0},{0,0}};if(mode==0)return m0[l][hi!=0];if(mode==1){if(l==2&&hi&&bg3hi)return 11;return m1[l][hi!=0];}if(mode>=2&&mode<=5)return mx[l][hi!=0];if(mode==6)return m6[l][hi!=0];return 0;}
static uint8_t objpri(unsigned mode,unsigned p){static const uint8_t m0[4]={3,6,9,12},m1[4]={2,4,7,10},mx[4]={2,4,6,8},m7a[4]={1,3,4,5},m7b[4]={2,4,6,7};p&=3;if(mode==0)return m0[p];if(mode==1)return m1[p];if(mode==7)return (regv(0x2133u)&0x40u)?m7b[p]:m7a[p];return mx[p];}
static uint16_t direct_color(uint8_t pal,uint8_t px){unsigned r=((px&7u)<<2)|((pal&1u)<<1),g=((px&0x38u)>>1)|((pal&2u)<<3),b=((px&0xc0u)>>3)|((pal&4u)<<2);return(uint16_t)((r&31u)|((g&31u)<<5)|((b&31u)<<10));}

static uint16_t bg_map_entry(unsigned l,unsigned wx,unsigned wy,unsigned ts){
    uint8_t sc=regv((uint16_t)(0x2107u+l));
    unsigned mw=(sc&1u)?64u:32u,mh=(sc&2u)?64u:32u;
    unsigned tx=(wx%(mw*ts))/ts,ty=(wy%(mh*ts))/ts;
    unsigned screen=(ty>>5)*(mw==64u?2u:1u)+(tx>>5);
    uint32_t mapbase=(uint32_t)(sc&0xfcu)<<9;
    uint32_t mapaddr=mapbase+screen*0x800u+(((ty&31u)*32u+(tx&31u))*2u);
    return vr16(mapaddr);
}

/*
 * SNES offset-per-tile source lookup.  In modes 2/4/6 BG3 is not drawn as a
 * normal layer; its tilemap supplies per-column offsets for BG1/BG2.  This is
 * the functional/current-state equivalent of the accurate PPU's BG3
 * fetchOffset(0) and fetchOffset(8) operations.  Exact fetch-pipeline timing
 * remains a later scanline-history certification concern.
 */
static uint16_t bg3_opt_word(unsigned sample_x,unsigned row_y){
    uint8_t sc=regv(0x2109u);
    unsigned mw=(sc&1u)?64u:32u,mh=(sc&2u)?64u:32u;
    unsigned ts=(regv(0x2105u)&0x40u)?16u:8u;
    unsigned ww=mw*ts,wh=mh*ts;
    unsigned wx=((sample_x&~7u)+(g_i->bg_scroll[4]&~7u))%ww;
    unsigned wy=(row_y+g_i->bg_scroll[5])%wh;
    return bg_map_entry(2u,wx,wy,ts);
}

static void apply_offset_per_tile(unsigned mode,unsigned l,unsigned sample_x,unsigned sample_y,unsigned *wx,unsigned *wy){
    uint16_t hlookup,vlookup;
    unsigned valid;
    if(l>=2u||(mode!=2u&&mode!=4u&&mode!=6u))return;
    hlookup=bg3_opt_word(sample_x,0u);
    vlookup=bg3_opt_word(sample_x,8u);
    valid=1u<<(13u+l);
    if(mode==4u){
        if(hlookup&valid){
            if((hlookup&0x8000u)==0u)*wx=sample_x+(hlookup&~7u)+(g_i->bg_scroll[l*2u]&7u);
            else *wy=sample_y+vlookup;
        }
    }else{
        if(hlookup&valid)*wx=sample_x+(hlookup&~7u)+(g_i->bg_scroll[l*2u]&7u);
        if(vlookup&valid)*wy=sample_y+vlookup;
    }
}

/* Generic tiled fetch for modes 0-6. */
static int tiled_pixel(unsigned l,unsigned x,unsigned y,TgPixel *p){
    unsigned mode=regv(0x2105u)&7u,bb=bpp(mode,l),sample_x=x,sample_y=y,mosaic=((unsigned)regv(0x2106u)>>4)+1u;
    uint8_t sc,nba,pg,color=0;
    unsigned ts,mw,mh,ww,wh,wx,wy,tx,ty,px,py,screen;
    uint32_t mapbase,charbase,mapaddr,row;
    uint16_t e,tile;
    unsigned bit,plane;
    memset(p,0,sizeof(*p));p->transparent=1;
    if(l>=4||!bb)return 1;
    if((regv(0x2106u)&(1u<<l))&&mosaic>1){sample_x-=sample_x%mosaic;sample_y-=sample_y%mosaic;}
    sc=regv((uint16_t)(0x2107u+l));mw=(sc&1)?64:32;mh=(sc&2)?64:32;mapbase=(uint32_t)(sc&0xfcu)<<9;
    nba=regv(l<2?0x210bu:0x210cu);charbase=(uint32_t)((l&1)?(nba>>4):(nba&15u))<<13;
    ts=(regv(0x2105u)&(uint8_t)(0x10u<<l))?16:8;if(mode==5||mode==6)ts=16;
    ww=mw*ts;wh=mh*ts;
    wx=sample_x+g_i->bg_scroll[l*2u];wy=sample_y+g_i->bg_scroll[l*2u+1u];
    apply_offset_per_tile(mode,l,sample_x,sample_y,&wx,&wy);
    wx%=ww;wy%=wh;
    tx=wx/ts;ty=wy/ts;px=wx%ts;py=wy%ts;screen=(ty>>5)*(mw==64?2u:1u)+(tx>>5);
    mapaddr=mapbase+screen*0x800u+(((ty&31u)*32u+(tx&31u))*2u);e=vr16(mapaddr);tile=(uint16_t)(e&0x3ffu);pg=(uint8_t)((e>>10)&7u);
    if(e&0x4000u) px=ts-1u-px;
    if(e&0x8000u) py=ts-1u-py;
    if(ts==16){tile=(uint16_t)((tile+(px>>3)+((py>>3)<<4))&0x3ffu);px&=7;py&=7;}
    row=charbase+(uint32_t)tile*(bb*8u)+py*2u;bit=7u-px;
    for(plane=0;plane<bb;plane++){uint32_t a=row+(plane>>1)*16u+(plane&1u);color|=(uint8_t)(((g_i->vram[a&0xffffu]>>bit)&1u)<<plane);}
    if(!color)return 1;
    p->transparent=0;p->priority=bgpri(mode,l,(e>>13)&1u,(regv(0x2105u)&8u)!=0);p->layer=(uint8_t)l;p->palette_index=color;
    if(bb==2){unsigned base=mode==0?l*32u:0u;p->palette_index=(uint8_t)(base+pg*4u+color);p->color=cg(p->palette_index);}
    else if(bb==4){p->palette_index=(uint8_t)(pg*16u+color);p->color=cg(p->palette_index);}
    else{p->palette_index=color;p->color=(regv(0x2130u)&1u)?direct_color(pg,color):cg(color);}
    return 1;
}

/* Mode 7 affine matrix, centre/scroll, flip and repeat. */
static int32_t clip13(int32_t n){return (n&0x2000)?(n|~1023):(n&1023);}
static int mode7_pixel(unsigned l,unsigned x,unsigned y,TgPixel *p){int32_t a=(int16_t)g_i->mode7_matrix[0],b=(int16_t)g_i->mode7_matrix[1],c=(int16_t)g_i->mode7_matrix[2],d=(int16_t)g_i->mode7_matrix[3],hc=(int16_t)(g_i->mode7_center_x<<3)>>3,vc=(int16_t)(g_i->mode7_center_y<<3)>>3,ho=(int16_t)(g_i->mode7_hscroll<<3)>>3,vo=(int16_t)(g_i->mode7_vscroll<<3)>>3;int32_t xx=(int32_t)x,yy=(int32_t)y,ox,oy,px,py;uint16_t ta,pa;uint8_t tile,pal;unsigned repeat=(regv(0x211au)>>6)&3u;int oob;memset(p,0,sizeof(*p));p->transparent=1;if(l>1)return 1;if(l==1&&(regv(0x2133u)&0x40u)==0)return 1;if(regv(0x211au)&1u)xx=255-xx;if(regv(0x211au)&2u)yy=255-yy;ox=(a*clip13(ho-hc)&~63)+(b*clip13(vo-vc)&~63)+(b*yy&~63)+(hc<<8);oy=(c*clip13(ho-hc)&~63)+(d*clip13(vo-vc)&~63)+(d*yy&~63)+(vc<<8);px=(ox+a*xx)>>8;py=(oy+c*xx)>>8;oob=((px|py)&~1023)!=0;ta=(uint16_t)((((uint32_t)py>>3)&0x7fu)<<7|(((uint32_t)px>>3)&0x7fu));pa=(uint16_t)(((uint32_t)py&7u)<<3|((uint32_t)px&7u));tile=(repeat==3&&oob)?0:g_i->vram[((uint32_t)ta*2u)&0xffffu];pal=(repeat==2&&oob)?0:g_i->vram[(((uint32_t)((uint16_t)tile<<6|pa)*2u)+1u)&0xffffu];if(!pal)return 1;p->transparent=0;p->layer=(uint8_t)l;if(l==0){p->priority=(regv(0x2133u)&0x40u)?3u:2u;}else{p->priority=(pal&0x80u)?5u:1u;pal&=0x7fu;}p->palette_index=pal;p->color=cg(pal);return 1;}

static uint8_t sw(unsigned m){static const uint8_t v[8]={8,8,8,16,16,32,16,16};return v[m&7];}static uint8_t sh(unsigned m){static const uint8_t v[8]={8,8,8,16,16,32,32,32};return v[m&7];}static uint8_t lw(unsigned m){static const uint8_t v[8]={16,32,64,32,64,64,32,32};return v[m&7];}static uint8_t lh(unsigned m){static const uint8_t v[8]={16,32,64,32,64,64,64,32};return v[m&7];}
/* OBJ/OAM path.  Rendering is derived solely from the target's OAM, VRAM,
 * CGRAM and PPU registers; there are no game-state or slot assumptions. */
static TgObject decobj(unsigned n){TgObject o;uint8_t hi=g_i->oam[512u+n/4u],pair=(uint8_t)((hi>>((n&3u)*2u))&3u),at=g_i->oam[n*4u+3u],sel=regv(0x2101u),large=(pair>>1)&1u,sm=sel>>5;o.x=(uint16_t)(g_i->oam[n*4u]|((pair&1u)<<8));o.y=(uint8_t)(g_i->oam[n*4u+1u]+1u);o.character=g_i->oam[n*4u+2u];o.name_select=at&1u;o.palette=(at>>1)&7u;o.priority=(at>>4)&3u;o.hflip=(at>>6)&1u;o.vflip=(at>>7)&1u;o.width=large?lw(sm):sw(sm);o.height=large?lh(sm):sh(sm);o.index=(uint8_t)n;return o;}
/* PS2: os 128 sprites decodificados ficam guardados enquanto a OAM e o $2101 nao mudam
 * (decobj so le a OAM e o $2101); antes eram decodificados de novo a cada linha. */
static TgObject g_obj[128];
static uint32_t g_obj_versao,g_obj_geracao;
static int g_obj_sel=-1;
static const JSV10_2Ppu *g_obj_ppu;
#ifndef RNRR_PPU_ANTIGA
static void obj_mascaras(const TgObject *objs);
#endif
static const TgObject *objs_decodificados(void){
    unsigned n;
#ifndef RNRR_PPU_ANTIGA
    if(g_obj_ppu==g_i&&g_obj_geracao==g_i->ps2_geracao&&g_obj_versao==g_i->ps2_versao_oam&&g_obj_sel==(int)regv(0x2101u))return g_obj;
#endif
    for(n=0;n<128u;n++)g_obj[n]=decobj(n);
#ifndef RNRR_PPU_ANTIGA
    obj_mascaras(g_obj);   /* v3w: objetos de cada linha (objline) */
#endif
    g_obj_ppu=g_i;g_obj_geracao=g_i->ps2_geracao;g_obj_versao=g_i->ps2_versao_oam;g_obj_sel=regv(0x2101u);
    return g_obj;
}
/* PS2 v3u: faixa de x com OBJ na ultima linha calculada (x0 > x1: nenhum), para o desenho pelo GS */
static unsigned g_obj_x0=256u,g_obj_x1=0u;
#ifdef RNRR_PPU_ANTIGA
static void objline(unsigned y,uint8_t pals[256],uint8_t pris[256]){TgObjectLine items[32];TgObjectTile tiles[34];unsigned ic=0,tc=0,scan,i,t,p;uint8_t sel=regv(0x2101u);unsigned first=g_i->enable_oam_priority?((unsigned)g_i->internal_oam_address>>1)&127u:0u;const TgObject*objs=objs_decodificados();memset(pals,0,256);memset(pris,0,256);unsigned fx0=256u,fx1=0u;for(scan=0;scan<128;scan++){unsigned n=(first+scan)&127u;TgObject o=objs[n];uint8_t line=(uint8_t)((y+1u-o.y)&0xffu);if((o.x<=256u||(uint32_t)o.x+o.width-1u>=512u)&&line<o.height){if(ic>=32){g_i->range_over=1u;break;}items[ic].object=o;items[ic].line=line;ic++;}}for(i=ic;i>0;i--){TgObject o=items[i-1].object;unsigned yy=items[i-1].line,xx=o.x&511u,base=(sel&7u)<<13,cx=o.character&15u,cy,tw,tx;if(o.vflip){if(o.width==o.height)yy=o.height-1u-yy;else if(yy<o.width)yy=o.width-1u-yy;else yy=o.width+(o.width-1u)-(yy-o.width);}if(o.name_select)base+=(1u+((sel>>3)&3u))<<12;cy=(((o.character>>4)+(yy>>3))&15u)<<4;tw=o.width>>3;for(tx=0;tx<tw;tx++){unsigned ox=(xx+(tx<<3))&511u,mx,ad,a0,a1;uint16_t w0,w1;if(xx!=256u&&ox>=256u&&ox+7u<512u)continue;mx=o.hflip?tw-1u-tx:tx;ad=base+((cy+((cx+mx)&15u))<<4);ad=(ad&0xfff0u)+(yy&7u);a0=(ad*2u)&0xffffu;a1=((ad+8u)*2u)&0xffffu;w0=vr16(a0);w1=vr16(a1);if(tc>=34){g_i->time_over=1u;break;}tiles[tc].x=(uint16_t)ox;tiles[tc].priority=o.priority;tiles[tc].palette=(uint8_t)(128u+(o.palette<<4));tiles[tc].hflip=o.hflip;tiles[tc].data=(uint32_t)w0|((uint32_t)w1<<16);tc++;}if(tc>=34){g_i->time_over=1u;break;}}for(t=0;t<tc;t++){unsigned xx=tiles[t].x;for(p=0;p<8;p++){unsigned shift;uint8_t col;xx&=511u;if(xx<256u){shift=tiles[t].hflip?p:7u-p;col=(uint8_t)(((tiles[t].data>>shift)&1u)|(((tiles[t].data>>(shift+8u))&1u)<<1)|(((tiles[t].data>>(shift+16u))&1u)<<2)|(((tiles[t].data>>(shift+24u))&1u)<<3));if(col){pals[xx]=(uint8_t)(tiles[t].palette+col);pris[xx]=tiles[t].priority;if(xx<fx0)fx0=xx;if(xx>fx1)fx1=xx;}}xx++;}}g_obj_x0=fx0;g_obj_x1=fx1;}
#else
/* PS2 v3w: o mesmo objline (mesma ordem, mesmos limites de 32 objetos e 34 tiles, mesmas
 * flags), com duas trocas:
 *  - os objetos da linha saem de uma mascara de 128 bits por linha, montada quando os objetos
 *    decodificados mudam (objs_decodificados); antes os 128 eram conferidos em toda linha.
 *    A mascara tem o objeto n na linha y quando ((y+1-o.y)&255) < o.height e o teste de x
 *    passa (os dois testes do laco original; nenhum depende da linha alem disso);
 *  - as 8 cores de um tile saem de uma tabela (cada byte do plano espalhado em 8 bytes, um por
 *    ponto); um tile sem nenhum ponto na linha nao escreve nada (como antes). */
static uint32_t g_obj_linhas[256][4];
static uint64_t g_esp_obj[256];   /* byte k = bit (7-k): a cor do ponto k; espelhado, a do ponto 7-k */
static int g_esp_obj_ok;
static void obj_mascaras(const TgObject *objs){
    unsigned n,k;
    memset(g_obj_linhas,0,sizeof(g_obj_linhas));
    for(n=0;n<128u;n++){
        const TgObject *o=&objs[n];
        if(!(o->x<=256u||(uint32_t)o->x+o->width-1u>=512u))continue;
        for(k=0;k<o->height;k++){const unsigned y=(o->y+k-1u)&0xffu;g_obj_linhas[y][n>>5]|=1u<<(n&31u);}
    }
}
static unsigned obj_ctz(uint32_t b){   /* b != 0; de Bruijn (o R5900 nao tem ctz) */
    static const uint8_t t[32]={0,1,28,2,29,14,24,3,30,22,20,15,25,17,4,8,31,27,13,23,21,19,16,7,26,12,18,6,11,5,10,9};
    return t[((b&(0u-b))*0x077CB531u)>>27];
}
static void objline(unsigned y,uint8_t pals[256],uint8_t pris[256]){
    TgObjectLine items[32];TgObjectTile tiles[34];unsigned ic=0,tc=0,i,t,p,parte;uint8_t sel=regv(0x2101u);
    unsigned first=g_i->enable_oam_priority?((unsigned)g_i->internal_oam_address>>1)&127u:0u;
    const TgObject*objs=objs_decodificados();const uint32_t *mk=g_obj_linhas[y&0xffu];
    unsigned fx0=256u,fx1=0u;int cheio=0;   /* 33o objeto na linha: range_over e para (como o break) */
    memset(pals,0,256);memset(pris,0,256);
    if(!g_esp_obj_ok){unsigned b,k;for(b=0;b<256u;b++){uint64_t a=0;for(k=0;k<8u;k++)a|=(uint64_t)((b>>(7u-k))&1u)<<(8u*k);g_esp_obj[b]=a;}g_esp_obj_ok=1;}
    /* objetos na ordem first..127, 0..first-1 (como scan 0..127 com n = (first+scan)&127) */
    for(parte=0;parte<2u&&!cheio;parte++){
        const unsigned lo=parte?0u:first,hi=parte?first:128u;unsigned w;
        for(w=lo>>5;w<4u&&(w<<5)<hi;w++){
            uint32_t bits=mk[w];
            if(!bits)continue;
            if((w<<5)<lo)bits&=~0u<<(lo&31u);
            if(hi<(w<<5)+32u)bits&=(1u<<(hi&31u))-1u;
            while(bits){
                const unsigned n=(w<<5)+obj_ctz(bits);const TgObject *o=&objs[n];
                bits&=bits-1u;
                if(ic>=32){g_i->range_over=1u;cheio=1;break;}
                items[ic].object=*o;items[ic].line=(uint8_t)((y+1u-o->y)&0xffu);ic++;
            }
            if(cheio)break;
        }
    }
    for(i=ic;i>0;i--){TgObject o=items[i-1].object;unsigned yy=items[i-1].line,xx=o.x&511u,base=(sel&7u)<<13,cx=o.character&15u,cy,tw,tx;if(o.vflip){if(o.width==o.height)yy=o.height-1u-yy;else if(yy<o.width)yy=o.width-1u-yy;else yy=o.width+(o.width-1u)-(yy-o.width);}if(o.name_select)base+=(1u+((sel>>3)&3u))<<12;cy=(((o.character>>4)+(yy>>3))&15u)<<4;tw=o.width>>3;for(tx=0;tx<tw;tx++){unsigned ox=(xx+(tx<<3))&511u,mx,ad,a0,a1;uint16_t w0,w1;if(xx!=256u&&ox>=256u&&ox+7u<512u)continue;mx=o.hflip?tw-1u-tx:tx;ad=base+((cy+((cx+mx)&15u))<<4);ad=(ad&0xfff0u)+(yy&7u);a0=(ad*2u)&0xffffu;a1=((ad+8u)*2u)&0xffffu;w0=vr16(a0);w1=vr16(a1);if(tc>=34){g_i->time_over=1u;break;}tiles[tc].x=(uint16_t)ox;tiles[tc].priority=o.priority;tiles[tc].palette=(uint8_t)(128u+(o.palette<<4));tiles[tc].hflip=o.hflip;tiles[tc].data=(uint32_t)w0|((uint32_t)w1<<16);tc++;}if(tc>=34){g_i->time_over=1u;break;}}
    for(t=0;t<tc;t++){
        const uint32_t d=tiles[t].data;const uint64_t *e=g_esp_obj;
        uint64_t cores;unsigned xx=tiles[t].x,sh,dsh;
        if(!d)continue;   /* nenhum ponto do tile nesta linha (cada bit vira um ponto) */
        cores=e[d&0xffu]|(e[(d>>8)&0xffu]<<1)|(e[(d>>16)&0xffu]<<2)|(e[d>>24]<<3);
        /* ponto p: byte p da tabela (bit 7-p); espelhado, byte 7-p (bit p), como o shift original */
        if(tiles[t].hflip){sh=56u;dsh=(unsigned)-8;}else{sh=0u;dsh=8u;}
        for(p=0;p<8;p++,sh+=dsh){
            xx&=511u;
            if(xx<256u){const uint8_t col=(uint8_t)(cores>>sh);if(col){pals[xx]=(uint8_t)(tiles[t].palette+col);pris[xx]=tiles[t].priority;if(xx<fx0)fx0=xx;if(xx>fx1)fx1=xx;}}
            xx++;
        }
    }
    g_obj_x0=fx0;g_obj_x1=fx1;
}
#endif
static uint8_t wnib(unsigned l){if(l<2)return(uint8_t)((regv(0x2123u)>>(l*4u))&15u);if(l<4)return(uint8_t)((regv(0x2124u)>>((l-2u)*4u))&15u);if(l==4)return regv(0x2125u)&15u;return regv(0x2125u)>>4;}static unsigned wlogic(unsigned l){if(l<4)return(regv(0x212au)>>(l*2u))&3u;if(l==4)return regv(0x212bu)&3u;return(regv(0x212bu)>>2)&3u;}static int inside(unsigned x,unsigned a,unsigned b){return a<=b&&x>=a&&x<=b;}static int wmask(unsigned l,unsigned x){uint8_t n=wnib(l);int e1=(n&2)!=0,e2=(n&8)!=0,v1=inside(x,regv(0x2126u),regv(0x2127u)),v2=inside(x,regv(0x2128u),regv(0x2129u));unsigned q;if(!e1&&!e2)return 0;if(n&1)v1=!v1;if(n&4)v2=!v2;if(!e1)return v2;if(!e2)return v1;q=wlogic(l);if(q==0)return v1||v2;if(q==1)return v1&&v2;if(q==2)return v1!=v2;return v1==v2;}static int applies(unsigned s,int in){if(s==0)return 0;if(s==1)return!in;if(s==2)return in;return 1;}
static TgPixel screenpx(unsigned mask,unsigned wen,unsigned x,unsigned y,uint8_t opal,uint8_t opri){TgPixel best;unsigned mode=regv(0x2105u)&7u,l;memset(&best,0,sizeof(best));best.color=cg(0);best.layer=5;for(l=0;l<4;l++){TgPixel c;if((mask&(1u<<l))==0)continue;if((wen&(1u<<l))&&wmask(l,x))continue;if(mode==7){if(!mode7_pixel(l,x,y,&c))continue;}else{if(!bpp(mode,l)||!tiled_pixel(l,x,y,&c))continue;}if(!c.transparent&&c.priority>best.priority)best=c;}if((mask&0x10u)&&opal){uint8_t pr=objpri(mode,opri);if(!((wen&0x10u)&&wmask(4,x))&&pr>best.priority){best.color=cg(opal);best.palette_index=opal;best.priority=pr;best.layer=4;best.obj_palette=(uint8_t)((opal-128u)>>4);}}return best;}

/* ---------------------------------------------------------------------------
 * PS2: desenho por linha. O screenpx acima busca cada camada pixel a pixel (mapa,
 * bloco e planos de novo a cada ponto) e duas vezes quando a sub-tela esta ligada.
 * Aqui cada camada vira uma linha de TgPixel uma vez so, com o MESMO calculo do
 * tiled_pixel (o mapa so e relido quando muda o bloco; os planos quando muda o
 * bloco ou a linha dele), e as janelas viram mascaras por linha. A composicao
 * segue o screenpx passo a passo, entao a imagem e a mesma (CRC conferido contra
 * a base no testes/bench_pc.c). Mosaico, offset-por-bloco (modos 2/4/6) e modo 7
 * usam o caminho antigo, ponto a ponto. -DRNRR_PPU_ANTIGA volta ao desenho da base.
 * ------------------------------------------------------------------------- */
/* Linha de uma camada em dois vetores: pri (0 = nao aparece) e col (cor BGR555).
 * Transparente vira pri 0, e um ponto de prioridade 0 tambem nunca aparece: o
 * screenpx so troca o fundo (prioridade 0) por prioridade MAIOR. */
static uint8_t g_pri[4][256];
static uint16_t g_col[4][256];
static uint8_t g_win[6][256];
static uint64_t g_espalha[256];
static int g_espalha_pronto;
static void tg_para_linha(const TgPixel *t,uint8_t *pri,uint16_t *col){*pri=t->transparent?0u:t->priority;*col=t->color;}
static void bg_linha(unsigned l,unsigned y,uint8_t *pri,uint16_t *col){
    unsigned mode=regv(0x2105u)&7u,bb=bpp(mode,l),mosaic=((unsigned)regv(0x2106u)>>4)+1u,x;
    uint8_t sc,nba,prio[2];
    unsigned ts,tsh,mw,mh,ww,wh,wy,ty,pyb,hs,last_tx=~0u,last_key=~0u,tile0=0,pg=0,hf=0,vf=0,base2;
    uint32_t mapbase,charbase;
    uint64_t cores8=0;
    uint16_t e=0;
    if(!bb){memset(pri,0,256);return;}
    if(((regv(0x2106u)&(1u<<l))&&mosaic>1)||(l<2u&&(mode==2u||mode==4u||mode==6u))){
        for(x=0;x<256u;x++){TgPixel t;tiled_pixel(l,x,y,&t);tg_para_linha(&t,&pri[x],&col[x]);}
        return;
    }
    sc=regv((uint16_t)(0x2107u+l));mw=(sc&1)?64:32;mh=(sc&2)?64:32;mapbase=(uint32_t)(sc&0xfcu)<<9;
    nba=regv(l<2?0x210bu:0x210cu);charbase=(uint32_t)((l&1)?(nba>>4):(nba&15u))<<13;
    ts=(regv(0x2105u)&(uint8_t)(0x10u<<l))?16:8;if(mode==5||mode==6)ts=16;
    /* ts (8 ou 16), ww e wh (32 ou 64 blocos) sao potencias de 2: % e / viram mascara
     * e deslocamento, com o mesmo resultado (tudo sem sinal). O EE divide em ~37 ciclos. */
    tsh=ts==16u?4u:3u;
    ww=mw*ts;wh=mh*ts;
    wy=(y+g_i->bg_scroll[l*2u+1u])&(wh-1u);ty=wy>>tsh;pyb=wy&(ts-1u);
    hs=g_i->bg_scroll[l*2u];
    prio[0]=bgpri(mode,l,0u,(regv(0x2105u)&8u)!=0);prio[1]=bgpri(mode,l,1u,(regv(0x2105u)&8u)!=0);
    base2=mode==0?l*32u:0u;
    /* v2: por grupos de ate 8 pontos (o grupo de 8 de wx tem o mesmo bloco, a mesma
     * linha dele e a mesma entrada do mapa). As 8 cores do grupo saem de uma vez:
     * g_espalha[b] poe o bit (7-k) de b no byte k; somando os planos deslocados, o byte k
     * e a cor do ponto com px&7 == k, igual ao laco bit a bit do tiled_pixel. */
    if(!g_espalha_pronto){unsigned b,k;for(b=0;b<256u;b++){uint64_t v=0;for(k=0;k<8u;k++)v|=(uint64_t)((b>>(7u-k))&1u)<<(8u*k);g_espalha[b]=v;}g_espalha_pronto=1;}
    x=0;
    while(x<256u){
        unsigned wx=(x+hs)&(ww-1u),tx=wx>>tsh,pxt=wx&(ts-1u),len=8u-(wx&7u),px0,py,tile,key,j,plane,pbase;
        uint8_t pr;
        if(len>256u-x)len=256u-x;
        if(tx!=last_tx){
            unsigned screen=(ty>>5)*(mw==64?2u:1u)+(tx>>5);
            e=vr16(mapbase+screen*0x800u+(((ty&31u)*32u+(tx&31u))*2u));
            tile0=e&0x3ffu;pg=(e>>10)&7u;hf=(e&0x4000u)!=0;vf=(e&0x8000u)!=0;last_tx=tx;
        }
        px0=hf?ts-1u-pxt:pxt;
        py=vf?ts-1u-pyb:pyb;
        tile=tile0;
        if(ts==16){tile=(tile0+(px0>>3)+((py>>3)<<4))&0x3ffu;py&=7;}
        key=(tile<<4)|py;
        if(key!=last_key){
            uint32_t row=charbase+(uint32_t)tile*(bb*8u)+py*2u;uint64_t v=0;
            for(plane=0;plane<bb;plane++)v+=g_espalha[g_i->vram[(row+(plane>>1)*16u+(plane&1u))&0xffffu]]<<plane;
            cores8=v;last_key=key;
        }
        pr=prio[(e>>13)&1u];
        pbase=bb==2?base2+pg*4u:bb==4?pg*16u:0u;
        for(j=0;j<len;j++,x++){
            unsigned px8=(hf?(px0-j):(px0+j))&7u;
            uint8_t color=(uint8_t)(cores8>>(8u*px8));
            if(!color){pri[x]=0;continue;}
            pri[x]=pr;
            if(bb!=8)col[x]=cg(pbase+color);
            else col[x]=(regv(0x2130u)&1u)?direct_color((uint8_t)pg,color):cg(color);
        }
    }
}

/* Mesma escolha do screenpx (camadas 0-3 por prioridade maior, depois OBJ), com as
 * camadas e as janelas ja prontas na linha. mask ja vem sem as camadas que nao
 * existem no modo (bpp 0). */
typedef struct { uint16_t color; uint8_t layer,obj_palette; } Escolha;
/* v2: camadas da tela (na ordem 0..3) e se cada uma tem janela, montadas uma vez por
 * linha; o fundo (cgram[0]) tambem. Mesma escolha do screenpx: troca so por prioridade
 * maior, depois o OBJ. */
typedef struct { unsigned n,obj,obj_jan; uint8_t l[4],jan[4]; uint16_t fundo; } Lista;
static void monta_lista(Lista*L,unsigned mask,unsigned wen){
    unsigned l;L->n=0;
    for(l=0;l<4;l++)if(mask&(1u<<l)){L->l[L->n]=(uint8_t)l;L->jan[L->n]=(uint8_t)((wen>>l)&1u);L->n++;}
    L->obj=(mask&0x10u)!=0;L->obj_jan=(wen&0x10u)!=0;L->fundo=cg(0);
}
static inline Escolha escolhe(const Lista*L,unsigned x,uint8_t opal,uint8_t opri,const uint8_t objp[4]){
    Escolha r;unsigned i,bp=0;
    r.color=L->fundo;r.layer=5;r.obj_palette=0;
    for(i=0;i<L->n;i++){
        unsigned l=L->l[i],p;
        if(L->jan[i]&&g_win[l][x])continue;
        p=g_pri[l][x];
        if(p>bp){bp=p;r.color=g_col[l][x];r.layer=(uint8_t)l;}
    }
    if(L->obj&&opal){unsigned pr=objp[opri&3u];if(!(L->obj_jan&&g_win[4][x])&&pr>bp){r.color=cg(opal);r.layer=4;r.obj_palette=(uint8_t)((opal-128u)>>4);}}
    return r;
}

#ifdef RNRR_ESTAT_PPU
/* PS2 (so PC, levantamento para o desenho no GS): o que o jogo liga linha a linha. */
#include <stdio.h>
int js_ppu_estat_ativo;
static struct { unsigned long linhas,quadros,modo[8],main[32],sub[32],muda[0x34],scroll_muda[8],fixo_muda,
  janela_linhas,janela_camada[6],mosaico,sobra_obj,math_linhas,brilho_nao15,faixas,
  par_n;unsigned par[64][3];unsigned sc[4][8];unsigned nsc[4]; } E;
static uint8_t E_ant[0x34];static uint16_t E_scr_ant[8],E_fixo_ant;static unsigned E_y_ant=999;
static void estat_linha(const JSV10_2Ppu*i,unsigned y){
  unsigned r,l,cgw=i->registers[0x30],cga=i->registers[0x31],k,mudou=0;
  if(!js_ppu_estat_ativo)return;
  E.linhas++;
  if(y<=E_y_ant){E.quadros++;mudou=1;E.faixas++;}
  else{
    for(r=0;r<0x34;r++)if(i->registers[r]!=E_ant[r]){E.muda[r]++;mudou=1;}
    for(r=0;r<8;r++)if(i->bg_scroll[r]!=E_scr_ant[r]){E.scroll_muda[r]++;mudou=1;}
    if(i->fixed_color!=E_fixo_ant){E.fixo_muda++;mudou=1;}
    if(mudou)E.faixas++;
  }
  memcpy(E_ant,i->registers,0x34);memcpy(E_scr_ant,i->bg_scroll,sizeof(E_scr_ant));E_fixo_ant=i->fixed_color;E_y_ant=y;
  E.modo[i->registers[5]&7]++;E.main[i->registers[0x2c]&31]++;E.sub[i->registers[0x2d]&31]++;
  if((i->registers[0x2e]|i->registers[0x2f])&31){E.janela_linhas++;for(l=0;l<5;l++)if((i->registers[0x2e]|i->registers[0x2f])&(1u<<l))E.janela_camada[l]++;}
  if(((cgw>>4)&15u)) E.janela_camada[5]++;
  if((i->registers[6]&0xf0)&&(i->registers[6]&15))E.mosaico++;
  if(cga&0x3f)E.math_linhas++;
  if((i->registers[0]&15)!=15)E.brilho_nao15++;
  if(i->range_over||i->time_over)E.sobra_obj++;
  for(k=0;k<E.par_n;k++)if(E.par[k][0]==cgw&&E.par[k][1]==cga){E.par[k][2]++;break;}
  if(k==E.par_n&&k<64){E.par[k][0]=cgw;E.par[k][1]=cga;E.par[k][2]=1;E.par_n++;}
  for(l=0;l<4;l++){unsigned v=i->registers[7+l]|((unsigned)i->registers[5]&(0x10u<<l)?0x100u:0u);for(k=0;k<E.nsc[l];k++)if(E.sc[l][k]==v)break;if(k==E.nsc[l]&&k<8)E.sc[l][E.nsc[l]++]=v;}
}
void js_ppu_estat_imprime(void){
  unsigned r,l,k;
  printf("PPU: %lu linhas desenhadas, %lu quadros, %.1f faixas por quadro (estado igual)\n",E.linhas,E.quadros,E.quadros?(double)E.faixas/E.quadros:0.0);
  printf("modo:");for(r=0;r<8;r++)if(E.modo[r])printf(" %u=%lu",r,E.modo[r]);printf("\n");
  printf("tela principal ($212C):");for(r=0;r<32;r++)if(E.main[r])printf(" %02X=%lu",r,E.main[r]);printf("\n");
  printf("sub-tela ($212D):");for(r=0;r<32;r++)if(E.sub[r])printf(" %02X=%lu",r,E.sub[r]);printf("\n");
  printf("mistura ($2130,$2131 = linhas):");for(k=0;k<E.par_n;k++)printf(" %02X,%02X=%u",E.par[k][0],E.par[k][1],E.par[k][2]);printf("\n");
  printf("linhas com mistura %lu, com janela de camada %lu (BG1..OBJ:",E.math_linhas,E.janela_linhas);for(l=0;l<5;l++)printf(" %lu",E.janela_camada[l]);printf("), janela de cor %lu, mosaico %lu, brilho<15 %lu, sobra de OBJ %lu\n",E.janela_camada[5],E.mosaico,E.brilho_nao15,E.sobra_obj);
  printf("muda entre linhas do mesmo quadro (registrador=linhas):");for(r=0;r<0x34;r++)if(E.muda[r])printf(" %04X=%lu",0x2100u+r,E.muda[r]);
  for(r=0;r<8;r++)if(E.scroll_muda[r])printf(" scroll%u=%lu",r,E.scroll_muda[r]);if(E.fixo_muda)printf(" cor_fixa=%lu",E.fixo_muda);printf("\n");
  for(l=0;l<4;l++){printf("BG%u mapa/tam:",l+1);for(k=0;k<E.nsc[l];k++)printf(" %03X",E.sc[l][k]);printf("\n");}
}
#endif

static uint16_t g_brilho[16][32];   /* c*b/15, igual ao bright() */
static int g_brilho_pronto;

static int desenha_linha(JSV10_2Ppu *i,unsigned raster_y,unsigned output_y){
#ifndef RNRR_PPU_ANTIGA
    unsigned x,l,mode,usadas,existem;uint8_t opal[256],opri[256],objp[4];
    uint8_t inid,main,sub,mw,swm,cgw,cga;unsigned br;
    uint8_t *fb;
    if(!i||raster_y>(i->overscan?239u:224u)||output_y>=(i->overscan?239u:224u))return 0;
    i->range_over=0u;i->time_over=0u;
    g_i=i;objline(output_y,opal,opri);
    if(!g_brilho_pronto){unsigned b,c;for(b=0;b<16;b++)for(c=0;c<32;c++)g_brilho[b][c]=(uint16_t)(c*b/15u);g_brilho_pronto=1;}
    inid=regv(0x2100u);main=regv(0x212cu)&0x1fu;sub=regv(0x212du)&0x1fu;mw=regv(0x212eu)&0x1fu;
    swm=regv(0x212fu)&0x1fu;cgw=regv(0x2130u);cga=regv(0x2131u);br=inid&15u;
    fb=i->framebuffer+output_y*512u;
#ifdef RNRR_ESTAT_PPU
    estat_linha(i,output_y);
#endif
    if(inid&0x80u){memset(fb,0,512u);return 1;}
    mode=regv(0x2105u)&7u;
    existem=0x10u;for(l=0;l<4;l++)if(mode==7||bpp(mode,l))existem|=1u<<l;
    main&=existem;sub&=existem;
    for(l=0;l<4;l++)objp[l]=objpri(mode,l);
    usadas=main|((cgw&2u)?sub:0u);
    for(l=0;l<4;l++){
        if(!(usadas&(1u<<l)))continue;
        if(mode==7){for(x=0;x<256u;x++){TgPixel t;mode7_pixel(l,x,raster_y,&t);tg_para_linha(&t,&g_pri[l][x],&g_col[l][x]);}}
        else bg_linha(l,raster_y,g_pri[l],g_col[l]);
    }
    {   /* Janelas: as duas faixas uma vez por linha e a mesma logica do wmask. */
        static uint8_t w1[256],w2[256];
        unsigned a1=regv(0x2126u),b1=regv(0x2127u),a2=regv(0x2128u),b2=regv(0x2129u),feitas=0;
        for(l=0;l<6;l++){
            uint8_t n,*w=g_win[l];unsigned i1,i2,q;int e1,e2;
            if(l<5&&!((mw|swm)&(1u<<l)))continue;   /* janela de camada so vale se ligada */
            n=wnib(l);e1=(n&2)!=0;e2=(n&8)!=0;
            if(!e1&&!e2){memset(w,0,256);continue;}
            if(!feitas){for(x=0;x<256u;x++){w1[x]=(uint8_t)inside(x,a1,b1);w2[x]=(uint8_t)inside(x,a2,b2);}feitas=1;}
            i1=(n&1)?1u:0u;i2=(n&4)?1u:0u;q=wlogic(l);
            if(!e1){for(x=0;x<256u;x++)w[x]=(uint8_t)(w2[x]^i2);continue;}
            if(!e2){for(x=0;x<256u;x++)w[x]=(uint8_t)(w1[x]^i1);continue;}
            for(x=0;x<256u;x++){unsigned v1=w1[x]^i1,v2=w2[x]^i2;
                w[x]=(uint8_t)(q==0?(v1|v2):q==1?(v1&v2):q==2?(v1^v2):!(v1^v2));}
        }
    }
    {Lista Lm,Ls;monta_lista(&Lm,main,mw);monta_lista(&Ls,sub,swm);
    for(x=0;x<256u;x++){
        Escolha mp,sp;uint16_t color,add=i->fixed_color;int cw,clip,prevent,math;
        mp=escolhe(&Lm,x,opal[x],opri[x],objp);color=mp.color;cw=g_win[5][x];
        clip=applies((cgw>>6)&3u,cw);prevent=applies((cgw>>4)&3u,cw);math=(cga&(1u<<mp.layer))!=0;
        if(clip)color=0;
        if(mp.layer==4&&mp.obj_palette<4)math=0;
        if(prevent)math=0;
        /* PS2: a sub-tela so entra na mistura; sem mistura o screenpx a calculava a toa. */
        if(math&&(cgw&2u)){sp=escolhe(&Ls,x,opal[x],opri[x],objp);add=sp.color;}
        if(math)color=(cga&0x80u)?csub(color,add,(cga&0x40u)!=0):cadd(color,add,(cga&0x40u)!=0);
        if(br!=15u)color=(uint16_t)(g_brilho[br][color&31u]|(g_brilho[br][(color>>5)&31u]<<5)|(g_brilho[br][(color>>10)&31u]<<10));
        fb[x*2u]=(uint8_t)color;fb[x*2u+1u]=(uint8_t)(color>>8);
    }}
    return 1;
#else
    unsigned x;uint8_t opal[256],opri[256];
    if(!i||raster_y>(i->overscan?239u:224u)||output_y>=(i->overscan?239u:224u))return 0;
    i->range_over=0u;i->time_over=0u;
    /* SNES OBJ data displayed on visible scanline N is evaluated/fetched on
     * scanline N-1. BG fetches use N itself.  output_y is exactly N-1 for the
     * natural non-overscan scanline path, so keep the two source coordinates
     * separate instead of introducing a one-line OBJ displacement. */
    g_i=i;objline(output_y,opal,opri);
    for(x=0;x<256u;x++){
        TgPixel mp,sp;uint16_t color,add=i->fixed_color;uint8_t inid=regv(0x2100u),main=regv(0x212cu)&0x1fu,sub=regv(0x212du)&0x1fu,mw=regv(0x212eu)&0x1fu,swm=regv(0x212fu)&0x1fu,cgw=regv(0x2130u),cga=regv(0x2131u);unsigned br=inid&15u;int blank=(inid&0x80u)!=0,cw,clip,prevent,math;
        if(blank)color=0;
        else{
            mp=screenpx(main,mw,x,raster_y,opal[x],opri[x]);color=mp.color;cw=wmask(5,x);clip=applies((cgw>>6)&3u,cw);prevent=applies((cgw>>4)&3u,cw);math=(cga&(1u<<mp.layer))!=0;
            if(clip)color=0;
            if(cgw&2u){sp=screenpx(sub,swm,x,raster_y,opal[x],opri[x]);add=sp.color;}
            if(mp.layer==4&&mp.obj_palette<4)math=0;
            if(prevent)math=0;
            if(math)color=(cga&0x80u)?csub(color,add,(cga&0x40u)!=0):cadd(color,add,(cga&0x40u)!=0);
            color=bright(color,br);
        }
        i->framebuffer[(output_y*256u+x)*2u]=(uint8_t)color;i->framebuffer[(output_y*256u+x)*2u+1u]=(uint8_t)(color>>8);
    }
    return 1;
#endif
}

int js_v10_2_ppu_render_scanline(JSV10_2Ppu *i,unsigned raster_y,unsigned output_y){
    int r=1;
    if(i->ps2_sem_desenho)return 1;   /* PS2 v3: quadro pulado (as flags de $213E ficam as do ultimo desenhado) */
    PERFIL_INICIO(t0);
    if(i->ps2_gs){   /* PS2: desenho no GS (gs/desenho_gs.c) */
        if(raster_y>(i->overscan?239u:224u)||output_y>=(i->overscan?239u:224u))return 0;
        if(i->ps2_gs_tambem_soft)r=desenha_linha(i,raster_y,output_y);
        i->ps2_gs->linha(i->ps2_gs_ctx,i,raster_y,output_y,i->ps2_gs_tambem_soft);
    } else r=desenha_linha(i,raster_y,output_y);
    PERFIL_FIM(PERFIL_DESENHO,t0);
    return r;
}
int js_v10_2_ppu_desenha_linha_soft(JSV10_2Ppu *i,unsigned raster_y,unsigned output_y){return desenha_linha(i,raster_y,output_y);}
void js_v10_2_ppu_obj_linha(JSV10_2Ppu *i,unsigned output_y,uint8_t pals[256],uint8_t pris[256]){
    i->range_over=0u;i->time_over=0u;g_i=i;objline(output_y,pals,pris);
}
/* PS2 v3u: o mesmo, e devolve a faixa de x com OBJ (x0 > x1: nenhum) */
void js_v10_2_ppu_obj_linha_x(JSV10_2Ppu *i,unsigned output_y,uint8_t pals[256],uint8_t pris[256],unsigned *x0,unsigned *x1){
    i->range_over=0u;i->time_over=0u;g_i=i;objline(output_y,pals,pris);*x0=g_obj_x0;*x1=g_obj_x1;
}
/* PS2 v4g: OBJ do quadro inteiro para o GS (v10_2_ppu.h). Mesmos testes do objline: objeto na
 * linha pela mascara (y e x), tiles que contam (o mesmo "continue" do laco de tiles), limites de
 * 32 objetos e 34 tiles (o 34o ja liga o time_over: ok so ate 33). */
#ifndef RNRR_PPU_ANTIGA
static JSV10_2ObjQuadro g_oq;
static uint32_t g_oq_versao,g_oq_geracao,g_oq_chave;
static int g_oq_sel=-1,g_oq_first=-1;
static const JSV10_2Ppu *g_oq_ppu;
const JSV10_2ObjQuadro *js_v10_2_ppu_obj_quadro(JSV10_2Ppu *i){
    const TgObject *objs;
    unsigned first,y,n,scan,sel;
    uint8_t vis[128];
    g_i=i;
    first=i->enable_oam_priority?((unsigned)i->internal_oam_address>>1)&127u:0u;
    sel=regv(0x2101u);
    if(g_oq_ppu==i&&g_oq_geracao==i->ps2_geracao&&g_oq_versao==i->ps2_versao_oam&&g_oq_sel==(int)sel&&g_oq_first==(int)first)return &g_oq;
    objs=objs_decodificados();
    g_oq_ppu=i;g_oq_geracao=i->ps2_geracao;g_oq_versao=i->ps2_versao_oam;g_oq_sel=(int)sel;g_oq_first=(int)first;
    g_oq.chave=++g_oq_chave?g_oq_chave:++g_oq_chave;   /* nunca 0 */
    g_oq.sel=(uint8_t)sel;g_oq.n=0;
    g_oq.valido=(uint8_t)((sel>>5)<6u);   /* 16x32 e 32x64: espelho vertical diferente (fica no linha a linha) */
    for(n=0;n<128u;n++){   /* tiles que contam no limite de 34 */
        const TgObject *o=&objs[n];unsigned xx=o->x&511u,tw=o->width>>3,tx,c=0;
        for(tx=0;tx<tw;tx++){unsigned ox=(xx+(tx<<3))&511u;if(xx!=256u&&ox>=256u&&ox+7u<512u)continue;c++;}
        vis[n]=(uint8_t)c;
    }
    for(y=0;y<224u;y++){
        const uint32_t *mk=g_obj_linhas[y];unsigned w,itens=0,tiles=0;
        for(w=0;w<4u;w++){uint32_t b=mk[w];while(b){const unsigned k=(w<<5)+obj_ctz(b);b&=b-1u;itens++;tiles+=vis[k];}}
        g_oq.linha_ok[y]=(uint8_t)(g_oq.valido&&itens<=32u&&tiles<=33u);
    }
    for(scan=128u;scan>0u;scan--){   /* ordem de desenho: o de menor numero (desde o primeiro) por ultimo */
        const TgObject *o=&objs[(first+scan-1u)&127u];JSV10_2ObjQ *q;
        if(!(o->x<=256u||(uint32_t)o->x+o->width-1u>=512u)||o->x==256u)continue;   /* fora da tela */
        q=&g_oq.o[g_oq.n++];
        q->x=(int16_t)(o->x<256u?(int)o->x:(int)o->x-512);q->y=(uint8_t)(o->y-1u);q->w=o->width;q->h=o->height;
        q->chr=o->character;q->ns=o->name_select;q->pal=o->palette;q->pri=o->priority;q->hf=o->hflip;q->vf=o->vflip;
    }
    return &g_oq;
}
#else
const JSV10_2ObjQuadro *js_v10_2_ppu_obj_quadro(JSV10_2Ppu *i){(void)i;return 0;}
#endif
unsigned js_v10_2_ppu_prio_bg(const JSV10_2Ppu *i,unsigned mode,unsigned l,unsigned hi){return bgpri(mode,l,hi,(i->registers[5]&8u)!=0);}
unsigned js_v10_2_ppu_prio_obj(const JSV10_2Ppu *i,unsigned mode,unsigned pri){g_i=(JSV10_2Ppu*)i;return objpri(mode,pri);}
unsigned js_v10_2_ppu_bpp(unsigned mode,unsigned l){return bpp(mode,l);}

int js_v10_2_ppu_render_frame(JSV10_2Ppu *i,JSV10_2PpuFrameInfo *info){unsigned x,y;uint8_t opal[256],opri[256];uint32_t non=0;uint8_t seen[32768/8];if(!i||!info)return 0;memset(info,0,sizeof(*info));memset(seen,0,sizeof(seen));g_i=i;i->range_over=0u;i->time_over=0u;for(y=0;y<(i->overscan?239u:224u);y++){unsigned mode=regv(0x2105u)&7u;uint8_t inid=regv(0x2100u),main=regv(0x212cu)&0x1fu,sub=regv(0x212du)&0x1fu,mw=regv(0x212eu)&0x1fu,swm=regv(0x212fu)&0x1fu,cgw=regv(0x2130u),cga=regv(0x2131u);unsigned br=inid&15u;int blank=(inid&0x80u)!=0;objline(y,opal,opri);for(x=0;x<256;x++){TgPixel mp,sp;uint16_t color,add=g_i->fixed_color;int cw,clip,prevent,math;if(blank){color=0;}else{mp=screenpx(main,mw,x,y,opal[x],opri[x]);color=mp.color;cw=wmask(5,x);clip=applies((cgw>>6)&3u,cw);prevent=applies((cgw>>4)&3u,cw);math=(cga&(1u<<mp.layer))!=0;if(clip)color=0;if(cgw&2u){sp=screenpx(sub,swm,x,y,opal[x],opri[x]);add=sp.color;}if(mp.layer==4&&mp.obj_palette<4)math=0;if(prevent)math=0;if(math)color=(cga&0x80u)?csub(color,add,(cga&0x40u)!=0):cadd(color,add,(cga&0x40u)!=0);color=bright(color,br);}i->framebuffer[(y*256u+x)*2u]=(uint8_t)color;i->framebuffer[(y*256u+x)*2u+1u]=(uint8_t)(color>>8);if(color)non++;seen[(color&0x7fffu)>>3]|=(uint8_t)(1u<<(color&7u));} (void)mode;}info->width=JSV10_2_FRAME_WIDTH;info->height=(uint16_t)(i->overscan?239u:224u);info->mode=(uint8_t)(regv(0x2105u)&7u);info->brightness=(uint8_t)(regv(0x2100u)&15u);info->forced_blank=(uint8_t)((regv(0x2100u)>>7)&1u);info->main_screen_mask=regv(0x212cu)&0x1fu;info->sub_screen_mask=regv(0x212du)&0x1fu;info->non_backdrop_pixels=non;for(x=0;x<sizeof(seen);x++){uint8_t v=seen[x];while(v){info->unique_colors+=(uint32_t)(v&1u);v>>=1;}}{uint64_t d=UINT64_C(1469598103934665603);for(x=0;x<sizeof(i->framebuffer);x++){d^=i->framebuffer[x];d*=UINT64_C(1099511628211);}info->bgr555_digest=d;}info->tiled_modes_0_to_6=1u;info->mode7=1u;info->objects=1u;info->windows=1u;info->main_sub_screen=1u;info->color_math=1u;info->brightness_and_forced_blank=1u;info->current_state_not_natural_frame=1u;info->passed=1u;i->frame_count++;i->non_backdrop_pixels=non;return 1;}
int js_v10_2_ppu_read_frame_bgr555(const JSV10_2Ppu *i,uint32_t off,void *out,size_t n){if(!i||!out||off+n>sizeof(i->framebuffer))return 0;memcpy(out,i->framebuffer+off,n);return 1;}
