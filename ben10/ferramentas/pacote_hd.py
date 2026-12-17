"""Monta o pacote HD (videos e texturas ampliados) como .zip, para anexar a um release.

O zip guarda mods/videos/hd, mods/texturas/hd e mods/texturas/hd_en, mais LEIA-ME.txt com
creditos e aviso de remocao; o jogo (aba "Pacote HD" do F1) o extrai na pasta que tem mods/.
Os arquivos ja sao comprimidos (mkv, png), entao vao sem nova compressao.
O limite de um anexo de release do GitHub e 2 GB: acima de 1,9 GB o script divide o pacote em
partes (<nome>.zip, <nome>-2.zip, ...), cada uma um zip completo que se extrai sozinho.

Uso (na raiz do projeto): python -I ferramentas/pacote_hd.py [pasta_de_saida]
Padrao da saida: pacote_hd/ na raiz (fora do git). Nada e enviado a lugar nenhum.
"""
import os
import sys
import zipfile

PASTAS = ['mods/videos/hd', 'mods/texturas/hd', 'mods/texturas/hd_en', 'mods/icone']
NOME = 'ben10-pacote-hd'
LIMITE = 1900 * 1024 * 1024

LEIA_ME = """Ben 10: Protetor da Terra - pacote HD do port para PC

O que tem aqui
- mods/videos/hd: as cenas do jogo ampliadas.
- mods/texturas/hd: texturas do jogo ampliadas 4x (e o logo e os icones redesenhados).
- mods/texturas/hd_en: as texturas com texto em ingles, usadas quando o idioma e English.
- mods/icone: icone com o logo (janela e barra de tarefas; icone.ico serve para atalhos).

Como instalar
No jogo, aperte F1, abra a aba "Pacote HD" e clique em "Baixar pacote HD".
Ou extraia este zip na pasta do port (a que tem a pasta mods).

Creditos
Ben 10: Protector of Earth e seus personagens, imagens, videos e marcas pertencem aos seus
detentores (Cartoon Network, High Voltage Software e D3Publisher). Este pacote so amplia o
conteudo do proprio jogo, sem fins comerciais, e precisa de uma copia original do jogo para
ser usado. Ampliacao feita com Video2X e Real-ESRGAN.

Aviso de remocao
Se voce detem os direitos deste conteudo e quer que ele saia do ar, abra uma issue no
repositorio do pacote: ele sera removido.
"""


def arquivos():
    for pasta in PASTAS:
        for raiz, _, nomes in os.walk(pasta):
            for nome in sorted(nomes):
                caminho = os.path.join(raiz, nome)
                yield caminho, caminho.replace(os.sep, '/')


def main():
    saida = sys.argv[1] if len(sys.argv) > 1 else 'pacote_hd'
    os.makedirs(saida, exist_ok=True)
    lista = list(arquivos())
    if not lista:
        sys.exit('nenhum arquivo HD encontrado (rode na raiz do projeto)')
    partes, atual, tamanho = [], [], 0
    for caminho, nome in lista:
        t = os.path.getsize(caminho)
        if atual and tamanho + t > LIMITE:
            partes.append(atual)
            atual, tamanho = [], 0
        atual.append((caminho, nome))
        tamanho += t
    partes.append(atual)
    for i, parte in enumerate(partes):
        zip_nome = os.path.join(saida, NOME + ('' if i == 0 else '-%d' % (i + 1)) + '.zip')
        with zipfile.ZipFile(zip_nome, 'w', zipfile.ZIP_STORED) as z:
            z.writestr('LEIA-ME.txt', LEIA_ME)
            for caminho, nome in parte:
                z.write(caminho, nome)
        print('%s: %d arquivos, %.0f MB' % (zip_nome, len(parte), os.path.getsize(zip_nome) / 2**20))
    if len(partes) > 1:
        print('AVISO: %d partes; o botao do jogo baixa so a primeira.' % len(partes))


if __name__ == '__main__':
    main()
