"""Gera as fontes do menu Omnitrix (F1 e tela inicial) embutidas no runtime.

Fontes livres (SIL Open Font License 1.1), as mesmas do esboco aprovado:
  - Audiowide (Astigmatic) para titulos e botoes;
  - Exo 2 (Natanael Gama) para o texto, nos pesos 500, 700 e 800.
Origem: ferramentas/esboco_menu_omnitrix/fonte_html/fonts (subconjunto "latin" do Google Fonts).
A Exo 2 e variavel; aqui viram instancias fixas, porque o ImGui nao le fontes variaveis.

Uso: python ferramentas/fontes_menu/gerar_fontes.py
Saida: ferramentas/fontes_menu/*.ttf e ps2xRuntime/src/lib/omni_fonts.inc
"""
from pathlib import Path

from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

BASE = Path(__file__).resolve().parent
ORIGEM = BASE.parent / "esboco_menu_omnitrix" / "fonte_html" / "fonts"
SAIDA_INC = BASE.parent / "PS2Recomp" / "ps2xRuntime" / "src" / "lib" / "omni_fonts.inc"


def main():
    fontes = []
    audiowide = TTFont(ORIGEM / "f0.woff2")
    audiowide.flavor = None
    destino = BASE / "Audiowide.ttf"
    audiowide.save(destino)
    fontes.append(("kAudiowide", destino))
    for peso in (500, 700, 800):
        exo = TTFont(ORIGEM / "f5.woff2")
        fixa = instancer.instantiateVariableFont(exo, {"wght": peso})
        fixa.flavor = None
        destino = BASE / f"Exo2-{peso}.ttf"
        fixa.save(destino)
        fontes.append((f"kExo2_{peso}", destino))

    linhas = ["// Gerado por ferramentas/fontes_menu/gerar_fontes.py. Fontes SIL Open Font License 1.1:",
              "// Audiowide (c) Astigmatic; Exo 2 (c) Natanael Gama. Nao editar a mao.", ""]
    for nome, caminho in fontes:
        dados = caminho.read_bytes()
        linhas.append(f"alignas(4) static const unsigned char {nome}[{len(dados)}] = {{")
        for i in range(0, len(dados), 24):
            linhas.append("    " + ",".join(str(b) for b in dados[i:i + 24]) + ",")
        linhas.append("};")
        linhas.append("")
        print(f"{caminho.name}: {len(dados)} bytes")
    SAIDA_INC.write_text("\n".join(linhas), encoding="ascii")
    print("gerado", SAIDA_INC)


if __name__ == "__main__":
    main()
