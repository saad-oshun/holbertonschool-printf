<!-- Complete, unedited response from the AI reviewer (Claude, fresh session) to the prompt in AI_REVIEW.md -->

# Code Review: `_printf` (C89 / gnu89)

Files reviewed: `main.h`, `_printf.c`, `print_handlers.c`, `print_int.c`.

Overall verdict: the implementation is small, readable and correct for the common cases. It handles several tricky cases properly: `INT_MIN`, a NULL `%s` argument, `%c` with `'\0'`, and `va_list` passed by pointer. Its main weaknesses are architectural. It makes one `write(2)` call per byte. It leaves partial output behind on failure, so the return value no longer matches what was written. It treats a short write as a hard error. It does not guard against overflow of the returned `int` count. Following the request, this review gives no rewrites or patches, only analysis.

---

## 1. Code structure and readability

| # | File / function | Observation | Severity |
|---|---|---|---|
| 1.1 | All files | The split is clean: dispatcher (`_printf`), specifier router (`handle_format`, correctly `static`), and one small handler per conversion. Each function does one thing, has Betty-style doc comments, and fits easily on a screen. | (positive) |
| 1.2 | `_printf.c` / `handle_format` | The dispatch is a chain of `if` statements. With four specifiers this is fine. Adding more specifiers would turn it into a growing chain, and a table of `{char, handler}` pairs or a `switch` would scale better. This is a design note for the future, not a defect. | style |
| 1.3 | `_printf.c` / `handle_format` | In the unknown-specifier branch, `return (result + 1);` silently depends on `print_percent()` having returned exactly 1. The value of the first call is overwritten by the second, and the `+ 1` hard-codes the first call's byte count. It is correct today but fragile and not self-documenting. If `print_percent` ever printed something else, the count would be wrong. | style |
| 1.4 | `_printf.c` / `handle_format` | The local `result` is declared for the whole function but used only in the fallback path. This is minor C89 scoping (declarations must come at the top of the block), but it makes readers wonder whether the earlier branches use it. | style |
| 1.5 | `print_handlers.c`, `print_int.c` | File descriptor `1` is a magic number. `STDOUT_FILENO` from `<unistd.h>`, which is already included, says the same thing more clearly. | style |
| 1.6 | `print_int.c` / `print_int` | `char digits[sizeof(int) * 8];` sizes the buffer by the number of *bits* in an `int`, not the number of decimal digits. A 32-bit `unsigned int` needs at most 10 decimal digits, so 32 bytes is safe but over-sized. The expression also misleads the reader about why the size is correct. A comment, or a size derived from decimal digits, would show intent better. | minor |
| 1.7 | `main.h` | `<stdarg.h>` is included in the public header although no prototype in it uses `va_list`. Only `_printf.c` needs it. `<unistd.h>` is likewise needed only by the `.c` files that call `write`. Putting these in the header is common in this style of project, but it leaks implementation details to every includer. | style |
| 1.8 | `main.h` | `handle_format` is `static` and correctly kept out of the header. The other helpers (`print_char`, `print_int`, and so on) are external symbols with generic names. In a larger program they could clash with other code. This is acceptable for a project of this size. | style |

---

## 2. Logical correctness vs. standard `printf`

| # | File / function | Observation | Severity |
|---|---|---|---|
| 2.1 | `print_handlers.c` / `print_char` (via `%c`) | `va_arg(*args, int)` is correct, because `char` is promoted to `int` in variadic calls. Narrowing the value to `char` matches printf, which converts to `unsigned char`. `%c` with `0` writes a real NUL byte and counts it as 1, which matches glibc. | (correct) |
| 2.2 | `print_handlers.c` / `print_string` (via `%s`) | A NULL pointer prints `(null)` (6 bytes), which matches glibc's behaviour. The C standard makes this undefined behaviour. An empty string returns 0 with no `write`, which is correct. | (correct) |
| 2.3 | `_printf.c` / `handle_format` (`%%`) | Prints one `%`, consumes no argument, and returns 1. | (correct) |
| 2.4 | `print_int.c` / `print_int` (`%d`, `%i`) | Negative numbers, zero (the `do/while` guarantees at least one digit) and `INT_MIN` are all handled. Digits come out in the correct order. | (correct) |
| 2.5 | `_printf.c` / `handle_format` (unknown specifier) | `%q` prints `%q` and returns 2, which matches glibc's typical output. The deeper problem is that flags, width, precision and length modifiers are not parsed at all. For example, `"%5d"` prints the literal text `%5d`, with `%5` from the fallback and `d` as an ordinary character. `"%ld"` prints `%ld` and consumes no argument. `"%-s"` and `"% d"` behave the same way. This is out of scope for the stated specifiers, but the output then differs from printf in ways that are hard to see. Because no argument is consumed, later conversions still read the correct arguments, which limits the damage. | minor (scope) |
| 2.6 | `_printf.c` / `_printf` (trailing `%`) | A lone trailing `%` makes the function return `-1`. Modern glibc also returns -1 here, so the return value is a reasonable match. However, everything before the `%` has already been written to stdout (see 4.4 and 5.2). | minor |
| 2.7 | `_printf.c` / `_printf` (NULL format) | Returns `-1` instead of crashing. Standard printf has undefined behaviour here, so this defensive check is reasonable. | (correct / defensive) |

---

## 3. Memory safety and low-level concerns

| # | File / function | Observation | Severity |
|---|---|---|---|
| 3.1 | `_printf.c` / `_printf` and `handle_format` | Passing `va_list *` (`&args`) to the helper is the **correct, portable** choice. If a `va_list` is passed by value to a function that calls `va_arg` on it, the caller's copy is indeterminate afterwards (C99 7.15p3; C89 says the same in substance). On x86-64, `va_list` is an array type, so passing it by value happens to "work". On other ABIs, code that does this breaks. This implementation avoids that trap. | (positive) |
| 3.2 | `_printf.c` / `_printf` | `va_start` and `va_end` are correctly paired on every exit path, including the early error return inside the loop. The NULL check returns before `va_start`, so that path also needs no `va_end`. | (correct) |
| 3.3 | `print_int.c` / `print_int` | `num = 0U - (unsigned int)n;` computes the magnitude without signed overflow. Converting a negative `int` to `unsigned` is well defined (modulo 2^N), and unsigned subtraction wraps, so `INT_MIN` gives `2147483648U`. This is the textbook-correct way to avoid the `-INT_MIN` undefined-behaviour bug. | (positive) |
| 3.4 | `print_int.c` / `print_int` | Stack buffer: at most 10 digits go into a 32-byte array, so it cannot overflow on any platform where `int` has 16, 32 or 64 bits. Because the size scales with `sizeof(int) * 8`, it also stays safe if `int` is wider. The over-allocation is harmless. | (safe) |
| 3.5 | `_printf.c` / `_printf` | `count` is a signed `int` that is only ever increased. If the total output exceeds `INT_MAX` bytes (for example, several very long `%s` arguments), `count += result` overflows a signed integer, which is **undefined behaviour**. POSIX printf returns -1 with `errno = EOVERFLOW` in this case. This needs huge output, but it is a real UB path with no guard. | minor |
| 3.6 | `print_handlers.c` / `print_string` | `len` is an `int` that is incremented while scanning. A string longer than `INT_MAX` bytes overflows it, which is undefined behaviour. The value is then passed as the `size_t` count to `write`. On 64-bit systems such strings are possible. The `size_t`/`ssize_t` comparison in `write(...) != len` also mixes signed types implicitly. It works for valid lengths, but it is a sign of the wrong length type. | minor |
| 3.7 | `_printf.c` / `_printf` | The format index `i` is an `int`. A format string longer than `INT_MAX` would overflow it, which is undefined behaviour. This is purely theoretical but has the same cause as 3.5 and 3.6. | style |
| 3.8 | `_printf.c` / `_printf` | Pointer handling is sound. `format[i]` is checked for `'\0'` right after the `%` increment, before anything else, so the loop never reads past the terminator. The `i++` at the bottom of the loop only runs after a non-NUL character has been handled. | (correct) |

---

## 4. Edge cases and undefined behaviour

| # | Case | Behaviour | Severity |
|---|---|---|---|
| 4.1 | `_printf(NULL)` | Returns -1 and writes nothing. This is good. | (correct) |
| 4.2 | `%s` with NULL | Prints `(null)`. This matches glibc. | (correct) |
| 4.3 | `INT_MIN` | Prints `-2147483648` correctly (see 3.3). | (correct) |
| 4.4 | Trailing `%` (e.g. `"abc%"`) | `abc` has already been written when -1 is returned. The caller gets -1 even though 3 bytes were sent. glibc has the same visible effect, so whether this is a bug depends on the spec. It should at least be documented. | minor |
| 4.5 | Unknown specifier | Echoes `%` and the character (see 2.5). If the "specifier" is a flag or digit, printing it as literal text can confuse users. | minor |
| 4.6 | `write` returns -1 (e.g. `EBADF`, closed stdout, `EPIPE`) | The error propagates as -1 correctly. One caveat: with `SIGPIPE` at its default action, the process is killed before -1 is ever seen. That is normal printf behaviour as well. | (correct) |
| 4.7 | **Short / partial write** in `print_string` | `write(1, str, len) != len` treats a short write (fewer bytes than requested, but more than zero) as a hard failure. Short writes are legal and occur on pipes, sockets and terminals, and after signal interruption. The bytes that were written are lost from the count, the rest of the string is never sent, and `_printf` returns -1. A robust implementation retries the rest of the buffer. | **major** |
| 4.8 | `EINTR` | `write` interrupted by a signal before writing anything returns -1 with `errno == EINTR`. That is treated as a fatal error with no retry. This matters for programs that install signal handlers without `SA_RESTART`. | minor |
| 4.9 | Failure in the middle of `print_int` | The `-` sign may already have been written when a later digit write fails. Partial numeric output is left on stdout, and the function returns -1. | minor |
| 4.10 | `%c` with `'\0'` | Writes the NUL byte and counts it. This is correct, and a common failure point that the implementation gets right. | (correct) |
| 4.11 | Empty format `""` | Returns 0, no write. | (correct) |
| 4.12 | Fewer arguments than specifiers | `va_arg` reads past the supplied arguments, which is undefined behaviour. The same is true of real printf, and a variadic function cannot detect it. `-Wno-format` in the required build line also turns off the compiler's mismatch warning for `_printf` calls. Without a `__attribute__((format(printf, 1, 2)))` on the prototype, the compiler would not check calls anyway. That attribute is a GNU extension, which gnu89 allows. | minor (inherent) |

---

## 5. Efficiency and architecture (output strategy)

| # | File / function | Observation | Severity |
|---|---|---|---|
| 5.1 | `_printf.c` / `_printf` and `print_int.c` / `print_int` | **One system call per byte.** Every literal character in the format goes through `print_char`, and so does every digit of every integer. That is one `write(2)` per byte. `_printf("Hello, World\n")` costs 13 system calls, and `%d` of `INT_MIN` costs 11. Each syscall switches between user and kernel mode, which costs roughly 100 ns to 1 µs or more. With output to a terminal or pipe, this can be 1 to 2 orders of magnitude slower than buffered output. Only `print_string` writes in bulk. This is the most significant architectural weakness. Standard printf goes through a stdio buffer and normally makes about one `write` per call or per buffer flush. A local stack buffer that fills and flushes would remove almost all of these syscalls without needing `malloc`. Per the review constraints, no code is given here. | **major** |
| 5.2 | Whole design | **Not atomic and leaves partial output on failure.** Because output is streamed byte by byte as the format is parsed, any later error leaves an arbitrary prefix on stdout while the caller gets -1. Possible errors include a trailing `%`, a write error or a short write. The caller cannot know how much was emitted. With per-byte writes, output from several threads or processes writing to the same fd can also interleave at byte level, whereas a single `write` per call is far more likely to appear whole (pipes guarantee atomicity up to `PIPE_BUF`). | major |
| 5.3 | `print_int.c` / `print_int` | The algorithm builds the digits in reverse in a buffer, which is good, but then writes them one at a time. The buffer is already there, so the per-digit writes are pure overhead. The design is half-way to a bulk write. | minor |
| 5.4 | `print_handlers.c` / `print_string` | Two passes over the string (strlen, then write) is fine and is the minimum needed for a single `write`. | (fine) |
| 5.5 | Error model | Every helper returns either a byte count or -1, and the caller propagates it. This is consistent and easy to follow. The cost is that the error path cannot report a partial count (see 4.7 and 5.2). | (design note) |
| 5.6 | Extensibility | Adding width, precision or flags would need a parsing stage between `%` and the conversion character. The current `handle_format(char, va_list *)` signature only receives the conversion character, so any such extension means changing it. That is acceptable for the current scope, but worth knowing. | style |

---

## Summary of issues by severity

- **Critical:** none found. Common critical bugs in printf clones are absent: no `-INT_MIN` overflow, no `va_list`-by-value misuse, no buffer overflow, and no crash on a NULL `%s` or NULL format.
- **Major:**
  - one `write` syscall per byte for literals and digits (5.1);
  - partial, non-atomic output on failure, with a misleading -1 return (5.2);
  - a short write in `print_string` is treated as a fatal error with no retry (4.7).
- **Minor:**
  - signed overflow of `count`, `len` and `i` for output or strings longer than `INT_MAX` (3.5, 3.6, 3.7);
  - no `EINTR` retry (4.8);
  - partial number output on failure (4.9);
  - the trailing `%` returns -1 after the earlier output is already written (2.6, 4.4);
  - flags, width, precision and length are not parsed, so they are echoed literally (2.5);
  - the digit buffer size is misleading (1.6);
  - the digit buffer is used without a bulk write (5.3).
- **Style:**
  - the hard-coded `result + 1` (1.3);
  - the scope of `result` (1.4);
  - the magic fd `1` (1.5);
  - unnecessary includes in the header (1.7);
  - the `if`-chain dispatch (1.2);
  - the generic external helper names (1.8).

Within its stated scope of `%c`, `%s`, `%%`, `%d` and `%i`, the code is correct. The work still needed is in robustness and performance of the output layer, not in formatting logic.
