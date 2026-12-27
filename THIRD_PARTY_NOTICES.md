# Avisos de terceiros / Third-party notices

Textos completos na pasta `licencas`. / Full texts in the `licencas` folder.

| Componente | Onde está | Licença |
|---|---|---|
| PS2Recomp (ran-j) e o fork PS2Recomp-DevilKings (DavvidMac), com as mudanças deste port | `Ben10.exe` | GPL-3.0 |
| paraLLEl-GS e Granite (Arntzen Software) | `Ben10.exe` | LGPL-3.0+ / MIT |
| raylib e GLFW | `Ben10.exe` | zlib |
| Dear ImGui e rlImGui | `Ben10.exe` | MIT / zlib |
| SDL2 | `Ben10.exe` | zlib |
| Fontes Audiowide (Astigmatic) e Exo 2 (Natanael Gama), embutidas no menu | `Ben10.exe` | SIL Open Font License 1.1 |
| FFmpeg n7.1 (libavcodec, libavformat, libavutil, libswresample, libswscale), versão LGPL sem `--enable-gpl` nem `--enable-nonfree`, compilada por System233/ffmpeg-msvc-prebuilt (`ffmpeg-n7.1-241205-lgpl-amd64-shared.zip`) | `avcodec-61.dll`, `avformat-61.dll`, `avutil-59.dll`, `swresample-5.dll`, `swscale-8.dll` | LGPL-2.1+ |
| brotli | `brotlicommon.dll`, `brotlidec.dll`, `brotlienc.dll` | MIT |
| libjxl | `jxl.dll`, `jxl_cms.dll`, `jxl_threads.dll` | BSD-3-Clause (+ PATENTS) |
| libwebp e libsharpyuv | `libwebp.dll`, `libwebpmux.dll`, `libsharpyuv.dll` | BSD-3-Clause (+ PATENTS) |
| zlib | `zlib1.dll` | zlib |
| Microsoft Visual C++ runtime | `msvcp140.dll`, `vcruntime140.dll`, `vcruntime140_1.dll` | redistribuição sob os termos do Visual Studio |

**FFmpeg (LGPL):** as DLLs são separadas e podem ser trocadas por outras versões compatíveis. Código-fonte: https://ffmpeg.org/releases/ffmpeg-7.1.tar.xz e o script da compilação em https://github.com/System233/ffmpeg-msvc-prebuilt (tag `n7.1-241205`). / The DLLs are separate and replaceable; source at the links above.

**paraLLEl-GS (LGPL):** as mudanças deste port estão em `ben10/parallel-gs/ben10.patch`, no repositório do projeto. / This port's changes are in that patch, in the project repository.

**Código-fonte do port (GPL-3.0):** o código do runtime e do recompilador está publicado no repositório do projeto no GitHub. Se o endereço deixar de existir, uma cópia do mesmo código será fornecida a quem recebeu este pacote, por até três anos após esta versão, pedindo pelas issues do repositório. / Source offer: same terms, on request through the repository's issues, for three years.
