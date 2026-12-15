# Repository coding guidelines

- Keep one asig object per header/source pair, including base objects. Put each concrete object in its own files; do not combine several objects in one module.
- Keep code easy for a human to read. Use a blank line between logical groups of functions, and at least one blank line between function definitions.
- Use `snake_case` for all asig structure and union member names, including internal and reference-test structures.
- Name the pointer to the concrete DSP object being operated on `self` consistently across its function declarations and definitions, for example `asig_sine *self` and `asig_chorus *self`. Use descriptive names for other arguments, such as `source`, `input`, and `server`.
- Name opaque stream callback owner pointers `object`, including the stored stream field and processing/duration/lifetime callback arguments. Keep `context` for allocator state and server-hook state.
- Put a complete function signature on one line when it is shorter than 120 characters, including indentation, return type, function name, and parameters.
- For longer function signatures, put each parameter on its own line. Keep the opening parenthesis with the function name and put the closing parenthesis on a separate line.
- If a function call exceeds 120 characters on one line, break it across multiple lines with one, and only one, argument per line.
- Put opening braces for all brace-delimited code on their own line (Allman style), including functions, conditionals, loops, switches, type declarations, macros, and `extern "C"` blocks. Data initializer lists are not code blocks.
- Add a blank line after a completed code block before the next statement or declaration. Keep attached `else`/`while` clauses, declaration names/semicolons, and consecutive closing braces together.
- If a function is not a one-liner and returns a value, keep a blank line before its final return statement.
- Put each enum value on its own line.
- Add a trailing `//` comment to every `#endif` identifying only the label of its matching opening condition, for example `#endif // __cplusplus` or `#endif // ASIG_H`. Do not repeat `#ifdef`, `#ifndef`, or `#if` in the comment. For `#if` blocks, use the opening expression.
- Add a concise, descriptive, single-line comment before internal structs, typedefs, macros, enums, constants, and other significant declarations. Header-guard defines are exempt from this comment rule.
- Document each public asig function in its header with user-facing Doxygen: `@brief`, every named `@param`, and `@return`/`@retval` for non-void results. Explain units, valid inputs, ownership/lifetimes, required initialization, failure behavior, and relevant side effects. Use Doxygen blocks for public types and callbacks too; keep development history and migration notes out of API comments.
- Keep a header guard's `#ifndef` and `#define` consecutive, without a redundant explanatory comment. Put a blank line before and after each include block, separating it from surrounding declarations and preprocessor blocks. Keep related `#include` lines together. Separate asig/local header includes from standard-library includes with a blank line. Preserve include order, including reference headers that depend on earlier includes.
- Never put the execution body of an `if` statement on the same line as the `if`, even for a single statement or inside a macro.
- Apply these rules to new and modified code without reformatting unrelated legacy code.
