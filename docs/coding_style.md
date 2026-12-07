# VMX Serial Observer — C11 & C++20 Coding Style Guide

This document defines the canonical formatting, linting, naming, and file layout rules enforced across the repository via `.clang-format`, `.clang-tidy`, and `.editorconfig`.

## 1. Formatting (`.clang-format` & `.editorconfig`)

- **Indentation:** 4 spaces (no tabs), LF line endings, trailing newline.
- **Line Width:** 80 columns (`ColumnLimit: 80`).
- **Braces:** Allman (`{` on its own line) everywhere; no single-line `if`/`for`/`while`/function bodies. Short `switch` cases (`case X: return "X";`) may stay on one line.
- **Pointers & References:** Right-aligned (`int *pValue`, `const std::string &name`).
- **Alignment:** Align consecutive `=` / compound assignments (`+=`, `-=`), consecutive declarations, bitfields, and macros within reason.
- **Function Definitions (`.c` / `.cpp` / `.mm`):** Return type on its own line, function name on its own line, opening `(` on its own line, one column-aligned parameter per line, closing `)` on its own line, and constructor initializer list `:` starting at column 0 (`BreakAfterReturnType: TopLevelDefinitions`, `BreakFunctionDefinitionParameters: true`, `ConstructorInitializerIndentWidth: 0`, plus `tools/format/format_code.py` for the `funcName\n(` line break).
- **Includes:** Sorted alphabetically within each labeled section (`IncludeBlocks: Preserve`).

## 2. Naming Conventions

### C11 (`wire_protocol`, `client_hal`, `client_os`, `client_core`, `client_drivers`, `client`)
- **Variables, parameters, struct/union fields, tags:** `camelCase`
- **Typedefs:** `camelCase` with `_t` suffix (e.g., `vsoLedDev_t`, `vsoHalGpioConfig_t`)
- **Public functions & public `static inline` header helpers:** `camelCase` (e.g., `vsoLedInit`, `vsoHalGpioRead`)
- **Internal file-scope `static` functions:** `s_camelCase` (e.g., `s_sampleDetents`, `s_pollButton`)
- **Macros & enum constants:** `UPPER_SNAKE_CASE`

### C++20 (`server_transport`, `server`, `server_test_client`, `client_front_panel_sim`, `tests`)
- **Classes, structs, enums, enum constants, type aliases, template params:** `PascalCase`
- **Functions, methods, local variables, parameters:** `camelCase`
- **Class members:** `m_` prefix (e.g., `m_pLink`, `m_bIsFirst`, `m_cbMutex`)
- **Constants (`constexpr`, `static const`, global `const`):** `kPascalCase`

### Light Hungarian Notation (C11 & C++20)
- **Booleans & boolean arrays:** `b` prefix (`bActiveLow`, `bStarted[2]`, `m_bIsFirst`)
- **Raw pointers & C++ smart pointers (`std::shared_ptr`, `std::unique_ptr`, `std::weak_ptr`):** `p` prefix (`pDev`, `pCfg`, `m_pLink`, `pPeer`)
- **Double pointers:** `pp` prefix (`ppOut`)
- **Unsigned integer literals:** Uppercase `U` suffix (`0U`, `0xFFU`).

## 3. File Section Ordering

Order file sections consistently with single-line 80-column section banners (`/* ==== Section Title ===...=== */`, omitting empty sections):

1. **Includes** — strictly in order:
   1. `Application Includes` (module's own header / internal headers)
   2. `Library Includes` (project `vso/*` and third-party library headers)
   3. `System Includes` (OS / POSIX / Win32 / hardware headers)
   4. `Standard Library Includes` (C / C++ standard headers)
2. **Defines**
3. **Macros**
4. **Types / Internal Types**
5. **Forward Declarations** (especially all `static` functions in `.c` / `.cpp` files)
6. **Public Function Implementations**
7. **Private Function Implementations** (C++ `.cpp` files)
8. **Static Function Implementations**

## 4. Local Commands

Use `python3 vso.py --run format` / `python3 tools/format/format_code.py` as the canonical formatter (running stock editor `clang-format` on save would collapse `funcName\n(` back onto one line, so either configure your editor's format command to pipe through `python3 tools/format/format_code.py --stdin --assume-filename <file>` or disable stock `clang-format` on save).

```console
python3 vso.py --run format-check   # Check formatting compliance (dry-run)
python3 vso.py --run format         # Auto-format all C/C++ files in-place
python3 vso.py --run lint           # Run clang-tidy on C++20 & portable C11 libs
```
