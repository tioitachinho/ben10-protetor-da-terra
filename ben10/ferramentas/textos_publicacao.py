"""Copia mods/ptbr/textos.tsv para o pacote publicado sem texto do jogo.

As chaves "=<texto em ingles>" (texto original do jogo) viram "~<fnv1a64 do texto>", que o runtime
tambem aceita (ben10_game_overrides.cpp). Ficam so os IDs (nomes de registro) e a nossa traducao.
    python -I ferramentas/textos_publicacao.py <entrada.tsv> <saida.tsv>
"""
import re
import sys


def unescape(s):
    # Mesmas regras do unescapeTsv do runtime.
    out, i = bytearray(), 0
    raw = s.encode('utf-8')
    while i < len(raw):
        c = raw[i]
        if c == 0x5C and i + 1 < len(raw):  # barra invertida
            i += 1
            n = raw[i]
            if n == ord('x') and i + 2 < len(raw) and re.fullmatch(rb'[0-9a-fA-F]{2}', raw[i + 1:i + 3]):
                out.append(int(raw[i + 1:i + 3], 16))
                i += 2
            else:
                out.append({ord('n'): 10, ord('t'): 9}.get(n, n))
        elif c != 13:
            out.append(c)
        i += 1
    return bytes(out)


def fnv1a64(data):
    h = 0xcbf29ce484222325
    for b in data:
        h = ((h ^ b) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return h


def main(entrada, saida):
    trocadas = 0
    with open(entrada, encoding='utf-8-sig') as f, open(saida, 'w', encoding='utf-8', newline='\n') as o:
        for linha in f:
            linha = linha.rstrip('\r\n')
            if linha.startswith('#'):
                if 'catalogo_textos' in linha:
                    continue  # o catalogo (texto do jogo) nao vai no pacote
                o.write(linha + '\n')
                continue
            if '\t' not in linha:
                continue
            chave, texto = linha.split('\t', 1)
            if chave.startswith('='):
                chave = '~%016x' % fnv1a64(unescape(chave)[1:])
                trocadas += 1
            o.write(chave + '\t' + texto + '\n')
    print('%s: %d chaves com texto do jogo trocadas por hash' % (saida, trocadas))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
