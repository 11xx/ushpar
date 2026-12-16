# Expressions for scene properties

An expression computes one scalar, boolean or RGB value from a snapshot of
host inputs. For example, these bindings position an object, choose a color
and decide visibility.

```text
bind x = mix(32, 256, smoothstep(0, 1, dial.position))
bind tone = enabled ? mix(#223344, #ffbb44, hover) : #777777
bind visible = enabled && width > 0
```

The host supplies every input, including clocks, dimensions and motion
preferences. The evaluator has no callbacks, clock, mutable history, random
seed or access to files. The same snapshot can be used for a preview, a
seek or a replay. The host validates property ranges and applies its motion
and accessibility rules before displaying results.

## Syntax and types

Decimal literals accept a leading or trailing point and optional signed
decimal exponent, as in `.5`, `1.` and `1.2e-3`. A sign on the mantissa is a
unary operator. The decimal separator is always a point. Literal overflow
and nonzero literals that round to zero are errors. Scalars use finite
double precision. The built-ins `pi`, `tau`, `true` and `false` are reserved.

An identifier has one or more dot-separated segments. Each begins with an
ASCII letter or underscore followed by ASCII letters, digits or underscores.
Names are case-sensitive. The enclosing document may further restrict them.
In `dial.scale-x`, the minus sign separates two variables. A function name
has special meaning only before an opening parenthesis.

| Operators from highest to lowest precedence | Meaning |
| --- | --- |
| `+x`, `-x`, `!b` | Scalar sign and boolean negation |
| `*`, `/`, `%` | Product, division and floating-point remainder with the dividend's sign |
| `+`, `-` | Addition and subtraction |
| `<`, `<=`, `>`, `>=` | Scalar ordering |
| `==`, `!=` | Exact equality and inequality for like types |
| `&&` | Boolean conjunction |
| `\|\|` | Boolean disjunction |
| `condition ? a : b` | Boolean condition and two alternatives of the same type |

Parentheses group expressions. Binary operators associate to the left.
Unary and conditional operators associate to the right. There are no
implicit conversions. Both alternatives must resolve and type-check.
Only the selected alternative runs. Logical operators also skip an
unneeded right operand. This permits guards such as
`width > 0 ? height / width : 0`.

RGB values have three channels in the range 0 through 1. A literal
`#rrggbb` divides each hexadecimal byte by 255 without a transfer function.
Hosts supply normalized channels in the same color space. Colors support
componentwise addition, subtraction and multiplication, scalar scaling in
either order, and division by a scalar. Each color operation clamps its
finite result to the channel range. Equality compares every channel.

## Functions

| Expression | Result |
| --- | --- |
| `abs(x)`, `floor(x)`, `ceil(x)`, `round(x)` | Absolute value or rounding, with half ties away from zero for `round` |
| `fract(x)` | `x - floor(x)` |
| `sin(x)`, `cos(x)`, `atan2(y, x)` | Trigonometry in radians |
| `exp(x)`, `log(x)`, `sqrt(x)`, `pow(x, y)` | Natural exponential and logarithm, square root and real power |
| `min(a, b)`, `max(a, b)` | Smaller or larger scalar |
| `clamp(x, lo, hi)` | Scalar limited to ordered inclusive bounds |
| `mix(a, b, t)` | Linear interpolation of scalars or colors, clamping `t` to 0 through 1 |
| `smoothstep(lo, hi, x)` | Cubic easing between strictly increasing edges, constant outside them |
| `noise(x)` | Smooth interpolation of hashed integer samples in the unit interval, periodic over 2³² cells |
| `curve(t, power)` | Unit-clamped `t` raised to a positive power |
| `pulse(t, radius)` | `1 - smoothstep(0, radius, abs(t))` for positive radius |
| `spring(t, damping, frequency)` | Zero for nonpositive time, then `1 - exp(-damping*t) * cos(frequency*t)` with nonnegative damping and angular frequency |
| `rgb(r, g, b)` | Color from three unit-clamped scalars |

All arguments are scalars except the color overload of `mix`. Division or
remainder by zero, invalid domains and non-finite results fail explicitly.
For a host that retains a working design across edits, publish a replacement
only after compilation, property validation and evaluation succeed.

## C interface

Include `<ushpar/expr.h>`. The resolver receives an identifier slice during
compilation and supplies a stable 16-bit array index and type. The slice can
end in the middle of the source buffer. Compare its exact length and bytes.

```c
#include <ushpar/expr.h>

#include <string.h>

static bool resolve(void *context, const char *name, size_t length,
                    uint16_t *index, usp_expr_type *type) {
    (void)context;
    if (length != 5 || memcmp(name, "phase", 5) != 0) {
        return false;
    }
    *index = 0;
    *type = USP_EXPR_SCALAR;
    return true;
}

static bool compile_tone(usp_expr *tone, usp_expr_error *error) {
    const char source[] = "mix(#223344, #ffbb44, smoothstep(0, 1, phase))";
    return usp_expr_compile(source, sizeof source - 1, resolve, NULL, tone, error);
}

static bool sample_tone(const usp_expr *tone, double phase,
                        usp_expr_value *color, usp_expr_error *error) {
    usp_expr_value input = {.type = USP_EXPR_SCALAR, .scalar = phase};
    return usp_expr_eval(tone, &input, 1, color, error);
}
```

Compile once. Check the program's `type` against the receiving property.
Supply the matching `usp_expr_value` member for each input, using `scalar`,
`boolean` or `rgb`. A program owns its instructions and contains no pointers.
The source and resolver may expire after compilation. The `deps` array lists
`dep_count` unique input indices in first-use order, including both branches
of a dynamic conditional. Folding removes unreachable loads. A program with
no dependencies accepts `NULL, 0` as its input array and count.

A failed call leaves its program or value output unchanged. An optional
`usp_expr_error` reports a static message, a zero-based byte offset and a
byte length relative to the expression. Add the binding's source offset to
locate the span in a document. An end-of-input diagnostic can have zero
length. The compiler rejects unconditional constant math errors. A domain
error behind a dynamic guard fails only if that path executes.

Each source is limited to 4,096 bytes, 64 levels of parser nesting and 96
syntax nodes before folding. A compiled program holds at most 96 instructions
and needs at most 32 stack values. A dynamic conditional uses two forward
branches. Every executed instruction advances the program counter. Evaluation
uses caller inputs and a fixed local stack with no heap allocation.

## Parser-free builds

Compile `src/expr.c` and `src/expr_compile.c` as C11 with
`-ffp-contract=off` and link the math library for authoring. For a fixed
release, use `usp_expr_emit_c` at build time to write a brace-enclosed C
initializer. Check the return value and final stream close. Include the
initializer in a translation unit with the matching header.

```c
#include <ushpar/expr.h>

const usp_expr tone =
#include "tone.inc"
;
```

Link the generated translation unit and `src/expr.c` with the math library.
Keep the input schema fixed. Generate fresh initializers when changing the
compiler or runtime. Packages carry editable source. Native struct bytes
depend on the platform ABI and have no portable interchange contract.

Folding and replay share the math implementation. The emitter preserves
binary double values with hexadecimal literals. Use the default floating-point
environment and disable fast math. Transcendental results can vary in the
last bits across math libraries. The replay test compares the paths on the
same target.

```sh
cc -std=c11 -O2 -ffp-contract=off -Iinclude tests/expr.c src/expr.c src/expr_compile.c -lm -o expr-test
./expr-test
./expr-test --emit > tone.inc
cc -std=c11 -O2 -ffp-contract=off -Iinclude -I. '-DUSP_EXPR_GENERATED="tone.inc"' tests/expr.c src/expr.c -lm -o expr-replay
./expr-replay
```
