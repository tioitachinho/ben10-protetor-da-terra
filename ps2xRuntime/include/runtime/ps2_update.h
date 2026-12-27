#ifndef PS2_UPDATE_H
#define PS2_UPDATE_H

#include <cstdint>
#include <filesystem>
#include <string>

// Atualização do port pela tela inicial (versão de teste; baseada na da WWE SmackDown vs. Raw Collection).
//
// Procurar: a lista de releases do GitHub do port (api.github.com/repos/<dono>/<projeto>/releases), a mais
// nova que não é rascunho nem pré-release, com tag vX.Y.Z e o zip ben10-port*.zip com o SHA-256 que o GitHub
// publica (digest). A resposta fica guardada em .atualizacao\release.json por 6 horas (o GitHub aceita 60
// consultas por hora sem conta) e é usada se a internet falhar.
//
// Atualizar: baixa o zip para .atualizacao\downloads, confere o SHA-256 e entrega ao script
// .atualizacao\Atualizar-Ben10.ps1 (gravado pelo próprio exe), que espera o jogo fechar, guarda cópia de tudo
// o que vai trocar em atualizacao-backups\<data>, troca os arquivos, confere, e desfaz sozinho se algo falhar.
// Nunca toca em: jogo\ (arquivos do disco, settings.ini), mc0\, mc1\, saves_backup\, logs\, o pacote HD
// (mods\videos, mods\texturas, mods\icone, mods\sons, mods\musica) e arquivos .ini.
//
// Voltar à versão anterior: o mesmo script com -Rollback restaura o backup mais recente.
//
// Testes (nada é publicado):
//   PS2X_ATUALIZACAO_URL   outra lista de releases (aceita file:///D:/pasta/releases.json)
//   PS2X_VERSAO_TESTE      finge outra versão instalada (só nesta abertura; não passa para a que reabre)
namespace ps2x::update
{
    enum class Check
    {
        Idle,
        Running,
        Done,
        Failed,
    };

    enum class Install
    {
        Idle,
        Downloading,
        Verifying,
        Ready,  // baixado e conferido: falta fechar e aplicar
        Failed,
    };

    struct Info
    {
        Check check = Check::Idle;
        std::string latest;    // "0.2.0" (sem o v)
        std::string tag;       // "v0.2.0"
        std::string published; // "18/12/2026"
        std::string notes;     // o que mudou (texto simples, várias linhas)
        std::string notesEnglish; // a seção "## English" da release (vazio: não tem)
        std::string page;      // página da release no GitHub
        std::string zipUrl, sha256;
        uint64_t size = 0;
        bool fromCache = false;
        std::string checkError;

        Install install = Install::Idle;
        uint64_t bytes = 0;
        std::string installError;
        std::filesystem::path downloaded;
    };

    // Versão deste exe ("0.1.0"; PS2X_VERSAO na compilação) ou a de PS2X_VERSAO_TESTE.
    std::string installedVersion();
    // a mais nova que b ("0.1.10" > "0.1.9"; v inicial ignorado; até 4 partes).
    bool versionNewer(const std::string &a, const std::string &b);

    // Pasta do exe: é ela que a atualização troca.
    std::filesystem::path installRoot();

    void startCheck(bool force = false);
    Info info();
    // Há versão mais nova que a instalada (a consulta já terminou).
    bool newerAvailable();

    void startDownload();
    // Grava o script, abre-o (ele espera este processo fechar) e devolve true: quem chamou deve fechar o programa.
    bool applyDownloaded(std::string &message);
    bool applyRollback(std::string &message);

    // O backup mais recente que ainda pode ser restaurado ("0.1.0 (de 17/12/2026 22:40)"), vazio se não houver.
    std::string rollbackDescription();
    // Resultado da última atualização/volta (atualizacao-backups\ultimo-resultado.txt), lido uma vez e apagado.
    std::string takeLastResult(bool &ok);

    // Primeira seção do NOVIDADES.txt da instalação (o que mudou na versão instalada).
    std::string installedNotes(bool english = false);

    // Abertura dublada (mods/disco): pacote em repositório próprio, baixado pela tela Arquivos do
    // jogo ou por Pacotes. root: a pasta que tem mods.
    enum class Music
    {
        Idle,
        Downloading,
        Done,
        Failed,
    };
    Music musicState(std::string *message = nullptr);
    // Toca quando o idioma é português e a opção Música dublada (Áudio) está ligada.
    bool musicWanted();
    bool musicInstalled(const std::filesystem::path &root);
    // Baixa (ou baixa de novo) em segundo plano.
    void startMusic(const std::filesystem::path &root);
    // Aumenta quando uma instalação termina: quem já leu mods/disco lê de novo.
    unsigned musicGeneration();
}

#endif // PS2_UPDATE_H
