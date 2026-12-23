# Validation Levels

Generated read-only and mutable views take an optional
`xb::wire::validation_level` template argument. The default is `full`.
The CLI option `--validation-level` sets the default for generated views,
nested views and dispatch. An explicit template argument overrides it.

## Checking an existing buffer

For a fixed layout, `structural` and `full` check the buffer size before
reading fields. A `full` view also checks constrained fields immediately,
even fields the application never reads. Its setters check proposed values
before writing any bytes. Ordinary getters do no further facet checks.

For a typed repeat, a structural view checks that the header and all
counted items fit, or that a repeat filling the remaining bytes ends on
an item boundary. A full view also validates the nested items before it
exposes the parent. Changing a count checks the proposed extent and, at
full validation, the items it would expose. A failed edit leaves the
buffer unchanged.

The generator follows each restriction back to its base. For byte-aligned
fields in a fixed layout, full views enforce these constraints.

| Field | Supported restrictions |
|---|---|
| Fixed-width integer with matching signedness | Inclusive and exclusive bounds, enumeration and total digits |
| ASCII string | Length, minimum and maximum length, and enumeration |
| Raw bytes mapped to hexBinary or base64Binary | Length, minimum and maximum length |

String checks use the value after removing the configured wire padding.
A checked setter rejects text that would be truncated or lose a trailing
padding character. Checked raw setters require one complete field.
Unsupported restrictions such as a pattern produce a generation error
identifying the field and facet.

The `structural` and `discriminant` levels skip facet checks.
`discriminant` also skips the size check. Use it only when the caller has
already checked the buffer length. Dispatch selects a message from its
discriminant. Direct view construction assumes the caller selected the
correct message type.

## Building a message

A zero-filled buffer can violate a required minimum. Start a fixed-layout
message with a structural view and finalize it after setting the fields.

```cpp
std::array<std::byte, Reading_mutable_view<>::wire_size> storage{};
auto draft = Reading_mutable_view<>::begin_message(storage);
draft.set_qty(2);
auto checked = draft.finalize();
```

Finalization constructs a full mutable view over the same bytes. It throws
`std::runtime_error` if a field is invalid. The draft remains available for
correction. After success, use only the checked view to edit the message.

## Trusted buffers and aliases

`Reading_view<>::from_trusted(bytes)` bypasses all checks. The caller must
establish the correct message type, sufficient length and all field
constraints beforehand. Every view borrows its buffer. Keep the storage
alive and stable while a view is in use. If another owner, a draft, or a
lower-level view changes the bytes, construct a fresh full view before
relying on validity again.

## Choosing a Level

| Scenario | Recommended Level |
|----------|-------------------|
| Parsing untrusted network data | `full` |
| After message dispatch (type already verified) | `structural` |
| Known-good buffer on hot path | `discriminant` |
| Unit tests | `full` |
| Benchmarking | `discriminant` |

## CMake Configuration

Set the default validation level for all generated types:

```cmake
xb_add_library(
  TARGET my_types
  ENCODING protocol.bes.xml
  BINARY_ONLY
  VALIDATION_LEVEL structural)
```

Individual view instantiations can still override:

```cpp
// Override the default for this specific use
SensorReading_view<xb::wire::validation_level::full> safe_view(untrusted_buffer);
```

## CLI Configuration

```sh
xb generate --encoding protocol.bes.xml --validation-level structural --binary-only
```

## Example: Dispatch with Validation

A common pattern is `full` validation at the dispatch point, then
`discriminant` for the specific message type:

```cpp
void handle_message(std::span<const std::byte> buf) {
    if (buf.empty()) return;

    auto msg_type = static_cast<uint8_t>(buf[0]);

    switch (msg_type) {
    case 0x41: {
        // full validation at the boundary
        SensorReading_view<xb::wire::validation_level::full> view(buf);
        process_reading(view);
        break;
    }
    case 0x58: {
        ResetDevice_view<xb::wire::validation_level::full> view(buf);
        process_reset(view);
        break;
    }
    }
}
```
