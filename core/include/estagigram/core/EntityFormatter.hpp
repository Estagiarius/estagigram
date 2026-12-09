/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include "estagigram/core/Types.hpp"

#include <string>
#include <vector>

namespace estagigram::core {

struct FormattedText {
    std::string text_plain{};
    std::vector<TextEntity> entities{};
};

class EntityFormatter {
public:
    // Analisa markdown simples (**negrito**, __italico__, `mono`, ```bloco```, [texto](url) e URLs soltas)
    static FormattedText parseMarkdown(const std::string& input);

    // Converte texto + entidades para HTML seguro do bb::cascades::Label (<html>...</html>)
    static std::string toCascadesHtml(const std::string& text_plain, const std::vector<TextEntity>& entities);

    static std::string serializeEntitiesJson(const std::vector<TextEntity>& entities);
    static std::vector<TextEntity> deserializeEntitiesJson(const std::string& json_str);

    // Fallback seguro para objetos TL desconhecidos (Seção 5 da ERS)
    static std::string unsupportedFallbackText() {
        return "Mensagem não suportada nesta versão do Estagigram";
    }
};

} // namespace estagigram::core
