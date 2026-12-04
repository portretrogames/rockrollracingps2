/* Criador Rock n' Roll Racing PS2 — a parte do jogo (criador comum do ps2-port-kit 0.13.0).
 * Reconhece a ROM americana do usuário (.sfc/.smc ou um .zip com ela), confere o CRC (o mesmo que o
 * runtime confere: kit/snes/arquivos/files.c, JOGO_SNES_ROM_CRC do ps2/jogo_snes.h) e diz com que nome
 * ela vai: RNRR.SFC (ROM solta; um .smc com o cabeçalho de 512 bytes vai sem ele) ou RNRR.ZIP (o .zip
 * inteiro, que o runtime abre). O resto (pasta APPS/RNRR, ISO para o OPL, ZIP, gravar no pendrive) é do
 * kit: kit/ferramentas/criador. Usa CriadorNucleo (no navegador vem antes deste arquivo; no Node o
 * criar.js põe em globalThis). Nada é lido inteiro além do necessário (o .zip: só o diretório).
 * Arquivos do port que vão junto da ROM na pasta APPS e na ISO (o TRAPACAS.TXT): o pacote/jogo_criador.py
 * põe antes deste arquivo um RNRR_EXTRAS = {nome: base64}; sem ele (este arquivo sozinho), vai só a ROM. */
const JogoCriador = (() => {
  'use strict';
  const N = () => CriadorNucleo;

  const ROM_BYTES = 1048576;            /* JOGO_SNES_ROM_BYTES */
  const CABECALHO = 512;                /* cabeçalho de copiadora dos .smc antigos */
  const ROM_CRC = 0x7D06F473;           /* JOGO_SNES_ROM_CRC_HEX: Rock N' Roll Racing (USA) */
  const NOME_ROM = 'RNRR.SFC', NOME_ZIP = 'RNRR.ZIP';   /* nomes da lista JOGO_SNES_ROM_NOMES */

  class ErroRom extends Error {
    constructor(codigo, detalhe) { super(codigo); this.codigo = codigo; Object.assign(this, detalhe || {}); }
  }
  const esc0 = (s) => String(s).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
  const u16 = (d, i) => d[i] | (d[i + 1] << 8);
  const u32 = (d, i) => (d[i] | (d[i + 1] << 8) | (d[i + 2] << 16) | (d[i + 3] << 24)) >>> 0;
  const dec = new TextDecoder();

  /* Os arquivos do port (RNRR_EXTRAS, do pacote/jogo_criador.py) no formato da lista do criador. */
  function extras() {
    if (typeof RNRR_EXTRAS === 'undefined') return [];
    return Object.entries(RNRR_EXTRAS).map(([nome, b64]) => ({ nome, dados: Uint8Array.from(atob(b64), (c) => c.charCodeAt(0)) }));
  }
  const itemExtras = () => extras().some((e) => e.nome === 'TRAPACAS.TXT')
    ? [{ classe: 'ok', html: 'A lista de trapaças (<code>TRAPACAS.TXT</code>) vai junto: ligue na tela AJUSTES ou com L2+R2+SELECT. ' +
                    'Se você pôs códigos seus no TRAPACAS.TXT do pendrive, guarde uma cópia antes de gravar: ele volta à lista padrão.' }] : [];

  /* Lê o diretório central do .zip (só o fim do arquivo) e devolve as entradas .sfc/.smc com o CRC e o
     tamanho que o próprio .zip guarda, o método e onde começa o cabeçalho local. O registro do fim
     (EOCD) só vale se o comentário dele fecha no fim do arquivo; o diretório tem de caber antes dele e
     ter todas as entradas que declara (revisão 04/12/2026). */
  async function entradasZip(p) {
    const fimLer = Math.min(p.tamanho, 65535 + 22);
    const base = p.tamanho - fimLer;
    const cauda = await N().ler(p, base, fimLer);
    let eocd = -1;
    for (let i = cauda.length - 22; i >= 0; i--)
      if (u32(cauda, i) === 0x06054b50 && i + 22 + u16(cauda, i + 20) === cauda.length) { eocd = i; break; }
    if (eocd < 0) throw new ErroRom('ZIP_RUIM');
    if (u16(cauda, eocd + 4) !== 0 || u16(cauda, eocd + 6) !== 0) throw new ErroRom('ZIP_VARIOS_DISCOS');
    const n = u16(cauda, eocd + 10), tam = u32(cauda, eocd + 12), ini = u32(cauda, eocd + 16);
    if (ini + tam > base + eocd) throw new ErroRom('ZIP_RUIM');
    const dir = await N().ler(p, ini, tam);
    const lista = [];
    let o = 0;
    for (let k = 0; k < n; k++) {
      if (o + 46 > dir.length || u32(dir, o) !== 0x02014b50) throw new ErroRom('ZIP_RUIM');
      const flags = u16(dir, o + 8), metodo = u16(dir, o + 10);
      const crc = u32(dir, o + 16), comprimido = u32(dir, o + 20), tamanho = u32(dir, o + 24);
      const ln = u16(dir, o + 28), le = u16(dir, o + 30), lc = u16(dir, o + 32), local = u32(dir, o + 42);
      if (o + 46 + ln + le + lc > dir.length) throw new ErroRom('ZIP_RUIM');
      const nome = dec.decode(dir.subarray(o + 46, o + 46 + ln));
      /* o carregador do PS2 (files.c) ignora nomes de 256 bytes ou mais */
      if (/\.(sfc|smc)$/i.test(nome) && ln < 256) lista.push({ nome, crc, tamanho, comprimido, flags, metodo, local });
      o += 46 + ln + le + lc;
    }
    return lista;
  }

  /* Descomprime a entrada (sem guardar: só o CRC e a contagem) para conferir os bytes de verdade, não só o
     que o diretório diz. Só os formatos que o unzip do PS2 abre: guardado (0) ou deflate (8), sem senha. */
  async function conferirEntrada(p, e) {
    if (e.flags & 1) throw new ErroRom('ZIP_SENHA', { nome: e.nome });
    if (e.metodo !== 0 && e.metodo !== 8) throw new ErroRom('ZIP_METODO', { nome: e.nome, metodo: e.metodo });
    const lh = await N().ler(p, e.local, 30);
    if (lh.length < 30 || u32(lh, 0) !== 0x04034b50) throw new ErroRom('ZIP_RUIM');
    const ini = e.local + 30 + u16(lh, 26) + u16(lh, 28);
    if (ini + e.comprimido > p.tamanho) throw new ErroRom('ZIP_RUIM');
    const blob = p.arq.slice(p.ini + ini, p.ini + ini + e.comprimido);
    let fluxo = blob.stream();
    if (e.metodo === 8) {
      if (typeof DecompressionStream === 'undefined') return null;   /* navegador antigo: fica o CRC do diretório */
      fluxo = fluxo.pipeThrough(new DecompressionStream('deflate-raw'));
    }
    let c = 0, n = 0;
    try {
      for (const leitor = fluxo.getReader(); ;) {
        const { done, value } = await leitor.read();
        if (done) break;
        n += value.length;
        if (n > ROM_BYTES) throw new ErroRom('ZIP_DADOS', { nome: e.nome });
        c = N().crc32(value, c);
      }
    } catch (x) {
      if (x instanceof ErroRom) throw x;
      throw new ErroRom('ZIP_DADOS', { nome: e.nome });
    }
    if (n !== ROM_BYTES || c !== ROM_CRC) throw new ErroRom('ZIP_DADOS', { nome: e.nome });
    return c;
  }

  /* Tudo de uma vez: reconhece, confere o CRC e devolve o que o criador do kit grava ({arquivos}) e as
     linhas da tela ({itens}). progresso(texto, fração 0..1). */
  async function conferir(arquivos, progresso) {
    const roms = [], zips = [], outros = [];
    for (const a of arquivos) {
      const nome = a.name || '';
      if (/\.zip$/i.test(nome)) zips.push(a);
      else if (/\.(sfc|smc)$/i.test(nome)) roms.push(a);
      else outros.push({ nome, tamanho: a.size });
    }
    if (roms.length + zips.length > 1)
      throw new ErroRom('VARIAS', { nomes: [...roms, ...zips].map((a) => a.name) });
    if (roms.length) {
      const a = roms[0];
      let p;
      if (a.size === ROM_BYTES) p = N().pedaco(a, 0, ROM_BYTES);
      else if (a.size === ROM_BYTES + CABECALHO) p = N().pedaco(a, CABECALHO, ROM_BYTES + CABECALHO);
      else throw new ErroRom('TAMANHO', { nome: a.name, tamanho: a.size });
      const crc = await N().crcPedaco(p, (f) => progresso && progresso('Conferindo a ROM', f));
      if (crc !== ROM_CRC) throw new ErroRom('CRC', { nome: a.name, crc });
      const sem = a.size !== ROM_BYTES;
      return {
        arquivos: [{ nome: NOME_ROM, pedaco: p, crc }, ...extras()],
        itens: [{ classe: 'ok', html: `Rock N' Roll Racing (USA): ${esc0(a.name)} · conferida (CRC ${N().hex8(crc)})` +
                  (sem ? ' · o cabeçalho de 512 bytes do .smc fica de fora' : '') }, ...itemExtras()],
      };
    }
    if (zips.length) {
      const a = zips[0], p = N().pedaco(a, 0, a.size);
      const lista = await entradasZip(p);
      const boa = lista.find((e) => e.tamanho === ROM_BYTES && e.crc === ROM_CRC);
      if (!boa) throw new ErroRom('ZIP_SEM_ROM', { nome: a.name, lista });
      progresso && progresso('Conferindo a ROM dentro do .zip', 0);
      await conferirEntrada(p, boa);
      const crc = await N().crcPedaco(p, (f) => progresso && progresso('Conferindo o .zip', f));
      return {
        arquivos: [{ nome: NOME_ZIP, pedaco: p, crc }, ...extras()],
        itens: [{ classe: 'ok', html: `Rock N' Roll Racing (USA) dentro de ${esc0(a.name)} (${esc0(boa.nome)}) · conferida (CRC ${N().hex8(boa.crc)})` }, ...itemExtras()],
      };
    }
    throw new ErroRom('SEM_ROM', { outros });
  }

  function explicaErro(e, esc) {
    esc = esc || esc0;
    const h = (n) => N().hex8(n);
    if (e.codigo === 'VARIAS') return 'Escolha um arquivo só (a ROM .sfc/.smc ou um .zip com ela). Foram escolhidos: ' +
      e.nomes.map((n) => `<code>${esc(n)}</code>`).join(', ') + '.';
    if (e.codigo === 'TAMANHO') return `<code>${esc(e.nome)}</code> tem ${Number(e.tamanho).toLocaleString('pt-BR')} bytes; ` +
      'a ROM americana do Rock n\' Roll Racing tem 1.048.576 (ou 1.049.088 com o cabeçalho de .smc). Pode ser outra versão ou um arquivo incompleto.';
    if (e.codigo === 'CRC') return `<code>${esc(e.nome)}</code> tem o tamanho certo, mas o CRC é ${h(e.crc)}; o port precisa da ` +
      `ROM americana sem modificação (CRC ${h(ROM_CRC)}). Versões europeia, japonesa ou com patch não servem.`;
    if (e.codigo === 'ZIP_SEM_ROM') {
      const l = (e.lista || []).map((x) => `<li><code>${esc(x.nome)}</code>: ${x.tamanho.toLocaleString('pt-BR')} bytes, CRC ${h(x.crc)}</li>`).join('');
      return `Não achei a ROM americana (CRC ${h(ROM_CRC)}, 1.048.576 bytes) dentro de <code>${esc(e.nome)}</code>.` +
        (l ? `<ul>${l}</ul>` : ' O .zip não tem nenhum .sfc/.smc.') + ' Se a ROM tiver cabeçalho (.smc de 1.049.088 bytes), extraia e escolha o .smc.';
    }
    if (e.codigo === 'ZIP_RUIM') return 'Não consegui ler esse .zip (arquivo incompleto ou outro formato).';
    if (e.codigo === 'ZIP_VARIOS_DISCOS') return 'Esse .zip é dividido em partes; o PS2 não abre. Extraia a ROM e escolha o .sfc.';
    if (e.codigo === 'ZIP_SENHA') return `A ROM em <code>${esc(e.nome)}</code> está protegida por senha; o PS2 não abre. Extraia e escolha o .sfc.`;
    if (e.codigo === 'ZIP_METODO') return `A ROM em <code>${esc(e.nome)}</code> foi comprimida num formato que o PS2 não abre (método ${e.metodo}; ` +
      'só "deflate" ou sem compressão). Extraia e escolha o .sfc, ou refaça o .zip no formato comum.';
    if (e.codigo === 'ZIP_DADOS') return `A ROM em <code>${esc(e.nome)}</code> não confere depois de descomprimida (o .zip está corrompido). Extraia de novo ou escolha o .sfc.`;
    if (e.codigo === 'SEM_ROM') return 'Escolha a ROM do Rock n\' Roll Racing americano (.sfc ou .smc) ou um .zip com ela.';
    return 'Não consegui ler o arquivo: ' + esc(e.message || e);
  }

  const textoEscolha = 'A ROM do Rock n\' Roll Racing americano (USA): <code>.sfc</code>, <code>.smc</code> ou um ' +
    '<code>.zip</code> com ela dentro (um arquivo só).';

  return { conferir, explicaErro, textoEscolha, aceitar: '.sfc,.smc,.zip,.SFC,.SMC,.ZIP',
           ROM_BYTES, ROM_CRC, NOME_ROM, NOME_ZIP, ErroRom, entradasZip, conferirEntrada, extras };
})();

if (typeof module !== 'undefined') module.exports = JogoCriador;
