#include <charconv>
#include <stdexcept>

#include "../include/bencode-parser.hpp"


namespace bencode {

    namespace {

        class Parser {
            std::string_view input;
            std::size_t pos = 0;

            char peek() const {
                if (pos >= input.size()) {
                    throw std::runtime_error("Unexpected end of bencode input");
                }
                return input[pos];
            }

            Value parseInt() {
                std::size_t start = pos;
                ++pos;

                std::size_t end = input.find('e', pos);
                if (end == std::string_view::npos) {
                    throw std::runtime_error("Unterminated integer");
                }

                std::string_view num_str = input.substr(pos, end - pos);
                if (num_str.empty()) {
                    throw std::runtime_error("Empty integer");
                }
                if (num_str[0] == '0' && num_str.size() > 1) {
                    throw std::runtime_error("Invalid leading zero in integer");
                }
                if (num_str[0] == '-' && num_str.size() > 1 && num_str[1] == '0') {
                    throw std::runtime_error("Invalid negative zero or leading zero");
                }

                Int value = 0;
                auto [ptr, ec] = std::from_chars(num_str.data(), num_str.data() + num_str.size(), value);
                if (ec != std::errc{} || ptr != num_str.data() + num_str.size()) {
                    throw std::runtime_error("Invalid integer value");
                }

                pos = end + 1;
                return Value{value, input.substr(start, pos - start)};
            }

            Value parseString() {
                std::size_t start = pos;

                std::size_t colon = input.find(':', pos);
                if (colon == std::string_view::npos) {
                    throw std::runtime_error("Missing ':' in string length");
                }

                std::string_view len_str = input.substr(pos, colon - pos);
                if (len_str.empty() || (len_str[0] == '0' && len_str.size() > 1)) {
                    throw std::runtime_error("Invalid string length");
                }

                std::size_t len = 0;
                auto [ptr, ec] = std::from_chars(len_str.data(), len_str.data() + len_str.size(), len);
                if (ec != std::errc{} || ptr != len_str.data() + len_str.size()) {
                    throw std::runtime_error("Invalid string length value");
                }

                pos = colon + 1;
                if (len > input.size() - pos) {
                    throw std::runtime_error("String length exceeds input size");
                }

                String str(input.substr(pos, len));
                pos += len;
                return Value{std::move(str), input.substr(start, pos - start)};
            }

            Value parseList() {
                std::size_t start = pos;
                ++pos;

                List list;
                while (peek() != 'e') {
                    list.push_back(parseValue());
                }

                ++pos;
                return Value{std::move(list), input.substr(start, pos - start)};
            }

            Value parseDict() {
                std::size_t start = pos;
                ++pos;

                Dict dict;
                while (peek() != 'e') {
                    char c = peek();
                    if (c < '0' || c > '9') {
                        throw std::runtime_error("Dictionary key must be a string");
                    }
                    Value key = parseString();
                    Value val = parseValue();
                    dict.emplace(std::move(std::get<String>(key.data)), std::move(val));
                }

                ++pos;
                return Value{std::move(dict), input.substr(start, pos - start)};
            }

        public:
            explicit Parser(std::string_view data) : input(data) {}

            Value parseValue() {
                char c = peek();
                if (c == 'i') return parseInt();
                if (c == 'l') return parseList();
                if (c == 'd') return parseDict();
                if (c >= '0' && c <= '9') return parseString();
                throw std::runtime_error("Unexpected character in bencode input");
            }

            bool atEnd() const {
                return pos == input.size();
            }
        };

    }

    bool Value::isInt() const noexcept { return std::holds_alternative<Int>(data); }
    bool Value::isString() const noexcept { return std::holds_alternative<String>(data); }
    bool Value::isList() const noexcept { return std::holds_alternative<List>(data); }
    bool Value::isDict() const noexcept { return std::holds_alternative<Dict>(data); }

    Int Value::asInt() const { return std::get<Int>(data); }
    const String& Value::asString() const { return std::get<String>(data); }
    const List& Value::asList() const { return std::get<List>(data); }
    const Dict& Value::asDict() const { return std::get<Dict>(data); }

    Value parse(std::string_view input) {
        Parser parser(input);
        Value result = parser.parseValue();
        if (!parser.atEnd()) {
            throw std::runtime_error("Trailing data after bencode value");
        }
        return result;
    }

}