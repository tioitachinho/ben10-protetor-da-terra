"""Desenho do controle (tela Opcoes > Controle) nos estilos Xbox e Nintendo.

Desenho nosso, em vetor, sem logos. Substitui a imagem do controle do jogo (512x256, aqui em 4x).
O jogo escreve os nomes das acoes em lugares fixos: por isso as pontas das linhas (PONTAS) ficam
exatamente onde estavam, e so o caminho ate cada botao muda.
Usado por icones_estilos.py.
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import icones_ps as ps  # noqa: E402

W, H, MEIO = 2048, 1024, 1002
VERDE, AMARELO, PRETO = (62, 222, 52), (210, 255, 0), (8, 8, 10)
FUNDO = (73, 195, 58)          # cor sob o transparente (igual a do jogo): evita borda escura no filtro
YY, XX = np.mgrid[0:H, 0:W].astype(np.float32) + 0.5

PONTAS = {'L2': (495, 88), 'L1': (350, 200), 'R2': (1543, 72), 'R1': (1632, 191), 'select': (747, 384),
          'start': (975, 328), 'quadrado': (1231, 381), 'triangulo': (1652, 352), 'circulo': (1731, 463),
          'cruz': (1712, 676), 'anaL': (707, 908), 'anaR': (1291, 908)}


def circulo(cx, cy, r):
    return np.hypot(XX - cx, YY - cy) - r


def retangulo(cx, cy, hw, hh, r):
    qx, qy = np.abs(XX - cx) - hw + r, np.abs(YY - cy) - hh + r
    return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r


def segmento(a, b):
    vx, vy, wx, wy = b[0] - a[0], b[1] - a[1], XX - a[0], YY - a[1]
    t = np.clip((wx * vx + wy * vy) / (vx * vx + vy * vy), 0, 1)
    return np.hypot(wx - vx * t, wy - vy * t)


def poligono(pts):
    # so perto da forma (o resto e "longe"): o desenho inteiro cai de minutos para segundos
    x0, x1 = int(max(0, min(p[0] for p in pts) - 12)), int(min(W, max(p[0] for p in pts) + 12))
    y0, y1 = int(max(0, min(p[1] for p in pts) - 12)), int(min(H, max(p[1] for p in pts) + 12))
    X, Y = XX[y0:y1, x0:x1], YY[y0:y1, x0:x1]
    d2, dentro = np.full(X.shape, 1e9, np.float32), np.zeros(X.shape, bool)
    for a, b in zip(pts, pts[1:] + pts[:1]):
        if a == b:
            continue
        vx, vy = b[0] - a[0], b[1] - a[1]
        wx, wy = X - a[0], Y - a[1]
        t = np.clip((wx * vx + wy * vy) / (vx * vx + vy * vy), 0, 1)
        d2 = np.minimum(d2, (wx - vx * t) ** 2 + (wy - vy * t) ** 2)
        if vy:
            dentro ^= ((a[1] > Y) != (b[1] > Y)) & (X < a[0] + wy * vx / vy)
    out = np.full((H, W), 1e3, np.float32)
    d = np.sqrt(d2)
    out[y0:y1, x0:x1] = np.where(dentro, -d, d)
    return out


def curva(pts, n=8):
    """Catmull-Rom fechada pelos pontos."""
    out, k = [], len(pts)
    for i in range(k):
        p0, p1, p2, p3 = (np.array(pts[(i + j) % k], float) for j in (-1, 0, 1, 2))
        for s in range(n):
            t = s / n
            q = 0.5 * (2 * p1 + (p2 - p0) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t + (3 * p1 - p0 - 3 * p2 + p3) * t ** 3)
            out.append((float(q[0]), float(q[1])))
    return out


def espelhar(metade):
    """metade: (distancia do meio, y) do topo ate embaixo, lado direito."""
    dir_ = [(MEIO + dx, y) for dx, y in metade]
    esq = [(MEIO - dx, y) for dx, y in reversed(metade) if dx > 0]
    return dir_ + esq


class Quadro:
    def __init__(self):
        self.cor = np.zeros((H, W, 3), np.float32)
        self.alfa = np.zeros((H, W), np.float32)

    def pintar(self, d, cor, mascara=None):
        self.cobrir(np.clip(0.5 - d, 0, 1) if mascara is None else np.clip(0.5 - d, 0, 1) * mascara, cor)

    def cobrir(self, a, cor):
        if isinstance(cor, tuple) and len(cor) == 4:      # degrade vertical: (cor de cima, cor de baixo, y0, y1)
            t = np.clip((YY - cor[2]) / (cor[3] - cor[2]), 0, 1)[..., None]
            cor = np.array(cor[0], np.float32) * (1 - t) + np.array(cor[1], np.float32) * t
        else:
            cor = np.array(cor, np.float32)
        self.cor = cor * a[..., None] + self.cor * (1 - a[..., None])     # pre-multiplicada
        self.alfa = a + self.alfa * (1 - a)

    def peca(self, d, topo, base, y0, y1, borda=VERDE, larg=7):
        self.pintar(d, (topo, base, y0, y1))
        self.pintar(np.abs(d + larg / 2) - larg / 2, borda)

    def letra(self, texto, cx, cy, altura, cor):
        m, mw, mh = ps.texto_mascara(texto, 160)
        m = np.frombuffer(m, np.uint8).reshape(mh, mw).astype(np.float32) / 255
        k = altura / mh
        # media de 4x4 amostras por pixel: a mascara e bem maior que a letra final
        u0, v0 = (XX - (cx - mw * k / 2)) / k, (YY - (cy - altura / 2)) / k
        a = np.zeros((H, W), np.float32)
        for i in range(4):
            for j in range(4):
                u = np.floor(u0 + ((i + 0.5) / 4 - 0.5) / k).astype(int)
                v = np.floor(v0 + ((j + 0.5) / 4 - 0.5) / k).astype(int)
                ok = (u >= 0) & (u < mw) & (v >= 0) & (v < mh)
                a[ok] += m[v[ok], u[ok]] / 16
        self.cobrir(a, cor)

    def rgba(self):
        a = self.alfa[..., None]
        rgb = np.where(a > 0, self.cor / np.maximum(a, 1e-6), np.array(FUNDO, np.float32))
        return np.clip(np.concatenate([rgb, a * 255], -1) + 0.5, 0, 255).astype(np.uint8)


ESCURO, MEDIO, CLARO = (36, 35, 38), (58, 57, 61), (92, 91, 96)

# Proporcoes tiradas das fotos dos controles (Xbox Series e Switch Pro); desenho nosso, sem logos.
CORPO = {
    'xbox': [(0, 262), (225, 264), (345, 276), (490, 316), (548, 362), (580, 442), (645, 639), (688, 801),
             (684, 883), (648, 950), (580, 982), (512, 940), (438, 859), (345, 796), (248, 772), (0, 772)],
    'nintendo': [(0, 262), (260, 262), (440, 276), (540, 312), (578, 356), (624, 471), (672, 632), (704, 799),
                 (704, 883), (664, 960), (575, 985), (492, 955), (440, 883), (394, 806), (345, 764), (260, 756), (0, 756)],
}
# estilo -> centros: analogico esquerdo, direcional, analogico direito, select, start
LUGARES = {
    'xbox': dict(anaL=(600, 455), dpad=(815, 622), anaR=(1192, 622), select=(888, 500), start=(1116, 500)),
    'nintendo': dict(anaL=(600, 458), dpad=(792, 612), anaR=(1190, 610), select=(854, 378), start=(1150, 378)),
}
FACES = {'triangulo': (1386, 380), 'circulo': (1497, 466), 'cruz': (1386, 552), 'quadrado': (1275, 466)}


def desenhar(estilo, faces):
    """faces: {'cruz': (letra, cor), ...}. Devolve RGBA (H, W, 4) com alfa 0-255."""
    q, lug = Quadro(), LUGARES[estilo]

    # gatilhos (atras) e botoes de ombro (nas fotos os gatilhos ficam escondidos; aqui aparecem um pouco,
    # porque as linhas do jogo apontam para eles)
    for lado in (-1, 1):
        x = MEIO + lado * 408
        gat = curva([(x - lado * 96, 250), (x - lado * 82, 160), (x - lado * 44, 126), (x + lado * 40, 124),
                     (x + lado * 88, 164), (x + lado * 116, 270)])
        q.peca(poligono(gat), CLARO, ESCURO, 110, 230)
        omb = curva([(MEIO + lado * dx, y) for dx, y in
                     ((228, 268), (262, 208), (330, 194), (440, 206), (536, 262), (584, 344), (566, 372), (440, 330), (300, 300))])
        q.peca(poligono(omb), CLARO, ESCURO, 190, 330)

    # corpo
    corpo = poligono(curva(espelhar(CORPO[estilo])))
    q.peca(corpo, (84, 83, 87), (40, 38, 41), 280, 940, larg=9)
    dentro = np.clip(-corpo - 9, 0, 1)
    q.pintar(np.abs(corpo + 26) - 1.5, (104, 103, 108), dentro * (YY < 560) * np.clip((560 - YY) / 200, 0, 1))
    # empunhaduras
    for lado in (-1, 1):
        if estilo == 'nintendo':     # recorte reto na diagonal, com textura mais escura
            g = poligono([(MEIO + lado * dx, y) for dx, y in ((640, 462), (340, 772), (340, 1010), (760, 1010), (760, 462))])
            q.pintar(g, (30, 29, 32), dentro * 0.6)
            q.pintar(np.abs(g) - 2.5, PRETO, dentro)
        else:                        # sombra na parte de dentro da empunhadura
            g = poligono(curva([(MEIO + lado * dx, y) for dx, y in
                                ((602, 990), (548, 870), (455, 790), (330, 752), (240, 800), (400, 1000))]))
            q.pintar(g, (22, 21, 24), dentro * 0.75)
            q.pintar(np.abs(g) - 2, PRETO, dentro)

    # analogicos
    for nome in ('anaL', 'anaR'):
        cx, cy = lug[nome]
        q.pintar(circulo(cx, cy, 92), PRETO)
        q.pintar(circulo(cx, cy, 87), ((20, 20, 22), (70, 69, 73), cy - 87, cy + 87))
        q.peca(circulo(cx, cy, 70), (78, 77, 81), (44, 43, 46), cy - 70, cy + 70)
        q.pintar(np.abs(circulo(cx, cy, 48)) - 2, (28, 27, 30))

    # direcional
    cx, cy = lug['dpad']
    if estilo == 'xbox':
        q.pintar(circulo(cx, cy, 98), PRETO)
        q.pintar(circulo(cx, cy, 93), (MEDIO, CLARO, cy - 93, cy + 93))
    cruz = np.minimum(retangulo(cx, cy, 80, 27, 7), retangulo(cx, cy, 27, 80, 7))
    q.pintar(cruz - 5, PRETO)
    q.peca(cruz, (74, 73, 77), (42, 41, 44), cy - 80, cy + 80)

    if estilo == 'nintendo':
        for dx, dy in ((0, -1), (0, 1), (-1, 0), (1, 0)):
            ox, oy = cx + dx * 58, cy + dy * 58
            q.pintar(poligono([(ox + dx * 9, oy + dy * 9), (ox - dx * 5 + dy * 9, oy - dy * 5 + dx * 9),
                               (ox - dx * 5 - dy * 9, oy - dy * 5 - dx * 9)]), (215, 215, 218))

    # select / start e botoes do meio (formas simples, sem logo)
    BR = (225, 225, 228)
    sx, sy = lug['select']
    tx, ty = lug['start']
    for x, y in ((sx, sy), (tx, ty)):
        q.pintar(circulo(x, y, 33), PRETO)
        q.peca(circulo(x, y, 29), MEDIO, ESCURO, y - 29, y + 29, larg=5)
    if estilo == 'xbox':
        q.pintar(np.abs(retangulo(sx - 4, sy - 4, 9, 7, 1)) - 1.6, BR)
        q.pintar(np.abs(retangulo(sx + 4, sy + 4, 9, 7, 1)) - 1.6, BR)
        for k in (-8, 0, 8):
            q.pintar(segmento((tx - 11, ty + k), (tx + 11, ty + k)) - 2, BR)
        q.pintar(circulo(MEIO, 424, 42), PRETO)
        q.pintar(circulo(MEIO, 424, 37), ((250, 250, 250), (190, 190, 194), 387, 461))
        # compartilhar
        q.pintar(retangulo(MEIO, 562, 30, 18, 18), PRETO)
        q.pintar(retangulo(MEIO, 562, 27, 15, 15), (MEDIO, ESCURO, 547, 577))
        q.pintar(np.minimum(np.minimum(segmento((MEIO - 10, 562), (MEIO - 10, 569)), segmento((MEIO + 10, 562), (MEIO + 10, 569))),
                            np.minimum(segmento((MEIO - 10, 569), (MEIO + 10, 569)), segmento((MEIO, 554), (MEIO, 564)))) - 1.4, BR)
    else:
        q.pintar(segmento((sx - 11, sy), (sx + 11, sy)) - 3, BR)
        q.pintar(np.minimum(segmento((tx - 11, ty), (tx + 11, ty)), segmento((tx, ty - 11), (tx, ty + 11))) - 3, BR)
        q.peca(retangulo(MEIO - 90, 462, 20, 20, 5), MEDIO, ESCURO, 442, 482, borda=PRETO, larg=4)
        q.pintar(np.abs(circulo(MEIO - 90, 462, 8)) - 1.8, BR)
        q.peca(circulo(MEIO + 90, 462, 24), MEDIO, ESCURO, 438, 486, borda=PRETO, larg=4)
        hx = MEIO + 90
        casa = poligono([(hx - 12, 463), (hx, 451), (hx + 12, 463), (hx + 8, 463), (hx + 8, 473), (hx - 8, 473), (hx - 8, 463)])
        q.pintar(casa, BR)

    # botoes de acao
    for nome, (x, y) in FACES.items():
        q.pintar(circulo(x, y, 51), PRETO)
        q.peca(circulo(x, y, 46), MEDIO, (22, 22, 24), y - 46, y + 46, larg=5)
        q.letra(faces[nome][0], x, y, 40, faces[nome][1])

    # linhas ate os nomes
    f = FACES
    al, ar = lug['anaL'], lug['anaR']
    linhas = {
        'L2': [(560, 108), (578, 160)], 'L1': [(440, 206), (532, 258)],
        'R2': [(1450, 84), (1418, 158)], 'R1': [(1540, 182), (1470, 254)],
        'select': [(sx - 31, sy)] if estilo == 'nintendo' else [(785, 440), (sx - 25, sy - 17)],
        'start': [(1070, 338), (tx - 12, ty - 28)],
        'quadrado': [(f['quadrado'][0] - 26, f['quadrado'][1] - 36)],
        'triangulo': [(1500, 356), (f['triangulo'][0] + 34, f['triangulo'][1] - 20)],
        'circulo': [(1620, 463), (f['circulo'][0] + 38, f['circulo'][1] - 8)],
        'cruz': [(1520, 676), (f['cruz'][0] + 30, f['cruz'][1] + 28)],
        'anaL': [(707, 820), (636, 700), (al[0] + 6, al[1] + 24)],
        'anaR': [(1291, 800), (ar[0] + 22, ar[1] + 14)],
    }
    for nome, caminho in linhas.items():
        p = PONTAS[nome]
        todos = [p] + caminho
        d = np.full((H, W), 1e9, np.float32)
        for a, b in zip(todos, todos[1:]):
            d = np.minimum(d, segmento(a, b))
        q.pintar(np.abs(circulo(*p, 25)) - 6, (30, 70, 20))
        q.pintar(np.abs(circulo(*p, 25)) - 3.5, (150, 235, 40))
        q.pintar(d - 5, AMARELO)
        q.pintar(circulo(*p, 10), AMARELO)
        q.pintar(circulo(*todos[-1], 14), AMARELO)
    return q.rgba()


if __name__ == '__main__':
    import icones_estilos as ie
    for e in sys.argv[1:] or ('xbox', 'nintendo'):
        im = desenhar(e, ie.FACES[e])
        ps.gravar_rgba(im.tobytes(), W, H, 'logs/controle_%s.png' % e)
        fundo = np.array((22, 78, 50), np.float32)
        a = im[..., 3:4] / 255
        previa = np.concatenate([im[..., :3] * a + fundo * (1 - a), np.full((H, W, 1), 255)], -1).astype(np.uint8)
        ps.gravar_rgba(previa.tobytes(), W, H, 'logs/controle_%s_previa.png' % e)
        print(e)
