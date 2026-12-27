#ifndef PS2_REPORT_H
#define PS2_REPORT_H

#include <string>

// "Informar problema": abre no navegador a página de issue nova do GitHub do port, já com a versão,
// o Windows, a placa de vídeo e as opções que mais importam. Nada é enviado pelo jogo: a pessoa
// revisa e envia pelo site, com a conta dela. O texto não leva caminhos nem o nome do usuário.
namespace ps2x::report
{
    // Nome da placa que o renderizador abriu (antes disso vale a que o Windows informa).
    void setGpu(const std::string &name);
    std::string issueUrl();
    // false: o Windows não conseguiu abrir o navegador. PS2X_ISSUE_TESTE=1 só escreve o endereço no log.
    bool openIssue();
}

#endif
