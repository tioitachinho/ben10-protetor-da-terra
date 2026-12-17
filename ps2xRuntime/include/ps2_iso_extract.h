#ifndef PS2_ISO_EXTRACT_H
#define PS2_ISO_EXTRACT_H

#include <cstdint>
#include <filesystem>
#include <string>

// Ben 10: confere uma ISO do PS2 (ISO 9660) e extrai os arquivos dela para a pasta do jogo,
// numa thread própria. A ISO só é lida. Arquivos que já existem com o mesmo tamanho ficam como
// estão; memory cards, saves_backup e settings.ini nunca são tocados.
namespace ps2x::iso
{
    struct Check
    {
        bool ok = false;          // é o jogo esperado
        bool readable = false;    // é uma ISO 9660 legível
        std::string bootElf;      // ex.: SLES_549.52 (de SYSTEM.CNF)
        std::string volume;       // identificador do volume
        uint64_t bytes = 0;       // soma dos arquivos
        uint32_t files = 0;
        std::string message;      // para mostrar na tela
    };
    // expectedElf: nome do executável que o SYSTEM.CNF deve apontar (ex.: "SLES_549.52").
    Check inspect(const std::filesystem::path &iso, const std::string &expectedElf);

    enum class State : uint8_t
    {
        Idle,
        Running,
        Done,
        Failed,
    };
    struct Progress
    {
        State state = State::Idle;
        uint64_t done = 0;
        uint64_t total = 0;
        uint32_t copied = 0;  // arquivos gravados
        uint32_t skipped = 0; // já estavam iguais
        std::string current;
        std::string message;
    };
    void startExtract(const std::filesystem::path &iso, const std::filesystem::path &destination);
    Progress progress();
}

#endif // PS2_ISO_EXTRACT_H
