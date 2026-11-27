# Engineering Principles
- **Minimal & Focused**: Start with the smallest working change that solves the problem. Add complexity only when proven necessary.
- **Direct & Audit-friendly**: Prefer straightforward control flow and clear types over speculative abstractions or generic frameworks.
- **DRY & Standard-first**: Reuse established std/library facilities. Keep logic deduplicated and functional naming in clear `verbObject` form.
- **Clean Separation**: Pure decision logic in testable units; keep Qt, IPC, I/O, and worker calls in thin adapters.
- **Zero Dead Code**: Delete replaced code and unused includes/variables in the same commit. Add comments for clarity.

# C++ Coding Style

- Prefer readable, idiomatic C++. Choose the implementation a maintainer can understand and verify most easily.
- Use newer language and library features when they make the code clearer or express a concrete safety or correctness requirement. Follow established patterns in the surrounding code when they work well.
- Use named intermediate values and straightforward control flow when a dense expression, ranges pipeline, or template would obscure the types, ownership, or order of operations.

# Task Engineering Lifecycle
1. **Scope**: Identify the smallest correct fix. Avoid speculative refactors.
2. **Implement**: Keep types narrow and adapters thin.
3. **Validate**: Add table-driven unit tests for new behavior. Run `ctest` across all suites.
4. **Audit for Regression**: Review `git diff` for dead code, unused headers, unintended side effects, or style violations.
5. **Format & Clean**: Format the changed C++ lines with `clang-format`, using the surrounding file's style, before finalizing.
