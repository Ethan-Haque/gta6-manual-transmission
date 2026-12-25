#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Where one drivetrain value lives, written in mt.ini as:
//   e+0x7A0:u8     entity object + offset
//   c18+0x40:f32   ECS component of type 18 + offset
// An empty string means "not discovered yet".
enum class ValueType : std::uint8_t { U8, I8, U16, I16, U32, I32, F32 };

struct FieldSpec {
    bool entity{true};            // false: component
    std::uint32_t component{};    // component type when !entity
    std::uint32_t offset{};
    ValueType type{ValueType::F32};

    bool operator==(const FieldSpec&) const = default;
};

std::optional<FieldSpec> parse_field_spec(std::string_view text);
std::string format_field_spec(const FieldSpec& spec);
std::size_t value_size(ValueType type);
const char* value_type_name(ValueType type);
std::optional<ValueType> parse_value_type(std::string_view text);

// Raw bytes <-> double, so callers handle every type the same way.
double decode_value(ValueType type, const void* bytes);
void encode_value(ValueType type, double value, void* bytes);
