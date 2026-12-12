# PumpSystem contributor instructions

These rules apply to project-owned C and C++ code throughout PumpSystem, including firmware, shared headers, Monitor, and any C or C++ code in supporting tools. Apply them to new and changed code. Preserve third-party and generated code as supplied and keep unrelated cleanup out of functional changes.

## C and C++ style

- Indent with two spaces. Put opening braces on the same line as the declaration or control statement. Use braces for every `if`, `else`, `for`, `while`, and `do` body.
- Name new types in `PascalCase`, functions, variables, and fields in `lowerCamelCase`, and macros, enumerators, and named compile-time constants in `UPPER_SNAKE_CASE`. Preserve names imposed by external APIs and hardware frameworks.
- Name values after their role. Include units when they matter and the type does not express them, as in `timeoutMs` or `volumeMicroliters`. Give protocol offsets, sizes, and flags meaningful names.
- Group related fields next to each other by purpose. For example, keep pump identity and configuration together, keep connection and retry state together, and keep operation queue state together. Separate distinct groups with a blank line and add a short group comment when the relationship needs explanation.
- Preserve required field order in structures with a hardware, binary, or external layout. Document the layout constraint and group fields within it where possible.

## Comments

- Write all project comments in English.
- Give every function, method, `struct`, `class`, `union`, and member field its own comment wherever it is declared or defined in a header or source file. This includes private and file-local functions and fields of nested types. A field comment may go immediately above the field or on the same line.
- Describe the function's purpose and any relevant preconditions, return values, side effects, or error behavior. When a function has both a header declaration and a source definition, put its contract in the header and describe what the definition does in the source.
- Explain what each type represents and what each field means. Record units, valid ranges, sentinel values, ownership, or synchronization requirements where they matter. A comment for a group of fields supplements the individual comments.
- Use short, specific comments. For protocol handling, hardware behavior, and state transitions, explain the reason for a decision or the assumption that makes the code correct. Update comments in the same change as the behavior they describe.

## Functions and dispatch

- Extract each non-obvious step into a focused function with a name that states what it does, such as `decodeRotationParameters`, `validatePumpCommand`, or `queueRotation`. Apply this to packet decoding, validation, state transitions, and other logic the caller should be able to read by intent.
- Use `switch` to select a behavior. In each `case`, call the relevant named function and handle its result, `return`, or `break`. Keep simple mappings and direct assignments inline when their meaning is apparent. Move parsing, nested validation, retry loops, and multi-step state changes into the handler.
- Give each helper one clear responsibility and keep its inputs and effects visible. Keep helpers local to the source file when they have no callers elsewhere.

## Protocol terminology

Use these terms consistently in identifiers, comments, documentation, and logs.

| Term | Meaning |
| --- | --- |
| **Pump command** | An 8-byte CAN payload sent by the master to one specific pump. The 8 bytes are the payload length. The CAN identifier addresses the target pump. |
| **General command** | A command intended for all pumps. If the master distributes it by sending separate pump commands, call the original request a general command and each addressed transmission a pump command. |
| **CAN frame** | The transport unit carrying a CAN identifier and payload. Use this term when discussing frame encoding, length, or validation. |
| **Pump operation** | A unit of work executed by a pump, such as rotation or waiting. A pump command can enqueue a pump operation. |
| **Reply** | A message sent in response to a request or command. Use `ACK` and `NACK` for positive and negative command acknowledgments. |

When describing an existing wire format, state its actual payload length. Treat changes to frame lengths, addressing, and payload layouts as protocol changes and keep the sender and receiver in agreement.
