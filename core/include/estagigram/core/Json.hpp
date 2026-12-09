/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace estagigram::core {

class Json {
public:
    enum class Type {
        Null,
        Bool,
        Int,
        Double,
        String,
        Array,
        Object
    };

    using Array = std::vector<Json>;
    using Object = std::map<std::string, Json>;

    Json() = default;
    Json(std::nullptr_t) : type_(Type::Null) {}
    Json(bool v) : type_(Type::Bool), bool_val_(v) {}
    Json(int v) : type_(Type::Int), int_val_(v) {}
    Json(std::int64_t v) : type_(Type::Int), int_val_(v) {}
    Json(double v) : type_(Type::Double), double_val_(v) {}
    Json(const char* v) : type_(Type::String), str_val_(v ? v : "") {}
    Json(std::string v) : type_(Type::String), str_val_(std::move(v)) {}
    Json(Array v) : type_(Type::Array), arr_val_(std::move(v)) {}
    Json(Object v) : type_(Type::Object), obj_val_(std::move(v)) {}

    static Json array() { return Json(Array{}); }
    static Json object() { return Json(Object{}); }

    static std::optional<Json> parse(const std::string& input, std::string* error = nullptr);
    std::string dump(int indent = -1) const;

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isInt() const { return type_ == Type::Int; }
    bool isNumber() const { return type_ == Type::Int || type_ == Type::Double; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool asBool(bool def = false) const;
    std::int64_t asInt(std::int64_t def = 0) const;
    double asDouble(double def = 0.0) const;
    const std::string& asString() const;
    std::string asStringOr(const std::string& def) const;
    const Array& asArray() const;
    Array& asArrayMut();
    const Object& asObject() const;
    Object& asObjectMut();

    bool contains(const std::string& key) const;
    const Json& get(const std::string& key) const;
    std::string getString(const std::string& key, const std::string& def = "") const;
    std::int64_t getInt(const std::string& key, std::int64_t def = 0) const;
    bool getBool(const std::string& key, bool def = false) const;
    double getDouble(const std::string& key, double def = 0.0) const;

    Json& operator[](const std::string& key);
    void pushBack(Json item);

private:
    Type type_{Type::Null};
    bool bool_val_{false};
    std::int64_t int_val_{0};
    double double_val_{0.0};
    std::string str_val_{};
    Array arr_val_{};
    Object obj_val_{};

    void dumpTo(std::string& out, int indent, int depth) const;
};

} // namespace estagigram::core
