# VMX Deck — C11 & C++20 Coding Style Guide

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
- **Typedefs:** `camelCase` with `_t` suffix (e.g., `vmxDeckLedDev_t`, `vmxDeckHalGpioConfig_t`)
- **Public functions & public `static inline` header helpers:** `camelCase` (e.g., `vmxDeckLedInit`, `vmxDeckHalGpioRead`)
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
   2. `Library Includes` (project `vmxdeck/*` and third-party library headers)
   3. `System Includes` (OS / POSIX / Win32 / hardware headers)
   4. `Standard Library Includes` (C / C++ standard headers)
2. **Defines**
3. **Macros**
4. **Types / Internal Types**
5. **Forward Declarations** (especially all `static` functions in `.c` / `.cpp` files)
6. **Public Function Implementations**
7. **Private Function Implementations** (C++ `.cpp` files)
8. **Static Function Implementations**

## 4. Host C++ File Organization & Platform Selection

These rules apply to the C++20 host libraries and executables under `src/` and `tests/` (`server_transport`, `server`, `server_test_client`, `client_front_panel_sim`, and the rest). They keep units reviewable and unit-testable on their own, and keep incremental rebuilds cheap.

The desktop front ends in `apps/` (Swift, C#, and the Windows app's C++/CLI bridge) are outside this guide's tooling and follow their own languages' conventions; see [Repository Layout: `src/` and `apps/`](https://github.com/kohsh/vmx-deck/blob/main/docs/build_architecture.md#repository-layout-src-and-apps) for what goes where.

1. **One primary class per `.h` / `.cpp` pair**, named after the class (`ServerOptions.h` / `ServerOptions.cpp`). Don't define a non-trivial class or struct privately inside a `.cpp` just because only that file uses it. Give it its own pair, even if it's private to the library.
   - **Exception — pImpl:** a `struct Foo::Impl` whose purpose is to hide heavy third-party or platform headers (asio, IOKit, Win32) from `Foo.h` stays in `Foo.cpp`. Keeping it there is exactly what keeps the public header cheap to include.
   - **Exception — trivial aggregates:** a small local struct (2–3 fields, no behaviour) used by a single function may stay in the `.cpp`.
2. **`main.cpp` is thin.** It parses options, constructs objects, runs them and maps the result to an exit code. Option parsing, signal / console-control handling, logging setup and object factories each get their own unit.
3. **Minimize includes.** A header includes only what its own declarations need. Prefer forward declarations in headers. Keep heavy includes (asio, FTXUI, CLI11, platform SDKs) in `.cpp` files, and use pImpl when a public header would otherwise pull them in. Each third-party library should be included by as few translation units as possible (e.g. CLI11 only in the options unit).
4. **No platform `#if`s in shared sources.** Put platform-specific code behind a small interface or free-function header (e.g. `SerialEnumerator.h`) with one implementation file per platform, named with a platform suffix:
   - `_windows.cpp`, `_macos.cpp`, `_linux.cpp`, or `_posix.cpp` for code shared by macOS and Linux.

   CMake picks the file (`if(WIN32)` / `elseif(APPLE)` / `elseif(UNIX)`), and platform system headers and link libraries (`ws2_32`, `setupapi`, IOKit) are only used by those files. Tiny unavoidable cases inside a platform file (e.g. `WIN32_LEAN_AND_MEAN` before `<windows.h>`) are fine.
5. **Public vs private headers.**
   - Public headers live in `include/vmxdeck/<lib>/` and are what other targets (and tests) include as `<vmxdeck/<lib>/Foo.h>`.
   - Private headers live next to their `.cpp` in the library's source directory and are included with quotes (`"SerialEnumerator.h"`). They are never added to a `PUBLIC` include path.
   - Tests include public headers. If a private unit needs direct unit tests, prefer making it part of the library's public interface. If that would leak heavy dependencies, `tests/CMakeLists.txt` may add the library's source directory as an explicit, commented `PRIVATE` include path.

## 5. Local Commands

Use `python3 vmxdeck.py --run format` / `python3 tools/format/format_code.py` as the canonical formatter (running stock editor `clang-format` on save would collapse `funcName\n(` back onto one line, so either configure your editor's format command to pipe through `python3 tools/format/format_code.py --stdin --assume-filename <file>` or disable stock `clang-format` on save).

```console
python3 vmxdeck.py --run format-check   # Check formatting compliance (dry-run)
python3 vmxdeck.py --run format         # Auto-format all C/C++ files in-place
python3 vmxdeck.py --run lint           # Run clang-tidy on C++20 & portable C11 libs (any finding fails)
```
