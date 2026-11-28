#pragma once
/// @file
/// The one table of the names of the built-in simple types of XSD 1.1
/// (Part 2, section 3), in the namespace http://www.w3.org/2001/XMLSchema.
///
/// schema_set uses the table to resolve a type reference.  The validator
/// keeps a rule for each type (validation/builtin_types.cpp), and a
/// static_assert there makes sure that its names are the names of this
/// table, in the same order.  So the two parts of xb cannot know different
/// built-in types.
///
/// xs:anyType is the built-in complex type.  It is not in the table.

#include <algorithm>
#include <array>
#include <string_view>

namespace xb::detail {

  inline constexpr auto builtin_simple_type_names =
      std::to_array<std::string_view>({"anySimpleType",
                                       "anyAtomicType",
                                       "string",
                                       "normalizedString",
                                       "token",
                                       "language",
                                       "Name",
                                       "NCName",
                                       "ID",
                                       "IDREF",
                                       "ENTITY",
                                       "NMTOKEN",
                                       "IDREFS",
                                       "ENTITIES",
                                       "NMTOKENS",
                                       "QName",
                                       "NOTATION",
                                       "anyURI",
                                       "boolean",
                                       "decimal",
                                       "integer",
                                       "nonPositiveInteger",
                                       "negativeInteger",
                                       "long",
                                       "int",
                                       "short",
                                       "byte",
                                       "nonNegativeInteger",
                                       "unsignedLong",
                                       "unsignedInt",
                                       "unsignedShort",
                                       "unsignedByte",
                                       "positiveInteger",
                                       "float",
                                       "double",
                                       "duration",
                                       "dayTimeDuration",
                                       "yearMonthDuration",
                                       "dateTime",
                                       "dateTimeStamp",
                                       "time",
                                       "date",
                                       "gYearMonth",
                                       "gYear",
                                       "gMonthDay",
                                       "gDay",
                                       "gMonth",
                                       "hexBinary",
                                       "base64Binary"});

  /// True when `local_name` is the local name of a built-in simple type.
  constexpr bool
  is_builtin_simple_type_name(std::string_view local_name) {
    return std::ranges::find(builtin_simple_type_names, local_name) !=
           builtin_simple_type_names.end();
  }

} // namespace xb::detail
