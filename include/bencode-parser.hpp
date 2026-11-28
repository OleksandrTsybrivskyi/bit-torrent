#ifndef BENCODE_HPP
#define BENCODE_HPP

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>


namespace bencode {

    struct Value;

    using Int = std::int64_t;
    using String = std::string;
    using List = std::vector<Value>;
    using Dict = std::map<std::string, Value>;

    struct Value {
        std::variant<Int, String, List, Dict> data;
        std::string_view raw;

        bool isInt() const noexcept;
        bool isString() const noexcept;
        bool isList() const noexcept;
        bool isDict() const noexcept;

        Int asInt() const;
        const String& asString() const;
        const List& asList() const;
        const Dict& asDict() const;
    };

    Value parse(std::string_view input);

}

#endif // BENCODE_HPP