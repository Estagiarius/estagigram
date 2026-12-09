/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/core/Json.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace estagigram::core {
namespace {

const Json kNullJson{};
const std::string kEmptyStr{};
const Json::Array kEmptyArr{};
const Json::Object kEmptyObj{};

void appendUtf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

void escapeStringTo(std::string& out, const std::string& s) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

class Parser {
public:
    explicit Parser(const std::string& in) : in_(in) {}

    std::optional<Json> parseRoot(std::string* err) {
        skipWs();
        auto val = parseValue(0);
        if (!val) {
            if (err) *err = err_;
            return std::nullopt;
        }
        skipWs();
        if (pos_ != in_.size()) {
            if (err) *err = "trailing characters after JSON root";
            return std::nullopt;
        }
        return val;
    }

private:
    const std::string& in_;
    std::size_t pos_{0};
    std::string err_{};

    static constexpr int kMaxDepth = 256;

    void skipWs() {
        while (pos_ < in_.size()) {
            unsigned char c = static_cast<unsigned char>(in_[pos_]);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool fail(const std::string& msg) {
        if (err_.empty()) {
            err_ = msg + " at offset " + std::to_string(pos_);
        }
        return false;
    }

    std::optional<Json> parseValue(int depth) {
        if (depth > kMaxDepth) {
            fail("maximum JSON nesting depth exceeded");
            return std::nullopt;
        }
        skipWs();
        if (pos_ >= in_.size()) {
            fail("unexpected end of input");
            return std::nullopt;
        }
        char c = in_[pos_];
        if (c == '{') return parseObject(depth + 1);
        if (c == '[') return parseArray(depth + 1);
        if (c == '"') {
            std::string s;
            if (!parseString(s)) return std::nullopt;
            return Json(std::move(s));
        }
        if (c == 't') {
            if (in_.compare(pos_, 4, "true") == 0) {
                pos_ += 4;
                return Json(true);
            }
            fail("invalid literal");
            return std::nullopt;
        }
        if (c == 'f') {
            if (in_.compare(pos_, 5, "false") == 0) {
                pos_ += 5;
                return Json(false);
            }
            fail("invalid literal");
            return std::nullopt;
        }
        if (c == 'n') {
            if (in_.compare(pos_, 4, "null") == 0) {
                pos_ += 4;
                return Json(nullptr);
            }
            fail("invalid literal");
            return std::nullopt;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            return parseNumber();
        }
        fail("unexpected character");
        return std::nullopt;
    }

    bool parseHex4(std::uint32_t& out) {
        if (pos_ + 4 > in_.size()) return fail("incomplete unicode escape");
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            char ch = in_[pos_++];
            v <<= 4;
            if (ch >= '0' && ch <= '9') v |= static_cast<std::uint32_t>(ch - '0');
            else if (ch >= 'a' && ch <= 'f') v |= static_cast<std::uint32_t>(ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F') v |= static_cast<std::uint32_t>(ch - 'A' + 10);
            else return fail("invalid hex digit in unicode escape");
        }
        out = v;
        return true;
    }

    bool parseString(std::string& out) {
        if (pos_ >= in_.size() || in_[pos_] != '"') return fail("expected '\"'");
        ++pos_;
        out.clear();
        while (pos_ < in_.size()) {
            unsigned char c = static_cast<unsigned char>(in_[pos_++]);
            if (c == '"') return true;
            if (c < 0x20) return fail("unescaped control character in string");
            if (c == '\\') {
                if (pos_ >= in_.size()) return fail("unterminated escape sequence");
                char esc = in_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        std::uint32_t cp = 0;
                        if (!parseHex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            if (pos_ + 2 <= in_.size() && in_[pos_] == '\\' && in_[pos_ + 1] == 'u') {
                                pos_ += 2;
                                std::uint32_t low = 0;
                                if (!parseHex4(low)) return false;
                                if (low >= 0xDC00 && low <= 0xDFFF) {
                                    cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                                } else {
                                    return fail("invalid surrogate pair");
                                }
                            } else {
                                return fail("unpaired high surrogate");
                            }
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default:
                        return fail("invalid escape character");
                }
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
        return fail("unterminated string");
    }

    std::optional<Json> parseNumber() {
        std::size_t start = pos_;
        if (in_[pos_] == '-') ++pos_;
        if (pos_ >= in_.size() || !std::isdigit(static_cast<unsigned char>(in_[pos_]))) {
            fail("invalid number");
            return std::nullopt;
        }
        if (in_[pos_] == '0') {
            ++pos_;
        } else {
            while (pos_ < in_.size() && std::isdigit(static_cast<unsigned char>(in_[pos_]))) ++pos_;
        }
        bool is_float = false;
        if (pos_ < in_.size() && in_[pos_] == '.') {
            is_float = true;
            ++pos_;
            if (pos_ >= in_.size() || !std::isdigit(static_cast<unsigned char>(in_[pos_]))) {
                fail("invalid decimal fraction");
                return std::nullopt;
            }
            while (pos_ < in_.size() && std::isdigit(static_cast<unsigned char>(in_[pos_]))) ++pos_;
        }
        if (pos_ < in_.size() && (in_[pos_] == 'e' || in_[pos_] == 'E')) {
            is_float = true;
            ++pos_;
            if (pos_ < in_.size() && (in_[pos_] == '+' || in_[pos_] == '-')) ++pos_;
            if (pos_ >= in_.size() || !std::isdigit(static_cast<unsigned char>(in_[pos_]))) {
                fail("invalid exponent");
                return std::nullopt;
            }
            while (pos_ < in_.size() && std::isdigit(static_cast<unsigned char>(in_[pos_]))) ++pos_;
        }
        std::string num_str = in_.substr(start, pos_ - start);
        if (!is_float) {
            char* endp = nullptr;
            long long val = std::strtoll(num_str.c_str(), &endp, 10);
            if (endp == num_str.c_str() + num_str.size()) {
                return Json(static_cast<std::int64_t>(val));
            }
        }
        char* endp = nullptr;
        double dval = std::strtod(num_str.c_str(), &endp);
        if (endp != num_str.c_str() + num_str.size()) {
            fail("number parse overflow");
            return std::nullopt;
        }
        return Json(dval);
    }

    std::optional<Json> parseArray(int depth) {
        ++pos_; // '['
        Json::Array arr;
        skipWs();
        if (pos_ < in_.size() && in_[pos_] == ']') {
            ++pos_;
            return Json(std::move(arr));
        }
        while (true) {
            auto v = parseValue(depth);
            if (!v) return std::nullopt;
            arr.push_back(std::move(*v));
            skipWs();
            if (pos_ >= in_.size()) {
                fail("unterminated array");
                return std::nullopt;
            }
            if (in_[pos_] == ']') {
                ++pos_;
                return Json(std::move(arr));
            }
            if (in_[pos_] != ',') {
                fail("expected ',' or ']' in array");
                return std::nullopt;
            }
            ++pos_;
        }
    }

    std::optional<Json> parseObject(int depth) {
        ++pos_; // '{'
        Json::Object obj;
        skipWs();
        if (pos_ < in_.size() && in_[pos_] == '}') {
            ++pos_;
            return Json(std::move(obj));
        }
        while (true) {
            skipWs();
            std::string key;
            if (!parseString(key)) return std::nullopt;
            skipWs();
            if (pos_ >= in_.size() || in_[pos_] != ':') {
                fail("expected ':' after key");
                return std::nullopt;
            }
            ++pos_;
            auto v = parseValue(depth);
            if (!v) return std::nullopt;
            obj[std::move(key)] = std::move(*v);
            skipWs();
            if (pos_ >= in_.size()) {
                fail("unterminated object");
                return std::nullopt;
            }
            if (in_[pos_] == '}') {
                ++pos_;
                return Json(std::move(obj));
            }
            if (in_[pos_] != ',') {
                fail("expected ',' or '}' in object");
                return std::nullopt;
            }
            ++pos_;
        }
    }
};

} // namespace

std::optional<Json> Json::parse(const std::string& input, std::string* error) {
    Parser p(input);
    return p.parseRoot(error);
}

std::string Json::dump(int indent) const {
    std::string out;
    dumpTo(out, indent, 0);
    return out;
}

void Json::dumpTo(std::string& out, int indent, int depth) const {
    switch (type_) {
        case Type::Null:
            out += "null";
            break;
        case Type::Bool:
            out += (bool_val_ ? "true" : "false");
            break;
        case Type::Int:
            out += std::to_string(int_val_);
            break;
        case Type::Double: {
            std::ostringstream oss;
            oss << double_val_;
            out += oss.str();
            break;
        }
        case Type::String:
            escapeStringTo(out, str_val_);
            break;
        case Type::Array: {
            if (arr_val_.empty()) {
                out += "[]";
                break;
            }
            out.push_back('[');
            for (std::size_t i = 0; i < arr_val_.size(); ++i) {
                if (i > 0) out.push_back(',');
                if (indent >= 0) {
                    out.push_back('\n');
                    out.append(static_cast<std::size_t>((depth + 1) * indent), ' ');
                }
                arr_val_[i].dumpTo(out, indent, depth + 1);
            }
            if (indent >= 0) {
                out.push_back('\n');
                out.append(static_cast<std::size_t>(depth * indent), ' ');
            }
            out.push_back(']');
            break;
        }
        case Type::Object: {
            if (obj_val_.empty()) {
                out += "{}";
                break;
            }
            out.push_back('{');
            bool first = true;
            for (const auto& kv : obj_val_) {
                if (!first) out.push_back(',');
                first = false;
                if (indent >= 0) {
                    out.push_back('\n');
                    out.append(static_cast<std::size_t>((depth + 1) * indent), ' ');
                }
                escapeStringTo(out, kv.first);
                out.push_back(':');
                if (indent >= 0) out.push_back(' ');
                kv.second.dumpTo(out, indent, depth + 1);
            }
            if (indent >= 0) {
                out.push_back('\n');
                out.append(static_cast<std::size_t>(depth * indent), ' ');
            }
            out.push_back('}');
            break;
        }
    }
}

bool Json::asBool(bool def) const {
    if (type_ == Type::Bool) return bool_val_;
    if (type_ == Type::Int) return int_val_ != 0;
    return def;
}

std::int64_t Json::asInt(std::int64_t def) const {
    if (type_ == Type::Int) return int_val_;
    if (type_ == Type::Double) return static_cast<std::int64_t>(double_val_);
    if (type_ == Type::Bool) return bool_val_ ? 1 : 0;
    return def;
}

double Json::asDouble(double def) const {
    if (type_ == Type::Double) return double_val_;
    if (type_ == Type::Int) return static_cast<double>(int_val_);
    return def;
}

const std::string& Json::asString() const {
    return type_ == Type::String ? str_val_ : kEmptyStr;
}

std::string Json::asStringOr(const std::string& def) const {
    return type_ == Type::String ? str_val_ : def;
}

const Json::Array& Json::asArray() const {
    return type_ == Type::Array ? arr_val_ : kEmptyArr;
}

Json::Array& Json::asArrayMut() {
    if (type_ != Type::Array) {
        type_ = Type::Array;
        arr_val_.clear();
    }
    return arr_val_;
}

const Json::Object& Json::asObject() const {
    return type_ == Type::Object ? obj_val_ : kEmptyObj;
}

Json::Object& Json::asObjectMut() {
    if (type_ != Type::Object) {
        type_ = Type::Object;
        obj_val_.clear();
    }
    return obj_val_;
}

bool Json::contains(const std::string& key) const {
    if (type_ != Type::Object) return false;
    return obj_val_.find(key) != obj_val_.end();
}

const Json& Json::get(const std::string& key) const {
    if (type_ != Type::Object) return kNullJson;
    auto it = obj_val_.find(key);
    return it != obj_val_.end() ? it->second : kNullJson;
}

std::string Json::getString(const std::string& key, const std::string& def) const {
    const auto& v = get(key);
    return v.isString() ? v.asString() : def;
}

std::int64_t Json::getInt(const std::string& key, std::int64_t def) const {
    const auto& v = get(key);
    return v.isNumber() || v.isBool() ? v.asInt(def) : def;
}

bool Json::getBool(const std::string& key, bool def) const {
    const auto& v = get(key);
    return v.isBool() || v.isInt() ? v.asBool(def) : def;
}

double Json::getDouble(const std::string& key, double def) const {
    const auto& v = get(key);
    return v.isNumber() ? v.asDouble(def) : def;
}

Json& Json::operator[](const std::string& key) {
    if (type_ != Type::Object) {
        type_ = Type::Object;
        obj_val_.clear();
    }
    return obj_val_[key];
}

void Json::pushBack(Json item) {
    if (type_ != Type::Array) {
        type_ = Type::Array;
        arr_val_.clear();
    }
    arr_val_.push_back(std::move(item));
}

} // namespace estagigram::core
