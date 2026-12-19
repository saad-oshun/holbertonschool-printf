# I Asked an AI to Review My `printf`. It Was Right About the Speed and Wrong About glibc.

*By Saad Oshun, Holberton School*

## Introduction

At Holberton School, my teammate Ghala Alamro and I wrote `_printf`, our own version of the C library's `printf`. The rules were strict: C89, no standard I/O, and output only through the `write(2)` system call. Our implementation supports `%c`, `%s`, `%%`, `%d` and `%i` in four small files. A dispatcher walks the format string, a static router maps each specifier to a handler, and each handler writes its own bytes.

For this follow-up project I worked alone. I gave the complete codebase to an AI (Claude, in a fresh session with no other context) and asked it to act as a code reviewer. I was not trying to improve the code. I wanted to measure how well an AI reasons about low-level C, and I tested every claim it made before accepting it.

## Focus Area: Output Buffering & Write Optimization

I chose to look most closely at how our `printf` writes its output. With stdio banned, every decision about the output belongs to us: when to call `write`, how many bytes to pass, and what to do if it fails. That one layer controls three things:

- **Speed.** Every `write` is a round trip from user space to the kernel.
- **Error semantics.** A byte that has already been written cannot be taken back.
- **Atomicity.** Output split across many syscalls can interleave with other writers.

It is also where our code is weakest. Literal characters and integer digits are written one byte per syscall. Only `%s` is written in one call.

## AI Prompt

This is the exact prompt. The four source files were appended under it.

```text
You are acting as a senior C code reviewer. Below is the complete source code of a student implementation of printf, called _printf, written in C89 (gnu89) for Linux. It must compile with: gcc -Wall -Werror -Wextra -pedantic -std=gnu89 -Wno-format *.c. Output is produced only with the write(2) system call; the standard library printf family and malloc are not used.

Review the entire codebase and give detailed feedback on each of the following:
1. Code structure and readability
2. Logical correctness (does it behave like the standard printf for the supported specifiers %c, %s, %%, %d, %i?)
3. Memory safety and low-level concerns (stack buffers, integer overflow, va_list usage, pointer handling)
4. Edge cases and undefined behavior (NULL format, NULL string, trailing %, INT_MIN, unknown specifiers, write failures)
5. Efficiency and architectural decisions, especially how output is written (number of write calls, buffering, partial output on failure)

For each issue, state the file and function, explain why it is a problem, and rate its severity (critical / major / minor / style).

Important: Do NOT rewrite the code, do NOT optimize it, and do NOT provide fixed versions or patches. Only review and explain.
```

## Summary of AI Feedback

The AI found **no critical bugs** and named three **major** problems, all in the output layer:

1. **One `write` per byte** for literal characters and digits.
2. **Partial, non-atomic output** when an error occurs: bytes are already on stdout when `-1` is returned.
3. **Short writes** in `print_string` are treated as fatal errors.

It praised several decisions: passing `va_list` by pointer, avoiding signed overflow on `INT_MIN` with `0U - (unsigned int)n`, and printing `(null)` for a NULL string. It also listed minor issues, such as a signed `int` count that could overflow past `INT_MAX`, no retry on `EINTR`, and a digit buffer sized in bits instead of digits. It added style notes, such as using `STDOUT_FILENO` instead of `1`.

## Critical Evaluation

I compiled the code, compared it with glibc 2.39, counted syscalls with `strace`, and ran a benchmark.

**Where the AI was right, with numbers to show it.** The AI predicted 13 syscalls for `_printf("Hello, World\n")` and 11 for `INT_MIN`. `strace` counted exactly 13 and 11. In my benchmark, 100,000 calls of `"Line %d: %s %c\n"` made **1.59 million** `write` calls. Redirected to a file, `_printf` was **48× slower** than glibc. Through a pipe it was **111× slower**. The AI's estimate of "1–2 orders of magnitude" holds.

Its best insight was about `print_int`. The function already builds the digits in a stack buffer and then writes them one at a time. As the AI put it, the design is *"half-way to a bulk write."* To see that, it had to follow the data through the function, not just match a familiar pattern.

**Where the AI was wrong.** On the trailing-`%` case (`"abc%"`), the AI said glibc "has the same visible effect" as our code. I tested it, and it does not. glibc returns `-1` and prints **nothing**, because it formats into a buffer and drops the pending output when it finds the error. Our `_printf` prints `abc` first and then returns `-1`. The AI compared only the return values and assumed the output matched. That was the one moment in the review where buffering really mattered, and the AI missed it. It also stated this guess with the same confidence as the syscall counts it got right.

**Where the AI exaggerated.** It is true that `write` may legally write fewer bytes than requested, and that our code treats that as a hard error. But the AI rated this *major* and said it happens on "pipes, sockets and terminals". On Linux, a blocking pipe or regular file either completes the write or blocks. Short writes come mostly from non-blocking descriptors, sockets, a full disk or signals. For a `printf` to stdout I would call it minor. I have to be honest that I did not reproduce a short write myself, so this judgment rests on the documentation.

**Where it got the mechanism wrong.** The AI said `write(1, str, len) != len` "mixes signed types". The compiler disagrees: `-Wsign-compare` gives no warning, because both sides of the comparison are signed. The real problem, which `-Wsign-conversion` reports, is that `int len` is converted to `size_t` when it is passed to `write`. The AI had the right line and the wrong reason.

**Where it ignored the project's rules.** It suggested moving `<stdarg.h>` out of `main.h` and adding `__attribute__((format(printf, 1, 2)))`. Both are good habits in general. Both conflict with this project, which requires all includes and prototypes in `main.h` and builds with `-Wno-format` on purpose.

## Reflection on AI as a Reviewer

**Strengths.** The AI was fast, thorough, and well organized. It covered every axis I asked about and attached a severity to each finding. It found real architectural problems, and every one of its performance claims survived measurement. It also got the subtle C details right: why `va_list` should be passed by pointer, and how to negate `INT_MIN` without undefined behaviour. Those are mistakes many students make.

**Limitations.**

- **Confident guesses.** It does not mark the difference between what it derived and what it assumed. The false statement about glibc looked exactly like the correct syscall counts.
- **No execution.** Every claim about runtime behaviour is a prediction. Most of them were good, but the only way to sort them was to run the code myself.
- **Missing context.** Advice that is correct in general can be wrong for a project with fixed rules, unless those rules are spelled out in the prompt.
- **Severity drift.** It knows the rules of the OS. It is less reliable about how often those rules matter in practice.

**Risks in low-level C.** In systems code, a wrong claim can be costly. If I had believed that glibc also prints the prefix, I would have decided our error handling "matches the standard", and it does not. A developer who applies AI review comments without verifying them can introduce exactly the subtle behaviour differences that are hardest to debug later.

## Conclusion

Should AI be trusted to review systems code? **As a first pass, yes. As the authority, no.** It was an excellent tool for finding *where* to look. In about a minute it pointed at the right weak spot in our design and explained why it matters. But each claim about runtime behaviour, library behaviour or OS semantics is a hypothesis until a compiler, `strace` or a test confirms it. The most useful habit I took from this project is to turn every AI review comment into an experiment. When I did that, the AI saved me time. When I skipped it, the AI would have taught me something false about glibc.

*Code and the full analysis: [github.com/saad-oshun/holbertonschool-printf](https://github.com/saad-oshun/holbertonschool-printf)*
