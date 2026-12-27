"""Redesenha os icones de botao da fonte do jogo no estilo PlayStation moderno.

Os icones (X, triangulo, circulo, quadrado, L1/R1/L2/R2, direcional, START, analogicos) ficam
no fim da textura da fonte (256x512, guardada de cabeca para baixo). Este script desenha cada um
em vetor (campo de distancia com borda suave, Python puro) no tamanho da textura HD (4x) e cola
por cima do PNG HD ja existente, no mesmo retangulo. Os icones tematicos do jogo (analogico com
respingo verde, setas vermelhas, quadrado verde) ficam como estao.

Uso (na raiz do projeto): python -I ferramentas/texturas/icones_ps.py [chave ...]
A transparencia segue a do PS2 (128 = opaco), como nos PNG extraidos.
Sem chave: as duas texturas de fonte que o jogo usa. Guarda o PNG anterior em
mods/texturas/icones_antes/ (uma vez).
"""
import math
import os
import shutil
import subprocess
import sys

HD = 'mods/texturas/hd'
ANTES = 'mods/texturas/icones_antes'
CHAVES = ['8d4a4065479c3d30', 'b3075f36d17e5445']
ESCALA = 4
FONTE = 'C\\:/Windows/Fonts/segoeuib.ttf'

# Retangulos na textura original (x, y, largura, altura), y como no PNG (de cabeca para baixo).
ICONES = [
    ('cruz', 0, 488, 20, 20),
    ('triangulo', 24, 488, 20, 20),
    ('circulo', 48, 488, 20, 20),
    ('quadrado', 72, 488, 20, 20),
    ('cruz', 195, 458, 16, 16),       # X pequeno
    ('L1', 71, 455, 26, 18),
    ('R1', 161, 456, 28, 20),
    ('L2', 105, 423, 26, 18),
    ('R2', 140, 424, 28, 20),
    ('START', 104, 457, 51, 21),
    ('direcional', 68, 419, 28, 26),
    ('anaL', 0, 421, 42, 25),
    ('anaR3', 185, 420, 42, 25),
]

# Cores dos simbolos (paleta PlayStation atual).
COR = {
    'cruz': (124, 178, 232),
    'circulo': (255, 102, 102),
    'triangulo': (64, 226, 160),
    'quadrado': (255, 105, 248),
}


def ffmpeg_raw(args, entrada=None):
    return subprocess.run(['ffmpeg', '-v', 'error'] + args, input=entrada, capture_output=True, check=True).stdout


def ler_rgba(png):
    sz = subprocess.run(['ffprobe', '-v', 'error', '-show_entries', 'stream=width,height', '-of', 'csv=p=0', png],
                        capture_output=True, check=True, text=True).stdout.strip().split(',')
    w, h = int(sz[0]), int(sz[1])
    return bytearray(ffmpeg_raw(['-i', png, '-pix_fmt', 'rgba', '-f', 'rawvideo', '-'])), w, h


def gravar_rgba(buf, w, h, png):
    ffmpeg_raw(['-y', '-f', 'rawvideo', '-pix_fmt', 'rgba', '-s', '%dx%d' % (w, h), '-i', '-', png], bytes(buf))


def texto_mascara(texto, tamanho):
    """Mascara 8 bits do texto em branco, recortada justa: (bytes, w, h)."""
    W, H = tamanho * len(texto) + 40, tamanho * 2
    raw = ffmpeg_raw(['-f', 'lavfi', '-i', 'color=c=black:s=%dx%d' % (W, H), '-vf',
                      "drawtext=fontfile='%s':text='%s':fontsize=%d:fontcolor=white:x=20:y=(h-th)/2"
                      % (FONTE, texto, tamanho), '-frames:v', '1', '-pix_fmt', 'gray', '-f', 'rawvideo', '-'])
    cols = [x for x in range(W) if any(raw[y * W + x] > 8 for y in range(H))]
    rows = [y for y in range(H) if any(raw[y * W + x] > 8 for x in range(cols[0], cols[-1] + 1))]
    x0, x1, y0, y1 = cols[0], cols[-1] + 1, rows[0], rows[-1] + 1
    w, h = x1 - x0, y1 - y0
    return bytes(raw[(y0 + y) * W + x0 + x] for y in range(h) for x in range(w)), w, h


# ---- campos de distancia (negativo = dentro) ----
def d_circulo(px, py, cx, cy, r):
    return math.hypot(px - cx, py - cy) - r


def d_retangulo(px, py, cx, cy, hw, hh, r):
    qx, qy = abs(px - cx) - hw + r, abs(py - cy) - hh + r
    return math.hypot(max(qx, 0), max(qy, 0)) + min(max(qx, qy), 0) - r


def d_segmento(px, py, ax, ay, bx, by):
    vx, vy, wx, wy = bx - ax, by - ay, px - ax, py - ay
    t = max(0.0, min(1.0, (wx * vx + wy * vy) / (vx * vx + vy * vy)))
    return math.hypot(wx - vx * t, wy - vy * t)


def d_poligono(px, py, pts):
    d = min(d_segmento(px, py, *pts[i], *pts[(i + 1) % len(pts)]) for i in range(len(pts)))
    dentro = False
    for i in range(len(pts)):
        (ax, ay), (bx, by) = pts[i], pts[(i + 1) % len(pts)]
        if (ay > py) != (by > py) and px < ax + (py - ay) * (bx - ax) / (by - ay):
            dentro = not dentro
    return -d if dentro else d


def cobertura(d):
    return max(0.0, min(1.0, 0.5 - d))


class Tela:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.px = [[0.0, 0.0, 0.0, 0.0] for _ in range(w * h)]  # cor pre-multiplicada + alfa

    def pintar(self, campo, cor):
        """cor: funcao (x, y) -> (r, g, b, a) ou tupla."""
        for y in range(self.h):
            for x in range(self.w):
                c = cobertura(campo(x + 0.5, y + 0.5))
                if c <= 0:
                    continue
                r, g, b, a = cor(x, y) if callable(cor) else cor
                a = a / 255.0 * c
                p = self.px[y * self.w + x]
                p[0] = r * a + p[0] * (1 - a)
                p[1] = g * a + p[1] * (1 - a)
                p[2] = b * a + p[2] * (1 - a)
                p[3] = a + p[3] * (1 - a)

    def texto(self, texto, altura, cor, cx=None, cy=None):
        m, mw, mh = texto_mascara(texto, int(altura * 1.45))
        k = altura / mh
        tw, th = mw * k, altura
        ox = (self.w if cx is None else 2 * cx) / 2 - tw / 2
        oy = (self.h if cy is None else 2 * cy) / 2 - th / 2
        for y in range(self.h):
            for x in range(self.w):
                # amostra bilinear da mascara
                u, v = (x + 0.5 - ox) / k - 0.5, (y + 0.5 - oy) / k - 0.5
                if u < -1 or v < -1 or u > mw or v > mh:
                    continue
                x0, y0 = math.floor(u), math.floor(v)
                fx, fy = u - x0, v - y0
                def at(i, j):
                    return m[j * mw + i] if 0 <= i < mw and 0 <= j < mh else 0
                s = (at(x0, y0) * (1 - fx) * (1 - fy) + at(x0 + 1, y0) * fx * (1 - fy)
                     + at(x0, y0 + 1) * (1 - fx) * fy + at(x0 + 1, y0 + 1) * fx * fy) / 255.0
                if s <= 0:
                    continue
                p = self.px[y * self.w + x]
                for i in range(3):
                    p[i] = cor[i] * s + p[i] * (1 - s)
                p[3] = s + p[3] * (1 - s)

    def rgba(self):
        out = bytearray(self.w * self.h * 4)
        for i, (r, g, b, a) in enumerate(self.px):
            if a > 0:
                out[i * 4:i * 4 + 4] = bytes((min(255, int(r / a + 0.5)), min(255, int(g / a + 0.5)),
                                              min(255, int(b / a + 0.5)), int(a * 128 + 0.5)))
        return out


def gradiente(y0, y1, c0, c1, a=255):
    def f(x, y):
        t = max(0.0, min(1.0, (y - y0) / max(1, y1 - y0)))
        return tuple(int(c0[i] + (c1[i] - c0[i]) * t) for i in range(3)) + (a,)
    return f


FUNDO_TOPO, FUNDO_BASE, ARO = (58, 58, 64), (20, 20, 24), (150, 150, 160)


def botao_face(tipo, w, h):
    t = Tela(w, h)
    s = min(w, h)
    cx, cy, r = w / 2, h / 2, s / 2 - s * 0.03
    t.pintar(lambda x, y: d_circulo(x, y, cx, cy, r), ARO + (255,))
    t.pintar(lambda x, y: d_circulo(x, y, cx, cy, r - s * 0.045), gradiente(cy - r, cy + r, FUNDO_TOPO, FUNDO_BASE))
    cor = COR[tipo] + (255,)
    tr = s * 0.045  # meia espessura do traco
    if tipo == 'cruz':
        a = s * 0.21
        t.pintar(lambda x, y: min(d_segmento(x, y, cx - a, cy - a, cx + a, cy + a),
                                  d_segmento(x, y, cx - a, cy + a, cx + a, cy - a)) - tr, cor)
    elif tipo == 'circulo':
        rr = s * 0.21
        t.pintar(lambda x, y: abs(d_circulo(x, y, cx, cy, rr)) - tr, cor)
    elif tipo == 'quadrado':
        a = s * 0.18
        t.pintar(lambda x, y: abs(d_retangulo(x, y, cx, cy, a, a, s * 0.02)) - tr, cor)
    elif tipo == 'triangulo':
        rr = s * 0.25
        yc = cy + s * 0.03
        pts = [(cx + rr * math.cos(math.radians(a)), yc - rr * math.sin(math.radians(a))) for a in (90, 210, 330)]
        t.pintar(lambda x, y: abs(d_poligono(x, y, pts)) - tr, cor)
    return t


def botao_ombro(nome, w, h, gatilho=None):
    t = Tela(w, h)
    cx, cy = w / 2, h / 2
    hw, hh = w / 2 - 2, h / 2 - 2
    if gatilho is None:
        gatilho = nome.endswith('2')
    if gatilho:
        # gatilho: topo bem arredondado, base reta
        def forma(x, y, enc=0.0):
            return min(d_retangulo(x, y, cx, cy, hw - enc, hh - enc, (hh - enc) * 0.9),
                    max(d_retangulo(x, y, cx, cy, hw - enc, hh - enc, h * 0.1), cy - y))
    else:
        def forma(x, y, enc=0.0):
            return d_retangulo(x, y, cx, cy, hw - enc, hh - enc, h * 0.22)
    t.pintar(lambda x, y: forma(x, y), ARO + (255,))
    t.pintar(lambda x, y: forma(x, y, h * 0.06), gradiente(cy - hh, cy + hh, FUNDO_TOPO, FUNDO_BASE))
    t.texto(nome, h * 0.52, (245, 245, 245), cy=cy + (h * 0.04 if gatilho else 0))
    return t


def botao_start(w, h):
    t = Tela(w, h)
    cx, cy = w / 2, h / 2
    hw, hh = w / 2 - 2, h * 0.36
    t.pintar(lambda x, y: d_retangulo(x, y, cx, cy, hw, hh, hh), ARO + (255,))
    t.pintar(lambda x, y: d_retangulo(x, y, cx, cy, hw - h * 0.05, hh - h * 0.05, hh - h * 0.05),
             gradiente(cy - hh, cy + hh, FUNDO_TOPO, FUNDO_BASE))
    t.texto('START', h * 0.36, (245, 245, 245))
    return t


def direcional(w, h):
    t = Tela(w, h)
    cx, cy = w / 2, h / 2
    s = min(w, h)
    L, b = s / 2 - 2, s * 0.17

    def cruz(x, y, enc=0.0):
        return min(d_retangulo(x, y, cx, cy, L - enc, b - enc, s * 0.05),
                   d_retangulo(x, y, cx, cy, b - enc, L - enc, s * 0.05))
    t.pintar(cruz, ARO + (255,))
    t.pintar(lambda x, y: cruz(x, y, s * 0.035), gradiente(cy - L, cy + L, FUNDO_TOPO, FUNDO_BASE))
    # setinhas brancas nas quatro pontas
    a, p = s * 0.075, L * 0.62
    for dx, dy in ((0, -1), (0, 1), (-1, 0), (1, 0)):
        ox, oy = cx + dx * p, cy + dy * p
        px_, py_ = -dy, dx
        pts = [(ox + dx * a, oy + dy * a), (ox - dx * a * 0.6 + px_ * a, oy - dy * a * 0.6 + py_ * a),
               (ox - dx * a * 0.6 - px_ * a, oy - dy * a * 0.6 - py_ * a)]
        t.pintar(lambda x, y, pts=pts: d_poligono(x, y, pts), (230, 230, 230, 255))
    return t


def analogico(rotulo, w, h):
    t = Tela(w, h)
    cx, cy = w / 2, h / 2
    r = h / 2 - 2
    t.pintar(lambda x, y: d_circulo(x, y, cx, cy, r), ARO + (255,))
    t.pintar(lambda x, y: d_circulo(x, y, cx, cy, r - h * 0.045), gradiente(cy - r, cy + r, (40, 40, 46), (14, 14, 18)))
    # topo concavo do analogico
    ri = r * 0.72
    t.pintar(lambda x, y: d_circulo(x, y, cx, cy, ri), gradiente(cy - ri, cy + ri, (18, 18, 22), (70, 70, 78)))
    t.pintar(lambda x, y: abs(d_circulo(x, y, cx, cy, ri)) - h * 0.012, (110, 110, 120, 255))
    t.texto(rotulo, h * 0.40, (245, 245, 245))
    return t


def desenhar(nome, w, h):
    if nome in COR:
        return botao_face(nome, w, h)
    if nome in ('L1', 'R1', 'L2', 'R2'):
        return botao_ombro(nome, w, h)
    if nome == 'START':
        return botao_start(w, h)
    if nome == 'direcional':
        return direcional(w, h)
    if nome == 'anaL':
        return analogico('L', w, h)
    if nome == 'anaR3':
        return analogico('R3', w, h)
    raise ValueError(nome)


def main():
    chaves = sys.argv[1:] or CHAVES
    desenhos = {}
    for nome, x, y, w, h in ICONES:
        W, H = w * ESCALA, h * ESCALA
        if (nome, W, H) not in desenhos:
            desenhos[(nome, W, H)] = desenhar(nome, W, H).rgba()
    os.makedirs(ANTES, exist_ok=True)
    for k in chaves:
        png = os.path.join(HD, k + '.png')
        guardado = os.path.join(ANTES, k + '.png')
        if not os.path.exists(guardado):
            shutil.copy2(png, guardado)
        buf, TW, TH = ler_rgba(guardado)
        e = TW // 256
        for nome, x, y, w, h in ICONES:
            W, H = w * e, h * e
            img = desenhos.get((nome, W, H)) or desenhar(nome, W, H).rgba()
            X0, Y0 = x * e, y * e
            # limpa o retangulo (com 1 texel de folga) e cola o desenho de cabeca para baixo
            for yy in range(max(0, Y0 - e), min(TH, Y0 + H + e)):
                a, b = max(0, X0 - e) , min(TW, X0 + W + e)
                buf[(yy * TW + a) * 4:(yy * TW + b) * 4] = bytes((b - a) * 4)
            for yy in range(H):
                src = (H - 1 - yy) * W * 4
                dst = ((Y0 + yy) * TW + X0) * 4
                buf[dst:dst + W * 4] = img[src:src + W * 4]
        gravar_rgba(buf, TW, TH, png)
        print('gravado', png)


if __name__ == '__main__':
    main()
