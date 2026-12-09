/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/core/EntityFormatter.hpp"
#include "estagigram/core/Json.hpp"

#include <algorithm>

namespace estagigram::core {
namespace {

std::string escapeHtml(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\n': out += "<br/>"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

std::string entityKindToString(EntityKind k) {
    switch (k) {
        case EntityKind::Bold: return "bold";
        case EntityKind::Italic: return "italic";
        case EntityKind::Code: return "code";
        case EntityKind::Pre: return "pre";
        case EntityKind::Url: return "url";
        case EntityKind::TextUrl: return "text_url";
        case EntityKind::Mention: return "mention";
    }
    return "bold";
}

EntityKind entityKindFromString(const std::string& s) {
    if (s == "italic") return EntityKind::Italic;
    if (s == "code") return EntityKind::Code;
    if (s == "pre") return EntityKind::Pre;
    if (s == "url") return EntityKind::Url;
    if (s == "text_url") return EntityKind::TextUrl;
    if (s == "mention") return EntityKind::Mention;
    return EntityKind::Bold;
}

bool isUrlTerminator(char c) {
    return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == ')' || c == ']' || c == '>' || c == '"';
}

void detectBareUrls(const std::string& plain, std::vector<TextEntity>& entities) {
    for (std::size_t i = 0; i < plain.size();) {
        bool match_http = plain.compare(i, 7, "http://") == 0;
        bool match_https = plain.compare(i, 8, "https://") == 0;
        if (match_http || match_https) {
            std::size_t start = i;
            while (i < plain.size() && !isUrlTerminator(plain[i])) {
                ++i;
            }
            if (i > start + 8) {
                bool overlaps = false;
                for (const auto& e : entities) {
                    if (e.kind == EntityKind::TextUrl || e.kind == EntityKind::Url) {
                        if (!(i <= e.offset || start >= e.offset + e.length)) {
                            overlaps = true;
                            break;
                        }
                    }
                }
                if (!overlaps) {
                    entities.push_back(TextEntity{EntityKind::Url, start, i - start, plain.substr(start, i - start)});
                }
            }
        } else {
            ++i;
        }
    }
}

} // namespace

FormattedText EntityFormatter::parseMarkdown(const std::string& input) {
    FormattedText res;
    std::size_t i = 0;
    while (i < input.size()) {
        if (input.compare(i, 3, "```") == 0) {
            std::size_t end = input.find("```", i + 3);
            if (end != std::string::npos && end > i + 3) {
                std::size_t off = res.text_plain.size();
                std::string inner = input.substr(i + 3, end - (i + 3));
                if (!inner.empty() && inner.front() == '\n') inner.erase(inner.begin());
                res.text_plain += inner;
                res.entities.push_back(TextEntity{EntityKind::Pre, off, inner.size(), {}});
                i = end + 3;
                continue;
            }
        }
        if (input.compare(i, 2, "**") == 0) {
            std::size_t end = input.find("**", i + 2);
            if (end != std::string::npos && end > i + 2) {
                std::size_t off = res.text_plain.size();
                std::string inner = input.substr(i + 2, end - (i + 2));
                res.text_plain += inner;
                res.entities.push_back(TextEntity{EntityKind::Bold, off, inner.size(), {}});
                i = end + 2;
                continue;
            }
        }
        if (input.compare(i, 2, "__") == 0) {
            std::size_t end = input.find("__", i + 2);
            if (end != std::string::npos && end > i + 2) {
                std::size_t off = res.text_plain.size();
                std::string inner = input.substr(i + 2, end - (i + 2));
                res.text_plain += inner;
                res.entities.push_back(TextEntity{EntityKind::Italic, off, inner.size(), {}});
                i = end + 2;
                continue;
            }
        }
        if (input[i] == '`') {
            std::size_t end = input.find('`', i + 1);
            if (end != std::string::npos && end > i + 1) {
                std::size_t off = res.text_plain.size();
                std::string inner = input.substr(i + 1, end - (i + 1));
                res.text_plain += inner;
                res.entities.push_back(TextEntity{EntityKind::Code, off, inner.size(), {}});
                i = end + 1;
                continue;
            }
        }
        if (input[i] == '[') {
            std::size_t close_br = input.find(']', i + 1);
            if (close_br != std::string::npos && close_br + 1 < input.size() && input[close_br + 1] == '(') {
                std::size_t close_par = input.find(')', close_br + 2);
                if (close_par != std::string::npos && close_par > close_br + 2) {
                    std::string label = input.substr(i + 1, close_br - (i + 1));
                    std::string url = input.substr(close_br + 2, close_par - (close_br + 2));
                    std::size_t off = res.text_plain.size();
                    res.text_plain += label;
                    res.entities.push_back(TextEntity{EntityKind::TextUrl, off, label.size(), url});
                    i = close_par + 1;
                    continue;
                }
            }
        }
        res.text_plain.push_back(input[i]);
        ++i;
    }

    detectBareUrls(res.text_plain, res.entities);
    std::sort(res.entities.begin(), res.entities.end(), [](const TextEntity& a, const TextEntity& b) {
        if (a.offset != b.offset) return a.offset < b.offset;
        return a.length > b.length;
    });
    return res;
}

std::string EntityFormatter::toCascadesHtml(const std::string& text_plain, const std::vector<TextEntity>& entities) {
    if (entities.empty()) {
        return "<html>" + escapeHtml(text_plain) + "</html>";
    }
    std::vector<TextEntity> sorted = entities;
    std::sort(sorted.begin(), sorted.end(), [](const TextEntity& a, const TextEntity& b) {
        return a.offset < b.offset;
    });

    std::string out = "<html>";
    std::size_t cursor = 0;
    for (const auto& e : sorted) {
        if (e.offset >= text_plain.size() || e.length == 0) continue;
        std::size_t end = std::min(text_plain.size(), e.offset + e.length);
        if (e.offset < cursor) continue; // ignora sobreposicao invalida sem quebrar HTML
        if (e.offset > cursor) {
            out += escapeHtml(text_plain.substr(cursor, e.offset - cursor));
        }
        std::string chunk = escapeHtml(text_plain.substr(e.offset, end - e.offset));
        switch (e.kind) {
            case EntityKind::Bold: out += "<b>" + chunk + "</b>"; break;
            case EntityKind::Italic: out += "<i>" + chunk + "</i>"; break;
            case EntityKind::Code:
            case EntityKind::Pre: out += "<tt>" + chunk + "</tt>"; break;
            case EntityKind::Url:
            case EntityKind::TextUrl: {
                std::string href = e.url.empty() ? text_plain.substr(e.offset, end - e.offset) : e.url;
                out += "<a href=\"" + escapeHtml(href) + "\">" + chunk + "</a>";
                break;
            }
            case EntityKind::Mention:
                out += "<b>" + chunk + "</b>";
                break;
        }
        cursor = end;
    }
    if (cursor < text_plain.size()) {
        out += escapeHtml(text_plain.substr(cursor));
    }
    out += "</html>";
    return out;
}

std::string EntityFormatter::serializeEntitiesJson(const std::vector<TextEntity>& entities) {
    Json arr = Json::array();
    for (const auto& e : entities) {
        Json item = Json::object();
        item["type"] = entityKindToString(e.kind);
        item["offset"] = static_cast<std::int64_t>(e.offset);
        item["length"] = static_cast<std::int64_t>(e.length);
        if (!e.url.empty()) item["url"] = e.url;
        arr.pushBack(std::move(item));
    }
    return arr.dump();
}

std::vector<TextEntity> EntityFormatter::deserializeEntitiesJson(const std::string& json_str) {
    std::vector<TextEntity> out;
    auto parsed = Json::parse(json_str);
    if (!parsed || !parsed->isArray()) return out;
    for (const auto& item : parsed->asArray()) {
        TextEntity e;
        e.kind = entityKindFromString(item.getString("type"));
        e.offset = static_cast<std::size_t>(std::max<std::int64_t>(0, item.getInt("offset")));
        e.length = static_cast<std::size_t>(std::max<std::int64_t>(0, item.getInt("length")));
        e.url = item.getString("url");
        out.push_back(std::move(e));
    }
    return out;
}

} // namespace estagigram::core
