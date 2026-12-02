#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace economy::strict_json {

[[noreturn]] inline void invalid() { throw std::invalid_argument("invalid schema JSON"); }

struct Value {
    using List = std::vector<Value>;
    using Object = std::map<std::string, Value>;
    std::variant<std::nullptr_t, bool, std::string, List, Object> value;

    template<class T> const T& as() const {
        if (const auto field = std::get_if<T>(&value)) return *field;
        invalid();
    }

    const Value& get(const std::string& key) const {
        const auto& object = as<Object>();
        const auto field = object.find(key);
        if (field == object.end()) throw std::invalid_argument("missing JSON field: " + key);
        return field->second;
    }

    const std::string& text() const { return as<std::string>(); }
    bool isNull() const noexcept { return std::holds_alternative<std::nullptr_t>(value); }
};

inline void appendUtf8(std::string& output, std::uint32_t cp) {
    if (cp <= 0x7f) {
        output.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7ff) {
        output.push_back(static_cast<char>(0xc0 | (cp >> 6)));
        output.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else if (cp <= 0xffff) {
        output.push_back(static_cast<char>(0xe0 | (cp >> 12)));
        output.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else {
        output.push_back(static_cast<char>(0xf0 | (cp >> 18)));
        output.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    }
}

class Parser {
public:
    explicit Parser(std::string_view input) : input_(input) {}

    Value document() {
        auto value = node(0);
        space();
        if (index_ != input_.size()) invalid();
        return value;
    }

private:
    std::string_view input_;
    std::size_t index_ = 0;

    bool take(char c) {
        if (index_ < input_.size() && input_[index_] == c) {
            ++index_;
            return true;
        }
        return false;
    }

    void expect(char c) { if (!take(c)) invalid(); }

    void space() {
        while (index_ < input_.size()) {
            const char c = input_[index_];
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
            ++index_;
        }
    }

    Value node(unsigned depth) {
        if (depth >= 64) invalid();
        space();
        if (index_ == input_.size()) invalid();
        if (input_[index_] == '"') return Value{string()};
        if (take('{')) {
            Value::Object object;
            space();
            if (take('}')) return Value{std::move(object)};
            for (;;) {
                space();
                auto key = string();
                space();
                expect(':');
                auto value = node(depth + 1);
                if (!object.emplace(std::move(key), std::move(value)).second) invalid();
                space();
                if (take('}')) return Value{std::move(object)};
                expect(',');
            }
        }
        if (take('[')) {
            Value::List list;
            space();
            if (take(']')) return Value{std::move(list)};
            for (;;) {
                list.push_back(node(depth + 1));
                space();
                if (take(']')) return Value{std::move(list)};
                expect(',');
            }
        }
        const auto remaining = input_.substr(index_);
        if (remaining.substr(0, 4) == "null") { index_ += 4; return Value{nullptr}; }
        if (remaining.substr(0, 4) == "true") { index_ += 4; return Value{true}; }
        if (remaining.substr(0, 5) == "false") { index_ += 5; return Value{false}; }
        // These contracts use canonical decimal strings for integers.
        invalid();
    }

    std::uint32_t hex4() {
        std::uint32_t value = 0;
        for (unsigned int i = 0; i < 4; ++i) {
            if (index_ == input_.size()) invalid();
            const char c = input_[index_++];
            value <<= 4;
            if (c >= '0' && c <= '9') value |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') value |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') value |= static_cast<std::uint32_t>(c - 'A' + 10);
            else invalid();
        }
        return value;
    }

    std::string string() {
        expect('"');
        std::string value;
        while (index_ < input_.size()) {
            const auto byte = static_cast<unsigned char>(input_[index_++]);
            if (byte == '"') return value;
            if (byte == '\\') {
                if (index_ == input_.size()) invalid();
                const char esc = input_[index_++];
                switch (esc) {
                    case '"': value.push_back('"'); break;
                    case '\\': value.push_back('\\'); break;
                    case '/': value.push_back('/'); break;
                    case 'b': value.push_back('\b'); break;
                    case 'f': value.push_back('\f'); break;
                    case 'n': value.push_back('\n'); break;
                    case 'r': value.push_back('\r'); break;
                    case 't': value.push_back('\t'); break;
                    case 'u': {
                        auto cp = hex4();
                        if (cp >= 0xd800 && cp <= 0xdbff) {
                            expect('\\');
                            expect('u');
                            const auto low = hex4();
                            if (low < 0xdc00 || low > 0xdfff) invalid();
                            cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
                        } else if (cp >= 0xdc00 && cp <= 0xdfff) invalid();
                        appendUtf8(value, cp);
                        break;
                    }
                    default: invalid();
                }
            } else if (byte < 0x20) {
                invalid();
            } else if (byte < 0x80) {
                value.push_back(static_cast<char>(byte));
            } else {
                // Verify unescaped UTF-8, including shortest form and scalar range.
                unsigned int count = 0;
                std::uint32_t cp = 0;
                std::uint32_t minimum = 0;
                if (byte >= 0xc2 && byte <= 0xdf) { count = 1; cp = byte & 0x1f; minimum = 0x80; }
                else if (byte >= 0xe0 && byte <= 0xef) { count = 2; cp = byte & 0x0f; minimum = 0x800; }
                else if (byte >= 0xf0 && byte <= 0xf4) { count = 3; cp = byte & 0x07; minimum = 0x10000; }
                else invalid();
                if (index_ + count > input_.size()) invalid();
                for (unsigned int i = 0; i < count; ++i) {
                    const auto tail = static_cast<unsigned char>(input_[index_++]);
                    if ((tail & 0xc0) != 0x80) invalid();
                    cp = (cp << 6) | (tail & 0x3f);
                }
                if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) invalid();
                appendUtf8(value, cp);
            }
        }
        invalid();
    }
};

inline Value parse(std::string_view input, std::size_t max_bytes) {
    if (input.size() > max_bytes) throw std::invalid_argument("JSON document exceeds size bound");
    return Parser(input).document();
}

} // namespace economy::strict_json
