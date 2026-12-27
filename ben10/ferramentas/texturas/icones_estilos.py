"""Icones de botao nos estilos Xbox e Nintendo, para a opcao "Icones dos botoes" do port.

Desenhos nossos (vetor, mesmas pecas do icones_ps.py): nada do jogo entra no arquivo gerado. O
runtime cola cada icone por cima da imagem de fonte do jogo (ou da versao HD dela) na hora.
O icone segue a POSICAO do botao: a cruz (embaixo) vira A no Xbox e B no Nintendo.

Uso (na raiz do projeto): python -I ferramentas/texturas/icones_estilos.py
Gera ps2xRuntime/src/lib/button_icons.inc e logs/icones_<estilo>.png (para conferir).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import controle_estilos as ce  # noqa: E402
import icones_ps as ps  # noqa: E402

E = ps.ESCALA
SAIDA = 'ferramentas/PS2Recomp/ps2xRuntime/src/lib/button_icons.inc'
FONTES = ['8d4a4065479c3d30', 'b3075f36d17e5445']   # 256x512, guardadas de cabeca para baixo
CONTROLE = '24a7d6945ee72420'                        # 512x256, em pe

BRANCO = (240, 240, 240)
FACES = {
    'xbox': {'cruz': ('A', (108, 200, 72)), 'circulo': ('B', (240, 84, 74)),
             'quadrado': ('X', (70, 156, 240)), 'triangulo': ('Y', (250, 200, 50))},
    'nintendo': {'cruz': ('B', BRANCO), 'circulo': ('A', BRANCO),
                 'quadrado': ('Y', BRANCO), 'triangulo': ('X', BRANCO)},
}
OMBROS = {
    'xbox': {'L1': 'LB', 'R1': 'RB', 'L2': 'LT', 'R2': 'RT'},
    'nintendo': {'L1': 'L', 'R1': 'R', 'L2': 'ZL', 'R2': 'ZR'},
}
ANALOGICOS = {'xbox': {'anaL': 'LS', 'anaR3': 'RS'}, 'nintendo': {'anaL': 'L', 'anaR3': 'R'}}

CONTROLE_TOPO = 4   # as 3 primeiras linhas da imagem do controle sao outra coisa do jogo: ficam


def face(estilo, nome, w, h):
    letra, cor = FACES[estilo][nome]
    t = ps.Tela(w, h)
    s = min(w, h)
    cx, cy, r = w / 2, h / 2, s / 2 - s * 0.03
    t.pintar(lambda x, y: ps.d_circulo(x, y, cx, cy, r), ps.ARO + (255,))
    t.pintar(lambda x, y: ps.d_circulo(x, y, cx, cy, r - s * 0.045),
             ps.gradiente(cy - r, cy + r, ps.FUNDO_TOPO, ps.FUNDO_BASE))
    t.texto(letra, s * 0.50, cor)
    return t


def start(estilo, w, h):
    t = ps.Tela(w, h)
    cx, cy, r = w / 2, h / 2, h / 2 - 3
    t.pintar(lambda x, y: ps.d_circulo(x, y, cx, cy, r), ps.ARO + (255,))
    t.pintar(lambda x, y: ps.d_circulo(x, y, cx, cy, r - h * 0.045),
             ps.gradiente(cy - r, cy + r, ps.FUNDO_TOPO, ps.FUNDO_BASE))
    a, tr = h * 0.20, h * 0.042
    if estilo == 'xbox':   # botao Menu: tres riscos
        t.pintar(lambda x, y: min(ps.d_segmento(x, y, cx - a, cy + k * h * 0.15, cx + a, cy + k * h * 0.15)
                                  for k in (-1, 0, 1)) - tr, BRANCO + (255,))
    else:                  # botao +
        t.pintar(lambda x, y: min(ps.d_segmento(x, y, cx - a, cy, cx + a, cy),
                                  ps.d_segmento(x, y, cx, cy - a, cx, cy + a)) - tr * 1.3, BRANCO + (255,))
    return t


def bytes_rgba(t, virar):
    """RGBA com alfa 0-255 (o runtime converte para o 128 = opaco do PS2)."""
    out = bytearray(t.w * t.h * 4)
    for i, (r, g, b, a) in enumerate(t.px):
        if a > 0:
            out[i * 4:i * 4 + 4] = bytes(min(255, int(v / a + 0.5)) for v in (r, g, b)) + bytes([min(255, int(a * 255 + 0.5))])
    if virar:
        n = t.w * 4
        out = bytearray(b''.join(bytes(out[y * n:y * n + n]) for y in reversed(range(t.h))))
    return out


def embutir(linhas, nome, dados):
    linhas.append('static const unsigned char %s[%d] = {' % (nome, len(dados)))
    linhas += ['    ' + ''.join('%d,' % v for v in dados[i:i + 32]) for i in range(0, len(dados), 32)]
    linhas.append('};')


def main():
    LARG = 1024
    # (textura 0 = fontes; x, y, w, h na textura original; limpar antes?)
    pecas = [(0, n, x, y, w, h, 1, None) for n, x, y, w, h in ps.ICONES if n != 'direcional']
    pos, px, py, alto = [], 0, 0, 0
    for p in pecas:
        W, H = p[4] * E, p[5] * E
        if px + W > LARG:
            px, py, alto = 0, py + alto, 0
        pos.append((px, py))
        px, alto = px + W, max(alto, H)
    ALT = py + alto
    linhas = ['// Gerado por ferramentas/texturas/icones_estilos.py. Desenhos do projeto. Nao editar a mao.', '',
              'struct IconRect { int texture, x, y, w, h, clear, atlasX, atlasY; };',
              'static const uint64_t kIconFontKeys[] = {%s};' % ', '.join('0x%sull' % k for k in FONTES),
              'static const uint64_t kIconPadKey = 0x%sull;' % CONTROLE,
              'static const int kIconScale = %d;' % E, 'static const int kIconPadTop = %d;' % CONTROLE_TOPO, 'static const IconRect kIconRects[] = {']
    for p, (ax, ay) in zip(pecas, pos):
        linhas.append('    {%d, %d, %d, %d, %d, %d, %d, %d}, // %s' % (p[0], p[2], p[3], p[4], p[5], p[6], ax, ay, p[1]))
    linhas.append('};')
    for estilo in ('xbox', 'nintendo'):
        atlas = bytearray(LARG * ALT * 4)
        for (tex, nome, x, y, w, h, limpar, c), (ax, ay) in zip(pecas, pos):
            W, H = w * E, h * E
            if nome in ps.COR:
                t = face(estilo, nome, W, H)
            elif nome in OMBROS[estilo]:
                t = ps.botao_ombro(OMBROS[estilo][nome], W, H, gatilho=nome.endswith('2'))
            elif nome == 'START':
                t = start(estilo, W, H)
            else:
                t = ps.analogico(ANALOGICOS[estilo][nome], W, H)
            b = bytes_rgba(t, True)
            for yy in range(H):
                d = ((ay + yy) * LARG + ax) * 4
                atlas[d:d + W * 4] = b[yy * W * 4:(yy + 1) * W * 4]
        png = 'logs/icones_%s.png' % estilo
        ps.gravar_rgba(atlas, LARG, ALT, png)
        dados = open(png, 'rb').read()
        embutir(linhas, 'kIcons' + estilo.capitalize(), dados)
        # O controle inteiro (o do jogo e um DualShock), com o desenho do estilo.
        controle = ce.desenhar(estilo, FACES[estilo])[CONTROLE_TOPO * E:]
        png2 = 'logs/controle_%s.png' % estilo
        ps.gravar_rgba(controle.tobytes(), controle.shape[1], controle.shape[0], png2)
        embutir(linhas, 'kPad' + estilo.capitalize(), open(png2, 'rb').read())
        print(png, LARG, ALT, len(dados), 'bytes')
    with open(SAIDA, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(linhas) + '\n')
    print('gravado', SAIDA)


if __name__ == '__main__':
    main()
