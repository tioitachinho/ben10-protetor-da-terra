"""Gera o icone do exe (icone.ico) sem dependencias: emblema original (nao e arte do jogo).

Disco escuro, anel verde neon e uma estrela de quatro pontas verde no centro, no tom da tela inicial.
Para usar outro icone, troque icone.ico (16 a 256 px) e recompile: ps2xRuntime/res/ps2x.rc aponta para ele.
    python -I ferramentas/icone/gerar_icone.py
"""
import math
import struct
import sys
import zlib
from pathlib import Path

SAIDA = Path(__file__).with_name("icone.ico")
TAMANHOS = (16, 24, 32, 48, 64, 128, 256)
SS = 4  # supersampling por eixo

VERDE = (124, 255, 58)
VERDE_ESCURO = (47, 184, 10)
FUNDO = (10, 26, 8)
BORDA = (6, 14, 4)


def estrela(x, y, raio_ponta, raio_vale):
    """Dentro da estrela de 4 pontas (eixos), contorno curvo entre ponta e vale."""
    # Estrela pontuda (curva tipo astroide), mais um miolo redondo de raio_vale.
    p = 0.55
    if (abs(x) / raio_ponta) ** p + (abs(y) / raio_ponta) ** p <= 1.0:
        return True
    return math.hypot(x, y) <= raio_vale


def cor(px, py):
    """Cor RGBA de um ponto em coordenadas -1..1."""
    r = math.hypot(px, py)
    if r > 1.0:
        return (0, 0, 0, 0)
    if r > 0.94:
        return BORDA + (255,)
    if r > 0.80:  # anel verde com leve degrade
        k = (r - 0.80) / 0.14
        c = tuple(int(VERDE[i] * (1 - k) + VERDE_ESCURO[i] * k) for i in range(3))
        return c + (255,)
    if r > 0.74:
        return BORDA + (255,)
    if estrela(px, py, 0.62, 0.17):
        k = min(1.0, r / 0.62)
        c = tuple(int(255 * (1 - k) * 0.55 + VERDE[i] * (0.45 + 0.55 * k)) for i in range(3))
        return c + (255,)
    brilho = max(0.0, 1.0 - r / 0.74) * 0.35  # halo verde no fundo
    c = tuple(int(FUNDO[i] + (VERDE[i] - FUNDO[i]) * brilho) for i in range(3))
    return c + (255,)


def imagem(n):
    linhas = []
    for y in range(n):
        linha = bytearray([0])  # filtro PNG "none"
        for x in range(n):
            soma = [0, 0, 0, 0]
            for sy in range(SS):
                for sx in range(SS):
                    px = ((x + (sx + 0.5) / SS) / n) * 2 - 1
                    py = ((y + (sy + 0.5) / SS) / n) * 2 - 1
                    r, g, b, a = cor(px, py)
                    soma[0] += r * a
                    soma[1] += g * a
                    soma[2] += b * a
                    soma[3] += a
            a = soma[3] / (SS * SS)
            if soma[3]:
                linha += bytes(int(soma[i] / soma[3]) for i in range(3))
            else:
                linha += b"\0\0\0"
            linha.append(int(round(a)))
        linhas.append(bytes(linha))
    return png(n, b"".join(linhas))


def png(n, cru):
    def bloco(tipo, dados):
        return struct.pack(">I", len(dados)) + tipo + dados + struct.pack(">I", zlib.crc32(tipo + dados) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n" + bloco(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 6, 0, 0, 0))
            + bloco(b"IDAT", zlib.compress(cru, 9)) + bloco(b"IEND", b""))


def main():
    imagens = [(n, imagem(n)) for n in TAMANHOS]
    cab = struct.pack("<HHH", 0, 1, len(imagens))
    pos = 6 + 16 * len(imagens)
    dir_, dados = b"", b""
    for n, img in imagens:
        dir_ += struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32, len(img), pos)
        pos += len(img)
        dados += img
    SAIDA.write_bytes(cab + dir_ + dados)
    print(f"{SAIDA} ({SAIDA.stat().st_size} bytes, {len(imagens)} tamanhos)")
    if "--png" in sys.argv:
        SAIDA.with_suffix(".png").write_bytes(imagens[-1][1])


if __name__ == "__main__":
    main()
