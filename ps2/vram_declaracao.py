# VRAM do Rock n' Roll Racing por modo de vídeo, para kit/ferramentas/vram_orcamento.py (kit 0.16.0; o check.sh roda).
# Veio do kit/ferramentas/vram_exemplo_rnrr.py (04/12/2026). Manter em dia quando mudar uma textura, o cache do GS
# (ps2/gs_ps2.c: gs_ps2_prepara) ou um modo de vídeo (ps2/main.c: video_abre). O "medido" é o "VRAM do gsKit ate"
# da linha "RNRR GS:" do log da bancada (RNRR_LOG.ELF). tela() e textura() vêm do vram_orcamento.py.
CACHE_GS = 229376 + 131072 + 65536 + 65536 + 16384 + 229376 + 229376 + 8192   # z, 2/4/8 bpp, CLUT, OBJ, modo 7, folga
COMUM = [
    ("textura do jogo 256x224 CT32", textura(256, 224, 32)),
    ("textura das telas (AJUSTES/abertura) 320x224 CT32", textura(320, 224, 32)),
    ("caches do desenho pelo GS (gs_ps2_prepara)", CACHE_GS),
]
MODOS = {
    "AJUSTES 640x224 480i CT32": ([("2 telas 640x224 CT32", 2 * tela(640, 224, "CT32"))], 0x284000),
    "480i/240p 512 (compat) CT32": ([("2 telas 512x224 CT32", 2 * tela(512, 224, "CT32"))], 0x24C000),
    "240p 1280 CT32": ([("2 telas 1280x224 CT32", 2 * tela(1280, 224, "CT32"))], 0x39C000),   # log de 03/12
    "480p 640 (compat) CT32": ([("2 telas 640x480 CT32", 2 * tela(640, 480, "CT32"))], 0x3C4000),
    "480p 1280 CT16": ([("2 telas 1280x480 CT16", 2 * tela(1280, 480, "CT16"))], 0x3EC000),
}
# A abertura usa a textura das telas desde o kit 0.9.5 (ksnes_intro_em): não pede VRAM. Uma textura nova
# entra aqui; no 480p 1280 CT16 sobram 80 KB.
EXTRA = {"textura nova de 320x224 CT32 (ex.: abertura com textura própria)": 286720}
