#!/usr/bin/env python3
"""Desmontador 65816 minimo para estudo (traducao). Uso: python3 testes/dis65816.py rom.sfc banco:end n [m x]  (m/x: 1 = 8 bits; segue REP/SEP)"""
import sys
MN = """BRK ORA COP ORA TSB ORA ASL ORA PHP ORA ASL PHD TSB ORA ASL ORA
BPL ORA ORA ORA TRB ORA ASL ORA CLC ORA INC TCS TRB ORA ASL ORA
JSR AND JSL AND BIT AND ROL AND PLP AND ROL PLD BIT AND ROL AND
BMI AND AND AND BIT AND ROL AND SEC AND DEC TSC BIT AND ROL AND
RTI EOR WDM EOR MVP EOR LSR EOR PHA EOR LSR PHK JMP EOR LSR EOR
BVC EOR EOR EOR MVN EOR LSR EOR CLI EOR PHY TCD JML EOR LSR EOR
RTS ADC PER ADC STZ ADC ROR ADC PLA ADC ROR RTL JMP ADC ROR ADC
BVS ADC ADC ADC STZ ADC ROR ADC SEI ADC PLY TDC JMP ADC ROR ADC
BRA STA BRL STA STY STA STX STA DEY BIT TXA PHB STY STA STX STA
BCC STA STA STA STY STA STX STA TYA STA TXS TXY STZ STA STZ STA
LDY LDA LDX LDA LDY LDA LDX LDA TAY LDA TAX PLB LDY LDA LDX LDA
BCS LDA LDA LDA LDY LDA LDX LDA CLV LDA TSX TYX LDY LDA LDX LDA
CPY CMP REP CMP CPY CMP DEC CMP INY CMP DEX WAI CPY CMP DEC CMP
BNE CMP CMP CMP PEI CMP DEC CMP CLD CMP PHX STP JML CMP DEC CMP
CPX SBC SEP SBC CPX SBC INC SBC INX SBC NOP XBA CPX SBC INC SBC
BEQ SBC SBC SBC PEA SBC INC SBC SED SBC PLX XCE JSR SBC INC SBC""".split()
# modos por coluna baixa (padrao) com excecoes
def modo(op):
    lo, hi = op & 0xF, op >> 4
    esp = {0x00: 'imm8', 0x02: 'imm8', 0x20: 'abs', 0x22: 'long', 0x40: '', 0x60: '', 0x44: 'mv', 0x54: 'mv',
           0x62: 'rel16', 0x82: 'rel16', 0x80: 'rel', 0xC2: 'imm8', 0xE2: 'imm8', 0x4C: 'abs', 0x5C: 'long',
           0x6C: '(abs)', 0x7C: '(abs,X)', 0xDC: '[abs]', 0xFC: '(abs,X)', 0xF4: 'abs', 0xD4: 'dp', 0x14: 'dp',
           0x04: 'dp', 0x0C: 'abs', 0x1C: 'abs', 0x64: 'dp', 0x74: 'dp,X', 0x9C: 'abs', 0x9E: 'abs,X',
           0x89: 'immM', 0xA0: 'immX', 0xA2: 'immX', 0xC0: 'immX', 0xE0: 'immX', 0x96: 'dp,Y', 0xB6: 'dp,Y',
           0xBE: 'abs,Y', 0x34: 'dp,X', 0x3C: 'abs,X', 0x24: 'dp', 0x2C: 'abs', 0x94: 'dp,X', 0xB4: 'dp,X',
           0xBC: 'abs,X', 0x84: 'dp', 0x86: 'dp', 0x8C: 'abs', 0x8E: 'abs', 0xA4: 'dp', 0xA6: 'dp',
           0xAC: 'abs', 0xAE: 'abs', 0xC4: 'dp', 0xCC: 'abs', 0xE4: 'dp', 0xEC: 'abs'}
    if op in esp: return esp[op]
    if lo == 0 and hi & 1: return 'rel'
    if lo in (0x8, 0xA, 0xB): return ''
    if lo == 0x1: return '(dp,X)' if not hi & 1 else '(dp),Y'
    if lo == 0x2: return '(dp)'
    if lo == 0x3: return 'sr,S' if not hi & 1 else '(sr,S),Y'
    if lo == 0x5: return 'dp' if not hi & 1 else 'dp,X'
    if lo == 0x6: return 'dp' if not hi & 1 else 'dp,X'
    if lo == 0x7: return '[dp]' if not hi & 1 else '[dp],Y'
    if lo == 0x9: return 'immM' if not hi & 1 else 'abs,Y'
    if lo == 0xD: return 'abs' if not hi & 1 else 'abs,X'
    if lo == 0xE: return 'abs' if not hi & 1 else 'abs,X'
    if lo == 0xF: return 'long' if not hi & 1 else 'long,X'
    if lo == 0x4 or lo == 0xC: return 'abs' if lo == 0xC else 'dp'
    return '?'
TAM = {'': 1, 'imm8': 2, 'dp': 2, 'dp,X': 2, 'dp,Y': 2, '(dp,X)': 2, '(dp),Y': 2, '(dp)': 2, 'sr,S': 2,
       '(sr,S),Y': 2, '[dp]': 2, '[dp],Y': 2, 'rel': 2, 'abs': 3, 'abs,X': 3, 'abs,Y': 3, '(abs)': 3,
       '(abs,X)': 3, '[abs]': 3, 'rel16': 3, 'mv': 3, 'long': 4, 'long,X': 4}
def main():
    rom = open(sys.argv[1], 'rb').read()
    b, a = sys.argv[2].split(':'); b = int(b, 16); a = int(a, 16)
    n = int(sys.argv[3]); m = int(sys.argv[4]) if len(sys.argv) > 4 else 1; x = int(sys.argv[5]) if len(sys.argv) > 5 else 1
    for _ in range(n):
        o = (b << 15) | (a & 0x7FFF); op = rom[o]; md = modo(op)
        t = 3 - m if md == 'immM' else 3 - x if md == 'immX' else TAM[md]
        by = rom[o:o + t]; v = int.from_bytes(by[1:], 'little') if t > 1 else 0
        if md in ('rel',): arg = '$%04X' % ((a + 2 + (v - 256 if v > 127 else v)) & 0xFFFF)
        elif md == 'rel16': arg = '$%04X' % ((a + 3 + (v - 65536 if v > 32767 else v)) & 0xFFFF)
        elif md.startswith('imm'): arg = '#$%0*X' % (2 * (t - 1), v)
        elif md == '': arg = ''
        else: arg = md.replace('dp', '$%02X' % v).replace('abs', '$%04X' % v).replace('long', '$%06X' % v).replace('sr', '$%02X' % v) if md != 'mv' else '$%02X,$%02X' % (by[2], by[1])
        print('%02X:%04X  %-12s %s %s' % (b, a, by.hex(' '), MN[op], arg))
        if op == 0xC2: m = 0 if v & 0x20 else m; x = 0 if v & 0x10 else x
        if op == 0xE2: m = 1 if v & 0x20 else m; x = 1 if v & 0x10 else x
        a += t
main()
