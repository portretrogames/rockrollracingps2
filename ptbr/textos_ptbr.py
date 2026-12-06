#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Traducao PT-BR do RNRR (v4m) - fonte unica dos textos pequenos.

Os 229 textos do jogo passam por uma tabela so ($01:DFB6, indice da mensagem -> ponteiro no
banco 01), lida pela rotina $01:DE80. Com o idioma em portugues, o port remonta o bloco de
textos ($01:E180-F453 e o fim livre do banco) na COPIA da ROM em memoria e aponta a tabela
para as frases novas; o arquivo .sfc do jogador nao muda.

Formato: '|' = nova linha (byte 0x0D do jogo). Maiusculas acentuadas e o C cedilha viram
glifos que o port desenha no lugar de simbolos que o jogo nunca usa em texto (ACENTOS).
Mensagem ausente em PTBR = fica a original (nomes, senhas, nomes dos creditos).

Uso: python3 ptbr/textos_ptbr.py ROM.sfc [revisao.txt]  -> confere as larguras e grava o texto
     para revisao (original e traducao lado a lado).
"""
import sys

# Letra acentuada -> simbolo do jogo cujo glifo o port troca na VRAM.
ACENTOS = {
    'Á': '#', 'À': '%', 'Â': '&', 'Ã': '*', 'É': ';', 'Ê': '<', 'Í': '=',
    'Ó': '>', 'Ô': '@', 'Õ': '[', 'Ú': '\\', 'Ç': ']',
}

# Desenho das letras acentuadas (8x8): '1' = corpo da letra; a sombra (cor 2) sai sozinha um pixel
# para a direita e para baixo, como na fonte do jogo. Acento fino nas linhas 0-1 e corpo em 5 linhas
# (2-6), com a base e a sombra (linha 7) nas mesmas linhas das outras letras. Antes o corpo ia ate a
# linha 7 e a letra ficava uma linha abaixo das outras (o Guilherme viu no ULTIMA VOLTA); com o
# acento colado num corpo de 6 linhas o ^ e o ~ quase sumiam (escolha dele, 01/12/2026). O C
# cedilha tem o corpo em cima e a cedilha embaixo.
_CORPO = {
    'A': ['.11111..', '111...1.', '1111111.', '111...1.', '111...1.'],
    'E': ['1111111.', '111.....', '111111..', '111.....', '1111111.'],
    'I': ['.111111.', '..111...', '..111...', '..111...', '.111111.'],
    'O': ['.11111..', '111...1.', '111...1.', '111...1.', '.11111..'],
    'U': ['111...1.', '111...1.', '111...1.', '111...1.', '.11111..'],
}
_ACENTO = {
    'agudo': ['.....1..', '....1...'], 'grave': ['..1.....', '...1....'],
    'circ': ['...1....', '..1.1...'], 'til': ['..1..1..', '.1.11...'],
}
_FIM = ['........']   # linha 7: so a sombra da linha 6
GLIFOS = {
    'Á': _ACENTO['agudo'] + _CORPO['A'] + _FIM, 'À': _ACENTO['grave'] + _CORPO['A'] + _FIM,
    'Â': _ACENTO['circ'] + _CORPO['A'] + _FIM, 'Ã': _ACENTO['til'] + _CORPO['A'] + _FIM,
    'É': _ACENTO['agudo'] + _CORPO['E'] + _FIM, 'Ê': _ACENTO['circ'] + _CORPO['E'] + _FIM,
    'Í': _ACENTO['agudo'] + _CORPO['I'] + _FIM,
    'Ó': _ACENTO['agudo'] + _CORPO['O'] + _FIM, 'Ô': _ACENTO['circ'] + _CORPO['O'] + _FIM, 'Õ': _ACENTO['til'] + _CORPO['O'] + _FIM,
    'Ú': _ACENTO['agudo'] + _CORPO['U'] + _FIM,
    'Ç': ['.11111..', '111...1.', '111.....', '111.....', '111...1.', '.11111..', '...11...', '..11....'],
}


# Dinheiro (pedido do Guilherme, 01/12/2026): a rotina de numeros ($01:DD2A) escreve o "$" numa
# coluna so, entao o glifo do "$" vira um "R$" estreito (o "$" so aparece em dinheiro). O separador
# de milhar dela ($01:DD39) e a virgula: em portugues a virgula da fonte e desenhada como ponto
# (R$20.000) e a virgula dos TEXTOS passa a usar o lugar das aspas (VIRGULA_TEXTO), que nenhum texto
# usa; o port copia para la o glifo da virgula original (ptbr.c).
GLIFO_RS = ['11...1..', '1.1.111.', '11..1...', '1.1.111.', '1.1...1.', '1.1.111.', '.....1..', '........']
TILE_DOLAR = 0x04
VIRGULA_TEXTO = '"'
RESERVADOS = set(ACENTOS.values()) | {'$', VIRGULA_TEXTO}


def glifo_2bpp(linhas):
    """Corpo ('1') + sombra automatica -> 16 bytes no formato 2bpp do SNES (plano 0, plano 1)."""
    corpo = [[c == '1' for c in l] for l in linhas]
    cor = [[1 if corpo[y][x] else 0 for x in range(8)] for y in range(8)]
    for y in range(7):
        for x in range(7):
            if corpo[y][x] and not corpo[y + 1][x + 1]:
                cor[y + 1][x + 1] = 2
    out = bytearray()
    for y in range(8):
        p0 = p1 = 0
        for x in range(8):
            p0 |= (cor[y][x] & 1) << (7 - x)
            p1 |= (cor[y][x] >> 1) << (7 - x)
        out += bytes([p0, p1])
    return bytes(out)


PTBR = {
    0: 'PILOTO',   # o numero vai numa coluna fixa, 7 depois do comeco: 6 letras no maximo
    # quadro do heroi (escolha do piloto): nome, planeta, bonus
    17: 'SNAKE SANDERS ||TERRA     |               |+1 ACELERAÇÃO  |+1 VELOCIDADE  ',
    18: 'CYBERHAWK     ||SERPENTIS |               |+1 ACELERAÇÃO  |+1 PULO        ',
    19: 'IVANZYPHER    ||FLEAGULL  |               |+1 PULO        |+1 VELOCIDADE  ',
    20: 'KATARINA LYONS||PANTEROS V|               |+1 PULO        |+1 CURVAS      ',
    21: 'JAKE BADLANDS ||XENO PRIME|               |+1 ACELERAÇÃO  |+1 CURVAS      ',
    22: 'TARQUINN      ||AURORA    |               |+1 VELOCIDADE  |+1 CURVAS      ',
    23: 'OLAF          ||VALHALLA  |+1 ACELERAÇÃO  |+1 VELOCIDADE  |+1 CURVAS      ',
    24: '1 PILOTO||2 PILOTOS',
    # loja
    31: 'GRANA: ',
    32: 'PREÇO ',   # campo de 6: com os dois-pontos o valor grudava
    33: "'FOI MAL, MAS    |CÊ TÁ SEM GRANA  |PRA ISSO.'       ",
    35: 'COBRA MARK VII   ',
    36: 'MARTELO DE GUERRA',
    37: 'SUPERCOMPRESSOR  ',
    38: 'ATLAS POWER BOSS ',
    39: 'DEFENSOR         ',
    40: 'COURO DE RINO    ',
    41: 'DENTE-DE-SABRE   ',
    42: 'ATLAS POWERPLATE ',
    43: 'DONOS DA PISTA   ',
    44: 'REIS DA ESTRADA  ',
    45: 'SUPER ATOLEIRO   ',
    46: 'ATLAS POWER CLAWS',
    47: 'GAFANHOTOS       ',
    48: 'HIDROMOLAS       ',
    49: 'HIDROMOLAS DUPLAS',
    50: 'ATLAS POWER LIFTS',
    52: 'PREGOS K.OS      ',
    53: 'RAIO SUNDOG      ',
    54: 'MÍSSIL ROGUE     ',
    55: 'FUZIL PLASMA VK  ',
    56: 'ÓLEO DO BF       ',
    57: 'MINA GARRA-URSO  ',
    58: 'JATOS LOCUST     ',
    59: 'NITRO RELÂMPAGO  ',
    60: 'PISTA:',
    61: "'NÃO DÁ PRA      |CORRER A PÉ!'    ",
    62: "'ESSE CARRO JÁ É |SEU, PARCEIRO.'  ",
    63: 'CORRIDAS',
    64: "'SENTA AÍ, PÕE O |CINTO E FICA     |QUIETINHO.'      ",
    65: "'ENTÃO CÊ ACHA   |QUE TÁ PRONTO PRA|DIVISÃO A, É?'   ",
    66: "'CÊ AINDA NÃO    |MERECEU ISSO,    |NOVATO.'         ",
    67: 'PONTOS PRA| SUBIR||      00||    PONTOS| P1:',
    69: "'PELO JEITO CÊ   |TÁ PRESO AQUI,   |MOLEQUE.'        ",
    70: 'ITEM: ',
    71: 'PLANETA:',
    72: 'DE',
    79: 'META:',
    80: 'TEM: ',
    81: "'VAI DEIXAR O    |PARÇA PRA TRÁS?' |                 ",
    82: "'A TEMPORADA JÁ  |ERA, CARA.'      ",
    83: 'NÃO',
    84: 'SIM',
    # menu antes da corrida (18 de largura, centralizado)
    86: ' COMEÇAR CORRIDA  ',
    87: '  COMPRAR PEÇAS   ',
    88: ' SUBIR DE DIVISÃO ',
    89: 'COMPRAR CARRO NOVO',
    90: '      OPÇÕES      ',
    92: 'VOLTAR AO MENU   ',
    93: 'MELHORIA:      ',
    94: 'MUNIÇÃO:       ',
    95: 'NADA DISPONÍVEL  ',
    96: 'CARGAS:        ',
    97: '1 PREGO          ',
    98: '1 TELEGUIADO     ',
    99: '1 MÍSSIL         ',
    100: '1 RAJADA         ',
    101: '1 BARRIL         ',
    102: '1 MINA           ',
    103: '1 CARGA DE GÁS   ',
    104: '1 GARRAFA        ',
    105: 'JOGO NOVO||SENHA',
    107: 'DIGITE A SENHA',
    108: 'OPÇÕES|||MÚSICA||SOM||VOZ||SAIR',   # o valor vai na coluna 6: rotulo de ate 6 letras
    109: ' NÃO',   # espaco antes: MÚSICA tem 6 letras e o valor e escrito logo depois (coluna 6)
    110: ' SIM',
    # dificuldade: ate 7 letras (o SENHA das opcoes vem na coluna 8); escolha do Guilherme, 01/12/2026
    111: 'NOVATO',
    112: 'CASCUDO',
    113: 'FERA',
    114: 'SENHA',
    131: 'PONTOS:',
    132: 'PRÊMIO',   # no 2o lugar o valor vem na coluna 6: com os dois-pontos encostava (como o PRECO)
    133: '  PTS',   # titulo encostado na borda direita do quadro: 5 colunas (PONTOS saia para fora)
    134: 'SENHA INVÁLIDA!',
    137: 'TEMPO:',
    143: ' VER EQUIPAMENTO  ',
    144: 'TROCAR DE PLANETA ',
    145: '  ESCOLHER CARRO  ',
    # planetas: graus em Celsius (o original e em Fahrenheit)
    147: 'CHEM VI ||34 GRAUS   ||TRAGA SUA MÁSCARA DE|GÁS PRA CORRER NESSE|MUNDO POLUÍDO E     |LOTADO.',
    148: 'DRAKONIS||43 GRAUS   ||OS NATIVOS DAQUI    |ADORAM HUMANOS...   |NO JANTAR.          |           ',
    149: 'BOGMIRE   ||27 GRAUS   ||O PÂNTANO DE        |RAGEWORTT, QUE SE   |DIZ O DONO DE TUDO. |',
    150: 'NEW MOJAVE||46 GRAUS   ||O PLANETA-PRISÃO DA |GALÁXIA. AQUI NADA  |VEM DE MÃO BEIJADA. |           ',
    151: 'NHO       ||-29 GRAUS  ||NESSE MUNDO DE GELO |O CARRO PRECISA DE  |CUIDADO ESPECIAL.   |      ',
    152: 'INFERNO||71 GRAUS||O PLANETA MAIS BRABO|DA FEDERAÇÃO. OLHO  |NAS POÇAS DE LAVA!  |',
    # mensagens da corrida
    153: 'GRANA EXTRA',
    154: 'BLINDAGEM',
    156: 'BÔNUS ATAQUE',
    157: 'BÔNUS DE VOLTA',
    158: 'ÚLTIMA VOLTA',
    161: '    PONTOS| P1:',
    163: 'SEM MUNIÇÃO',
    164: 'DIVISÃO',
    165: 'GORDO:           ',
    166: 'CAPITÃO BRADDOCK:',
    167: 'EDDIE LIGEIRO:   ',
    # final da temporada
    168: 'BEM-VINDOS AO SALÃO|DOS HERÓIS DO ROCK|AND ROLL RACING',
    169: 'PARABÉNS AO|CAMPEÃO DESTE ANO|DA INDY|SUPER CUP',
    170: "E AGORA, OS MELHORES|LANCES DA TEMPORADA|DE ROCK 'N ROLL|DESTE ANO",
    171: '    OBRIGADO PELA|    COMPANHIA|    ESTA NOITE',
    172: 'O EVENTO DE HOJE|FOI UM OFERECIMENTO|DA VIKING, A COLA|DE PURA CARNE',
    173: '   TÃO GROSSA QUE|   SE TOMA DE|   GARFO',
    174: '     BOA NOITE',
    176: 'PARABÉNS AO|NOVATO DO ANO|DESTA|TEMPORADA',
    177: 'MAS PRA UM DESAFIO|DE VERDADE, ENCARE|A LIGA DOS|CASCUDOS',
    178: '  OLHA SÓ ESSA|  TRETA SOBRE RODAS|  EM DRAKONIS',
    179: 'AGORA, LATARIA|AMASSADA EM BOGMIRE',
    180: '...E AÇÃO PEGANDO|FOGO EM NEW MOJAVE',
    181: 'ESSE LANCE EM NHO|VAI TE DEIXAR|COM A RODA COÇANDO',
    182: ' E PRA FECHAR, ESSA| BATALHA DE SUNDOG| EM INFERNO...',
    # creditos: so os titulos (os nomes ficam)
    184: 'DESIGN DO JOGO',
    187: 'PRODUÇÃO',
    190: 'PRODUÇÃO EXECUTIVA',
    192: 'PROGRAMAÇÃO',
    196: 'ARTE',
    200: 'ARTE ADICIONAL',
    205: 'VOZ',
    207: 'PROGRAMAÇÃO DE ÁUDIO',
    209: 'DIREÇÃO DE QUALIDADE',
    211: 'ASSISTENTE DE QUALIDADE',
    213: 'TESTADORES-CHEFE',
    217: 'TESTES ADICIONAIS',
    222: 'A GALERA DA INTERPLAY',
    223: 'AGRADECIMENTOS',
    228: 'SÓ PARA USO EM||APARELHOS NTSC',
}


T_TAB, T_INI, T_FIM = 0xDFB6, 0xE180, 0xF454   # os mesmos de nucleo/ptbr.c


def tamanho_bloco(orig):
    """Bytes do bloco remontado, como o ptbr_rom faz (frases iguais uma vez so, com o 0 do fim)."""
    vistas = set()
    for k in range(229):
        if orig[k] is None:
            continue
        b = para_jogo(PTBR[k]) if k in PTBR else orig[k].replace('|', '\r').replace(',', VIRGULA_TEXTO).encode('latin1')
        vistas.add(b)
    return sum(len(b) + 1 for b in vistas)


# Campos com preenchimento que mudam de largura (conferido na tela): o SIM/NAO das opcoes vai de 3
# para exatamente 4 (os dois iguais, uma linha; o quadro tem lugar a direita).
LARGURA_FIXA = {109: 4, 110: 4}


def le_originais(rom):
    if len(rom) != 0x100000:
        sys.exit('ROM com %d bytes; esperado 1.048.576 (USA, sem cabecalho)' % len(rom))
    out = {}
    for k in range(229):
        v = rom[0xDFB6 + 2 * k] | rom[0xDFB7 + 2 * k] << 8
        if v < 0xE180:
            out[k] = None
            continue
        if not T_INI <= v < T_FIM:
            sys.exit('mensagem %d aponta para %04X, fora do bloco de textos: ROM diferente' % (k, v))
        o = v
        s = b''
        while rom[o] != 0 and o < T_FIM:
            s += bytes([rom[o]])
            o += 1
        out[k] = s.decode('latin1').replace('\r', '|')
    return out


def confere(orig, pt):
    """Devolve (erros, avisos). Erro: campo fixo com outra largura, letra fora da fonte. Aviso:
    linha sem preenchimento mais longa que a maior do original (conferir na tela)."""
    erros, avisos = [], []
    for k, t in pt.items():
        o = orig.get(k)
        if o is None:
            erros.append('%d: sem texto original' % k)
            continue
        for c in t.replace('|', ''):
            if c not in ACENTOS and not (0x20 <= ord(c) < 0x5F):
                erros.append('%d: caractere fora da fonte: %r' % (k, c))
            if c in RESERVADOS:
                erros.append('%d: o simbolo %r tem outro desenho em portugues' % (k, c))
        lo, lt = o.split('|'), t.split('|')
        if k in LARGURA_FIXA and (len(lt) != 1 or len(lt[0]) != LARGURA_FIXA[k]):
            erros.append('%d: precisa de uma linha de %d caracteres: %r' % (k, LARGURA_FIXA[k], t))
        larg = max(len(x) for x in lo)
        fixo = [x != x.rstrip(' ') and k not in LARGURA_FIXA for x in lo]   # preenchimento: apaga o anterior
        if any(fixo) and len(lo) != len(lt):
            erros.append('%d: o original tem campos fixos e %d linhas; a traducao tem %d' % (k, len(lo), len(lt)))
        for i, x in enumerate(lt):
            if i < len(lo) and fixo[i] and len(x) != len(lo[i]):
                erros.append('%d linha %d: campo fixo de %d, traducao tem %d: %r' % (k, i + 1, len(lo[i]), len(x), x))
            elif len(x) > larg:
                avisos.append('%d linha %d: %d caracteres, o maximo do original e %d: %r' % (k, i + 1, len(x), larg, x))
    for k, o in orig.items():
        if o is not None and k not in pt and any(c in RESERVADOS for c in o):   # a virgula o ptbr_rom troca
            erros.append('%d: fica em ingles mas tem simbolo que muda de desenho: %r' % (k, o))
    return erros, avisos


def para_jogo(t):
    """Texto PT -> bytes do jogo: '|' vira 0x0D e cada letra acentuada vira o seu simbolo."""
    out = bytearray()
    for c in t:
        if c == '|':
            out.append(0x0D)
        elif c == ',':
            out.append(ord(VIRGULA_TEXTO))
        else:
            assert c not in RESERVADOS, 'simbolo %r tem outro desenho em portugues' % c
            c = ACENTOS.get(c, c)
            assert 0x20 <= ord(c) < 0x5F, c
            out.append(ord(c))
    return bytes(out)


def gera_c(caminho):
    """Grava o .h com os textos (so os traduzidos: os originais vem da ROM do jogador) e os glifos."""
    linhas = ['/* GERADO por ptbr/textos_ptbr.py - nao edite (mude o .py e compile de novo). */',
              '#define PTBR_N 229u', 'static const char *const k_ptbr_txt[PTBR_N] = {']
    for k in range(229):
        if k in PTBR:
            b = para_jogo(PTBR[k])
            linhas.append('    /* %3d */ "%s",' % (k, ''.join('\\r' if x == 0x0D else '\\\\' if x == 0x5C
                                                              else '\\"' if x == 0x22 else chr(x) for x in b)))
        else:
            linhas.append('    /* %3d */ 0,' % k)
    linhas.append('};')
    linhas.append('#define PTBR_N_GLIFOS %du' % (len(GLIFOS) + 1))
    # letra: o codigo Latin-1 da maiuscula acentuada (0 no R$), para as telas do port (ps2/tema_rnrr.c)
    linhas.append('static const struct { uint8_t tile; uint8_t letra; uint8_t g[16]; } k_ptbr_glifo[PTBR_N_GLIFOS] = {')
    for letra, desenho in GLIFOS.items():
        tile = ord(ACENTOS[letra]) - 0x20
        g = glifo_2bpp(desenho)
        linhas.append('    {0x%02X, 0x%02X, {%s}},   /* %s */' % (tile, ord(letra), ', '.join('0x%02X' % x for x in g),
                                                                 letra.encode('ascii', 'xmlcharrefreplace').decode()))
    linhas.append('    {0x%02X, 0x00, {%s}},   /* R$ */' % (TILE_DOLAR, ', '.join('0x%02X' % x for x in glifo_2bpp(GLIFO_RS))))
    linhas.append('};')
    linhas.append('#define PTBR_TILE_VIRGULA_TEXTO 0x%02Xu' % (ord(VIRGULA_TEXTO) - 0x20))
    novo = '\n'.join(linhas) + '\n'
    try:
        if open(caminho, encoding='utf-8').read() == novo:
            return
    except OSError:
        pass
    with open(caminho, 'w', encoding='utf-8') as f:
        f.write(novo)


def main():
    if len(sys.argv) == 3 and sys.argv[1] == '--c':
        gera_c(sys.argv[2])
        return 0
    rom = open(sys.argv[1], 'rb').read()
    orig = le_originais(rom)
    erros, avisos = confere(orig, PTBR)
    for e in erros:
        print('ERRO', e)
    for e in avisos:
        print('aviso', e)
    if len(sys.argv) > 2:
        with open(sys.argv[2], 'w', encoding='utf-8') as f:
            f.write("Rock n' Roll Racing - textos pequenos, original e PT-BR (rascunho para revisao)\n")
            f.write("'|' = nova linha. O que nao aparece aqui fica igual (nomes, senhas, nomes dos creditos).\n\n")
            for k in range(229):
                if orig[k] is None or k not in PTBR:
                    continue
                f.write('%3d  EN: %s\n     PT: %s\n\n' % (k, orig[k].rstrip(' |'), PTBR[k].rstrip(' |')))
    bytes_pt = tamanho_bloco(orig)
    cabe = T_FIM - T_INI
    if bytes_pt > cabe:
        erros.append('o bloco em portugues tem %d bytes e cabem %d' % (bytes_pt, cabe))
        print('ERRO', erros[-1])
    print('%d traduzidos, %d erros, %d avisos; bloco PT %d bytes (cabem %d)' % (len(PTBR), len(erros), len(avisos), bytes_pt, cabe))
    return 1 if erros else 0


if __name__ == '__main__':
    sys.exit(main())
