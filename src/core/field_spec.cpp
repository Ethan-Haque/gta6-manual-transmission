#include "core/field_spec.hpp"

#include "core/ini.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <type_traits>

namespace {
template<typename T>
T read_as(const void* bytes) {
    T value{};
    std::memcpy(&value, bytes, sizeof(T));
    return value;
}
template<typename T>
void write_as(void* bytes, double value) {
    T typed{};
    if constexpr (std::is_floating_point_v<T>) {
        typed = static_cast<T>(value);
    } else {
        typed = static_cast<T>(std::llround(value));
    }
    std::memcpy(bytes, &typed, sizeof(T));
}
} // namespace

std::size_t value_size(ValueType type) {
    switch (type) {
    case ValueType::U8: case ValueType::I8: return 1;
    case ValueType::U16: case ValueType::I16: return 2;
    default: return 4;
    }
}

const char* value_type_name(ValueType type) {
    switch (type) {
    case ValueType::U8: return "u8";
    case ValueType::I8: return "i8";
    case ValueType::U16: return "u16";
    case ValueType::I16: return "i16";
    case ValueType::U32: return "u32";
    case ValueType::I32: return "i32";
    case ValueType::F32: return "f32";
    }
    return "?";
}

std::optional<ValueType> parse_value_type(std::string_view text) {
    const auto t = ini::lower(ini::trim(text));
    if (t == "u8") return ValueType::U8;
    if (t == "i8") return ValueType::I8;
    if (t == "u16") return ValueType::U16;
    if (t == "i16") return ValueType::I16;
    if (t == "u32") return ValueType::U32;
    if (t == "i32") return ValueType::I32;
    if (t == "f32" || t == "float") return ValueType::F32;
    return std::nullopt;
}

std::optional<FieldSpec> parse_field_spec(std::string_view text) {
    text = ini::trim(text);
    if (text.empty()) return std::nullopt;
    FieldSpec spec;
    const auto plus = text.find('+');
    const auto colon = text.find(':');
    if (plus == std::string_view::npos || colon == std::string_view::npos || colon < plus) return std::nullopt;

    const auto source = ini::lower(ini::trim(text.substr(0, plus)));
    if (source == "e") {
        spec.entity = true;
    } else if (source.size() > 1 && source[0] == 'c') {
        const auto type = ini::parse_integer(std::string_view(source).substr(1));
        if (!type || *type < 0 || *type > 255) return std::nullopt;
        spec.entity = false;
        spec.component = static_cast<std::uint32_t>(*type);
    } else {
        return std::nullopt;
    }

    const auto offset = ini::parse_integer(text.substr(plus + 1, colon - plus - 1));
    if (!offset || *offset < 0 || *offset > 0x100000) return std::nullopt;
    spec.offset = static_cast<std::uint32_t>(*offset);

    const auto type = parse_value_type(text.substr(colon + 1));
    if (!type) return std::nullopt;
    spec.type = *type;
    return spec;
}

std::string format_field_spec(const FieldSpec& spec) {
    char text[48];
    if (spec.entity) {
        std::snprintf(text, sizeof(text), "e+0x%X:%s", spec.offset, value_type_name(spec.type));
    } else {
        std::snprintf(text, sizeof(text), "c%u+0x%X:%s", spec.component, spec.offset,
            value_type_name(spec.type));
    }
    return text;
}

double decode_value(ValueType type, const void* bytes) {
    switch (type) {
    case ValueType::U8: return read_as<std::uint8_t>(bytes);
    case ValueType::I8: return read_as<std::int8_t>(bytes);
    case ValueType::U16: return read_as<std::uint16_t>(bytes);
    case ValueType::I16: return read_as<std::int16_t>(bytes);
    case ValueType::U32: return read_as<std::uint32_t>(bytes);
    case ValueType::I32: return read_as<std::int32_t>(bytes);
    case ValueType::F32: return read_as<float>(bytes);
    }
    return 0.0;
}

void encode_value(ValueType type, double value, void* bytes) {
    switch (type) {
    case ValueType::U8: write_as<std::uint8_t>(bytes, value); break;
    case ValueType::I8: write_as<std::int8_t>(bytes, value); break;
    case ValueType::U16: write_as<std::uint16_t>(bytes, value); break;
    case ValueType::I16: write_as<std::int16_t>(bytes, value); break;
    case ValueType::U32: write_as<std::uint32_t>(bytes, value); break;
    case ValueType::I32: write_as<std::int32_t>(bytes, value); break;
    case ValueType::F32: write_as<float>(bytes, value); break;
    }
}
