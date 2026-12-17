"""Monta o pacote da musica dublada (repositorio proprio, separado do port e do pacote HD).

Leva so mods/disco (substituicoes.tsv + os .bin da abertura dublada ja no formato do jogo) e um
LEIA-ME. Extraido na pasta do port (a que tem mods/), o jogo toca a abertura dublada no menu.
Nada e enviado a lugar nenhum.
    python -I ferramentas/pacote_musica.py <pasta_de_saida>
"""
import os
import sys
import zipfile

PASTA = 'mods/disco'
NOME = 'ben10-musica-dublada.zip'
LEIA_ME = """Ben 10: Protetor da Terra - musica do menu dublada (port para PC)

O que tem aqui
- mods/disco: a abertura dublada em portugues, convertida para o formato de audio do jogo,
  e a lista de onde ela entra (substituicoes.tsv).

Como instalar
Extraia este zip na pasta do port (a que tem a pasta mods). Para voltar a musica original,
apague a pasta mods/disco.

Creditos
A abertura dublada pertence aos seus detentores. Este pacote e separado do port, sem fins
comerciais.

Aviso de remocao
Se voce detem os direitos deste conteudo e quer que ele saia do ar, abra uma issue no
repositorio: ele sera removido.
"""


def main():
    saida = sys.argv[1] if len(sys.argv) > 1 else 'pacote_musica'
    os.makedirs(saida, exist_ok=True)
    arquivos = sorted(os.listdir(PASTA))
    if not arquivos:
        sys.exit('mods/disco vazio (rode na raiz do projeto)')
    caminho = os.path.join(saida, NOME)
    with zipfile.ZipFile(caminho, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('LEIA-ME.txt', LEIA_ME)
        for nome in arquivos:
            z.write(os.path.join(PASTA, nome), PASTA + '/' + nome)
    print('%s: %d arquivos, %.1f MB' % (caminho, len(arquivos), os.path.getsize(caminho) / 2**20))


if __name__ == '__main__':
    main()
