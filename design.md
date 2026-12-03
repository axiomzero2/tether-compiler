# **TETHER foundational specification**

Architectural decisions established

&#x20;TTH-001 · Revision 0.1



The three decisions are now foundational constraints, not optional design suggestions.

**TTH-001: Type inference**

None

Every variable, parameter, return type, and generic argument must be explicitly typed.

**TTH-005: Memory management**

Hybrid

Explicit ownership, borrowing, stack, static, region-based, heap, and hardware memory models.

**TTH-006: Formal verification**

Optional

Built-in formal verification infrastructure, with user-selectable verification requirements.

# **1. TTH-001: Language philosophy and safety guarantees**

## **1.1 Core objectives**

Tether shall prioritize:

1. Memory safety.
2. Type safety.
3. Explicit execution semantics.
4. Deterministic resource management.
5. Concurrency safety.
6. Formal verifiability.
7. Native execution performance.
8. Controlled hardware access.
9. Interoperability with C and Rust.

The language shall not require a garbage collector, mandatory runtime, implicit heap allocator, or mandatory reference counting.

## **1.2 Explicitness requirement**

Tether shall not silently introduce:

- Type conversions.
- Dynamic allocations.
- Ownership transfers.
- Reference-counting operations.
- Synchronization operations.
- Dynamic dispatch.
- Blocking operations.
- Potentially failing arithmetic.
- Unspecified resource cleanup.

Any operation affecting these properties must be explicitly requested or guaranteed by the language's static semantics.

## **1.3 Safety guarantee**

Safe Tether code shall not be able to produce undefined memory behavior through ordinary language operations.

This guarantee must hold independently of whether formal verification is enabled.

Unsafe operations, external code, hardware interactions, and compiler trust boundaries must have explicitly documented obligations.

# **2. TTH-003: Explicit type system**

No type inference

This is an absolute language rule.

### **2.1 Declaration requirements**

Every variable declaration must specify its type.

```
let counter: u64 = 0_u64;

let enabled: bool = false;

let buffer: Array<u8, 4096>;

let pointer: RawPtr<u8> = RawPtr::null();
```

The following shall be illegal:

```
let counter = 0;
let enabled = true;
```

There will be no automatic local type inference.

### **2.2 Function declarations**

Every function must specify:

- Parameter types.
- Return type.
- Generic parameters.
- Effects.
- Required calling convention when crossing an ABI boundary.

Example:

```
fn calculate(
    left: u64,
    right: u64
) -> Result<u64, ArithmeticError>
{
    return left.checked_add(right);
}
```

No inferred return types.

### **2.3 Generics**

Generic arguments must be explicit at instantiation.

```
let result: Option<u32> =
    convert::<u32>(source);
```

The compiler must not infer generic arguments from function arguments.

### **2.4 Conversion rules**

All conversions must be explicit.

We establish three distinct conversion categories:

| Operation            | Semantics                                             |
| -------------------- | ----------------------------------------------------- |
| Checked conversion   | Fails when the destination cannot represent the value |
| Wrapping conversion  | Explicit modular arithmetic                           |
| Bit reinterpretation | Preserves bit patterns, subject to validity rules     |

Implicit numeric promotion is prohibited.

### **2.5 Literal typing**

Numeric literals must carry an explicit type suffix or use an explicitly typed constructor.

```
let a: u32 = 42_u32;
let b: i64 = 42_i64;
```

There will be no universal default integer type.

**Design consequence:** Tether sacrifices some typing convenience for predictability, readable interfaces, and reduced compiler ambiguity.

# **3. TTH-004 and TTH-005: Ownership and hybrid memory management**

Hybrid memory model established

Tether will support five primary memory classes.

| Memory class | Allocation strategy                 | Lifetime           |
| ------------ | ----------------------------------- | ------------------ |
| Static       | Explicit static declaration         | Program lifetime   |
| Stack        | Explicit stack declaration          | Lexical scope      |
| Region       | Explicit region allocation          | Region lifetime    |
| Heap         | Explicit allocator operation        | Until deallocation |
| Hardware     | Explicit physical or device mapping | Mapping lifetime   |

## **3.1 Ownership rules**

Every owned allocation has exactly one owner.

The following are mandatory:

- Explicit ownership transfers.
- Explicit shared and exclusive borrowing.
- No simultaneous conflicting mutable and immutable references.
- No dangling safe references.
- No use-after-free.
- No implicit aliasing of mutable references.
- No destruction while borrowed references remain live.

## **3.2 Borrowing**

Two primary reference forms:

```
&T
&mut T
```

`&T` represents shared immutable access.

`&mut T` represents exclusive mutable access.

Tether will not automatically borrow or dereference values in ways that conceal ownership changes.

Lifetime elision shall not be permitted in public function signatures. Lifetime relationships must be declared explicitly. Local borrow validity will be checked by the compiler.

## **3.3 Allocation**

Allocation must always identify its memory strategy.

Illustrative syntax:

```
stack let temporary: Buffer<4096>;

let region: Region<4096> =
    Region::create()?;

let buffer: Owned<Buffer, Heap> =
    allocator.allocate::<Buffer>()?;
```

The examples establish intended semantics, not a finalized grammar.

### **3.4 Deallocation**

Explicit resource management is mandatory.

An owned resource must be:

1. Transferred to another owner.
2. Explicitly destroyed.
3. Released through an explicitly declared cleanup operation.

For example:

```
allocator.deallocate(buffer)?;
```

For scope-based cleanup, we should provide an explicit cleanup declaration such as:

```
defer allocator.deallocate(buffer);
```

The compiler will guarantee that the cleanup executes on all applicable control-flow exits.

This gives us deterministic cleanup without requiring an implicit garbage collector.

### **3.5 Forbidden memory behavior**

Safe Tether code shall prohibit:

- Use-after-free.
- Double-free.
- Buffer overflows.
- Invalid pointer dereferences.
- Invalid alignment accesses.
- Uninitialized memory reads.
- Data races through ordinary non-atomic memory.
- Invalid ownership transfers.

Raw pointers remain available, but dereferencing them requires an unsafe operation.

# **4. TTH-006: Optional formal verification**

Verification optional, baseline safety mandatory

This distinction is extremely important.

Tether will have formal verification integrated into its compiler infrastructure, but programmers will not be forced to mathematically prove every application.

### **4.1 Verification capabilities**

The compiler shall support:

| Capability                     | Availability                         |
| ------------------------------ | ------------------------------------ |
| Preconditions                  | Built-in                             |
| Postconditions                 | Built-in                             |
| Program invariants             | Built-in                             |
| Loop invariants                | Built-in                             |
| Termination proofs             | Optional                             |
| SMT-assisted verification      | Optional                             |
| Mathematical integer reasoning | Optional                             |
| Separation logic               | Optional                             |
| Data-flow proofs               | Optional                             |
| Noninterference proofs         | Optional                             |
| Memory-safety proofs           | Built-in static safety analysis      |
| Certificate checking           | Optional verification infrastructure |

### **4.2 Verification profiles**

I propose three compilation profiles.

**Profile A: Standard**

Default

- Mandatory type checking.
- Mandatory ownership checking.
- Mandatory lifetime checking.
- Mandatory definite-initialization checking.
- Mandatory safe-language memory protections.
- No mandatory theorem proving.

**Profile B: Verification**

Opt-in

- Generates proof obligations.
- Performs SMT-assisted verification.
- Checks contracts and invariants.
- Reports proven and unproven properties.
- Does not silently treat unproven properties as proven.

**Profile C: Verified**

Strict

- Selected proof obligations must be discharged.
- Unproven required properties cause compilation failure.
- Trusted assumptions require explicit authorization.
- Proof artifacts can be retained and independently checked.

A project may choose different profiles for different modules, provided its dependency and trust policies are respected.

### **4.3 Contracts**

We retain:

```
requires
ensures
invariant
assert
assume
decreases
modifies
reads
```

A contract shall have a defined meaning regardless of whether proof is enabled.

Where runtime enforcement is configured, failed contracts produce defined contract failures.

Where proof is required, the compiler must establish the selected obligations before accepting the build.

Unproven contracts must never silently become compiler optimization assumptions.

### **4.4 Trusted assumptions**

`assume` is particularly dangerous.

It must:

- Be explicitly written.
- Be recorded in compiler output.
- Identify the affected proof obligations.
- Require a documented justification.
- Be distinguishable from a proven assertion.

We should eventually maintain a machine-readable trusted computing base report.

# **5. Consequences for the compiler**

These architectural decisions affect the compiler itself.

| Compiler subsystem  | Required behavior                      |
| ------------------- | -------------------------------------- |
| Parser              | Require explicit declarations          |
| Type checker        | No inference engine                    |
| Generic elaborator  | Explicit generic arguments             |
| Borrow checker      | Enforce ownership and lifetime rules   |
| Memory analysis     | Validate allocation and deallocation   |
| Effect checker      | Enforce declared effects               |
| Verification engine | Optional proof generation and checking |
| IR generator        | Preserve source-language semantics     |
| LLVM backend        | Generate optimized native instructions |
| Diagnostic engine   | Explain exact safety violations        |

One important optimization decision:

**No inference does not mean no compiler analysis.**

Tether must still perform control-flow analysis, alias analysis, lifetime validation, constant propagation, escape analysis, and other optimizations.

The distinction is that the compiler cannot invent missing source-level types.

# **6. Updated foundational specification registry**

Here is the revised foundation.

| ID      | Specification                                | Established decision                     |
| ------- | -------------------------------------------- | ---------------------------------------- |
| TTH-001 | Language Philosophy and Safety Guarantees    | Strict explicitness                      |
| TTH-002 | Lexical Structure and Grammar                | Explicit syntax                          |
| TTH-003 | Type System and Type Inference               | No inference                             |
| TTH-004 | Ownership, Borrowing, and Lifetimes          | Static ownership enforcement             |
| TTH-005 | Memory Model and Allocation                  | Hybrid                                   |
| TTH-006 | Contracts and Formal Verification            | Optional verification                    |
| TTH-007 | Effect System and Execution Semantics        | Explicit effects                         |
| TTH-008 | Concurrency and Atomic Memory Model          | Static restrictions and explicit atomics |
| TTH-009 | Error Handling and Failure Semantics         | Explicit error handling                  |
| TTH-010 | Unsafe Operations and Trusted Computing Base | Isolated unsafe boundaries               |
| TTH-011 | C Interoperability                           | C ABI                                    |
| TTH-012 | Rust Interoperability                        | Controlled ABI bridge                    |
| TTH-013 | LLVM Backend and IR Lowering                 | LLVM                                     |
| TTH-014 | Optimization and Zero-Cost Guarantees        | Static elimination and native execution  |
| TTH-015 | OS and Bare-Metal Programming                | First-class support                      |
| TTH-016 | Hardware Intrinsics and Inline Assembly      | Explicit hardware access                 |
| TTH-017 | Compile-Time Execution and Metaprogramming   | Explicit compile-time evaluation         |
| TTH-018 | Standard Library and Runtime                 | Minimal mandatory runtime                |
| TTH-019 | Compiler Verification and Testing            | Verifiable compilation pipeline          |
| TTH-020 | Binary Compatibility and ABI Stability       | Explicit ABI contracts                   |

# **7. Additional foundational rules**

I recommend adding five more non-negotiable rules now.

**TTH-RULE-001: No implicit allocation.**

Any dynamic allocation must be explicitly requested and must declare its allocation effects.

**TTH-RULE-002: No undefined behavior in safe code.**

Compiler optimizations must never rely on undefined behavior that safe Tether code can produce.

**TTH-RULE-003: No silent resource destruction.**

Owned resources must be explicitly transferred, released, or registered for cleanup.

**TTH-RULE-004: No unverified safety assumptions.**

An unproven formal property must never be reported as proven.

**TTH-RULE-005: Safety cannot depend on optimization.**

A debug build and optimized release build must preserve the same fundamental safety guarantees. Optimization may eliminate redundant checks, but cannot remove necessary protections.

## **8. What we should design next**

I recommend proceeding in this order:

1. **TTH-002: Lexical Structure and Grammar**

   Establish every keyword, declaration form, expression, statement, operator, and syntactic restriction.
2. **TTH-003: Type System and Type Inference**

   Define primitive types, composite types, generics, type equivalence, subtyping policy, casts, and compile-time type rules.
3. **TTH-004: Ownership, Borrowing, and Lifetimes**

   Define the actual ownership calculus and aliasing guarantees.
4. **TTH-005: Memory Model and Allocation**

   Specify the five allocation classes, allocator interfaces, region semantics, and destruction guarantees.
5. **TTH-006: Contracts and Formal Verification**

   Design the proof language, proof obligations, certificates, and verification profiles.

**One overarching design target:** Tether should be safe by construction for ordinary operations, explicitly unsafe where hardware and external interfaces demand it, and formally provable when developers choose to demand stronger guarantees.

# **TTH-002: Lexical Structure and Grammar**



Foundational specification

Revision 0.1

Proposed for design freeze



**Project:** Tether\
**Specification:** TTH-002\
**Subject:** Lexical Structure, Tokens, Syntax, and Grammar\
**Dependencies:** TTH-001, TTH-003, TTH-004, TTH-005, TTH-006\
**Compiler:** Tether Compiler\
**Backend:** LLVM

## **1. Purpose**

TTH-002 defines the lexical and syntactic foundation of Tether.

It establishes how source files are interpreted, how tokens are formed, how declarations are structured, and how programs express operations.

The objectives are:

1. Eliminate syntactic ambiguity wherever practical.
2. Require explicit declarations and types.
3. Make control flow structurally visible.
4. Prevent syntactic constructs from introducing hidden allocations or ownership transfers.
5. Support formal analysis of source programs.
6. Maintain predictable parsing and diagnostic behavior.
7. Provide a grammar suitable for compiler implementation and independent parser verification.

TTH-002 defines syntax, not the complete semantics of every construct. Ownership, type validity, memory behavior, and effect enforcement are specified in their respective chapters.

### **1.1 Normative language**

The following terms have precise meanings:

- **MUST:** Mandatory requirement.
- **MUST NOT:** Prohibited behavior.
- **SHOULD:** Recommended unless a documented reason justifies otherwise.
- **MAY:** Permitted behavior.

A source program that violates a mandatory grammatical requirement MUST be rejected.

# **2. Source-file model**

## **2.1 Source encoding**

Tether source files MUST use UTF-8 encoding.

The compiler MUST reject malformed UTF-8 rather than silently replacing invalid sequences.

Source files MUST support:

- LF line endings.
- CRLF line endings.
- A final newline or no final newline.

Line-ending normalization MUST NOT change the meaning of a program.

## **2.2 Identifier character restrictions**

Tether identifiers MUST use ASCII characters in revision 0.1.

This restriction is intentional.

It prevents visually confusable Unicode identifiers, normalization ambiguities, and discrepancies between source-processing tools.

Identifier characters:

```
A-Z
a-z
0-9
_
```

An identifier MUST begin with an ASCII letter or underscore.

Examples:

```
memory_manager
MemoryRegion
CPU0
_register
kernel_entry
```

Invalid examples:

```
2memory
memory-manager
memory manager
```

Unicode remains permitted inside string and character literals.

## **2.3 Source organization**

A compilation unit consists of:

1. Optional module declaration.
2. Import declarations.
3. Attribute declarations, where applicable.
4. Top-level declarations.

Example:

```
module kernel.memory;

import core.memory;
import core.atomic;

pub const PAGE_SIZE: usize = 4096_usize;

pub fn initialize() -> Result<(), MemoryError>
effects {
    memory_read,
    memory_write
}
{
    return Ok(());
}
```

A file MUST contain no more than one module declaration.

Module names MUST be explicit.

# **3. Lexical structure**

## **3.1 Whitespace**

The following characters are whitespace:

- Space.
- Horizontal tab.
- Line feed.
- Carriage return.

Whitespace separates tokens but has no semantic meaning otherwise.

Indentation is not significant.

The compiler MUST NOT use indentation to determine block boundaries.

Braces are mandatory for compound blocks.

## **3.2 Comments**

Tether supports three comment forms.

**Single-line comments**

```
// Memory initialization.
```

**Block comments**

```
/*
    Physical memory
    initialization.
*/
```

**Documentation comments**

```
/// Initializes the physical memory manager.
pub fn initialize() -> Result<(), MemoryError>
effects {}
{
    return Ok(());
}
```

Block comments MAY be nested.

Example:

```
/*
    Outer comment.

    /*
        Nested comment.
    */
*/
```

Documentation comments MUST be preserved as declaration metadata.

Ordinary comments MUST be discarded after lexical analysis.

Comments MUST NOT alter program execution or type semantics.

## **3.3 Token categories**

The lexer MUST distinguish:

| Category           | Examples                         |
| ------------------ | -------------------------------- |
| Identifiers        | `memory`, `Buffer`, `initialize` |
| Keywords           | `fn`, `struct`, `unsafe`         |
| Integer literals   | `128_u32`                        |
| Floating literals  | `3.14_f64`                       |
| String literals    | `"hello"_str`                    |
| Character literals | `'A'_char`                       |
| Operators          | `+`, `==`, `&&`                  |
| Delimiters         | `{}`, `[]`, `()`                 |
| Attributes         | `@repr(C)`                       |
| Lifetimes          | `'a`, `'static`                  |

The lexer MUST preserve source positions for every token.

This includes file identity, line, column, and source offset.

The parser MUST be able to report diagnostics against the original source.

# **4. Reserved keywords**

The following keywords are reserved in Tether 0.1.

They cannot be used as ordinary identifiers.

| Category              | Keywords                                                              |
| --------------------- | --------------------------------------------------------------------- |
| Modules               | `module`, `import`                                                    |
| Visibility            | `pub`                                                                 |
| Declarations          | `fn`, `let`, `var`, `const`, `static`                                 |
| Types                 | `struct`, `enum`, `union`, `type`, `trait`, `impl`                    |
| Generics              | `where`, `for`                                                        |
| Mutability            | `mut`                                                                 |
| Control flow          | `if`, `else`, `while`, `loop`, `break`, `continue`, `return`, `match` |
| Safety                | `unsafe`, `assume`, `assert`                                          |
| Contracts             | `requires`, `ensures`, `invariant`, `decreases`, `reads`, `modifies`  |
| Effects               | `effects`                                                             |
| Interoperability      | `extern`                                                              |
| Ownership             | `move`, `drop`, `defer`                                               |
| Type operations       | `as`, `dyn`                                                           |
| Boolean values        | `true`, `false`                                                       |
| Special types         | `Self`                                                                |
| Special receiver name | `self`                                                                |

Additionally, the following identifiers SHOULD be reserved for future language development:

```
async
await
yield
macro
reflect
coawait
```

Their future introduction MUST NOT silently change the meaning of existing valid programs.

# **5. Literal syntax**

Tether prohibits untyped numeric literals.

Every numeric literal MUST explicitly identify its intended primitive type.

## **5.1 Integer literals**

Supported integer bases:

| Base        | Prefix | Example     |
| ----------- | ------ | ----------- |
| Decimal     | None   | `123_u32`   |
| Binary      | `0b`   | `0b1010_u8` |
| Octal       | `0o`   | `0o77_u16`  |
| Hexadecimal | `0x`   | `0xFF_u8`   |

Supported suffixes:

```
i8
i16
i32
i64
i128

u8
u16
u32
u64
u128

isize
usize
```

Examples:

```
let a: u32 = 100_u32;
let b: i64 = 500_i64;
let c: usize = 4096_usize;
let d: u8 = 0xFF_u8;
```

Digit separators are permitted:

```
let address: u64 = 0xFFFF_8000_0000_0000_u64;
```

The compiler MUST reject malformed separators and literals outside their declared representable ranges.

Integer negation is an operator, not part of the literal.

## **5.2 Floating-point literals**

Supported suffixes:

```
f16
f32
f64
f128
```

Examples:

```
let a: f32 = 3.14_f32;
let b: f64 = 0.125_f64;
let c: f128 = 1.0_f128;
```

Exponent notation:

```
let value: f64 = 1.25e10_f64;
```

Floating-point support and target-specific implementation requirements will be defined in TTH-003 and TTH-013.

## **5.3 Boolean literals**

Boolean values have an intrinsic type of `bool`.

```
let enabled: bool = true;
let disabled: bool = false;
```

No other values may implicitly convert to `bool`.

## **5.4 Character literals**

Characters are Unicode scalar values.

```
let character: char = 'A'_char;
let newline: char = '\n'_char;
```

A character literal MUST represent exactly one Unicode scalar value.

## **5.5 String literals**

Tether has three initial string literal categories.

**UTF-8 string**

```
let message: str = "Hello"_str;
```

**Byte string**

```
let data: Bytes = b"\xFF\x00\x01"_bytes;
```

**C-compatible string**

```
let name: CStr = c"device0"_cstr;
```

C-compatible strings MUST:

- Use UTF-8 encoding.
- Contain no interior null bytes.
- Receive one terminating null byte.
- Have a statically known representation.

The compiler MUST reject invalid C-string literals.

The precise ownership and storage behavior of these literals belongs to TTH-005.

## **5.6 Escape sequences**

The initial escape sequences are:

| Escape    | Meaning               |
| --------- | --------------------- |
| `\\`      | Backslash             |
| `\"`      | Double quotation mark |
| `\'`      | Single quotation mark |
| `\n`      | Newline               |
| `\r`      | Carriage return       |
| `\t`      | Tab                   |
| `\0`      | Null byte             |
| `\xNN`    | Byte value            |
| `\u{...}` | Unicode scalar        |

Malformed escapes MUST be rejected.

## **5.7 Null values**

There is no universal untyped `null` literal.

A null raw pointer must be constructed with an explicitly typed operation:

```
let pointer: RawPtr<u8> =
    RawPtr::<u8>::null();
```

Optional values MUST use an explicitly typed option type.

This prevents ambiguity between absent values, null pointers, and uninitialized memory.

# **6. Operators and punctuation**

## **6.1 Arithmetic operators**

```
+
-
*
/
%
```

## **6.2 Comparison operators**

```
==
!=
<
<=
>
>=
```

Chained comparisons are prohibited.

For example:

```
if (a < b && b < c) {
    // Valid.
}
```

The following is invalid:

```
if (a < b < c) {
}
```

## **6.3 Logical operators**

```
&&
||
!
```

Logical operators operate exclusively on `bool`.

`&&` and `||` MUST use short-circuit evaluation.

Their exact evaluation semantics will be specified in TTH-007.

## **6.4 Bitwise operators**

```
&
|
^
~
<<
>>
```

These operate on compatible integer types.

## **6.5 Assignment operators**

Only simple assignment is included in the initial grammar:

```
=
```

Compound assignments such as `+=` and increment/decrement operators are deliberately excluded from revision 0.1.

This keeps reads and writes syntactically visible.

## **6.6 Other operators**

```
.
::
->
->
&
*
```

These include:

- Member access.
- Namespace qualification.
- Function return notation.
- Reference formation.
- Pointer operations.

The meaning of individual operators depends on TTH-003 and TTH-004.

# **7. Declaration grammar**

## **7.1 Variable declarations**

Tether has two local variable declarations.

`let` declares immutable bindings.

`var` declares mutable bindings.

Examples:

```
let page_size: usize = 4096_usize;

var page_count: usize = 0_usize;

page_count = page_count + 1_usize;
```

Every declaration MUST specify its type.

A `let` declaration MUST have an initializer.

A `var` declaration MAY be uninitialized, but the compiler MUST establish definite initialization before every read.

Example:

```
var result: u32;

if (condition) {
    result = 10_u32;
} else {
    result = 20_u32;
}

use_result(result);
```

Reading `result` before both branches establish initialization is illegal.

## **7.2 Constants**

Constants MUST have an explicit type and initializer.

```
pub const MAX_THREADS: usize = 256_usize;

const PAGE_ALIGNMENT: usize = 4096_usize;
```

Constants are immutable and MUST be evaluable under the compile-time rules of TTH-017.

## **7.3 Static declarations**

Static declarations represent storage with program-level lifetime.

```
static KERNEL_VERSION: u32 = 1_u32;
```

Mutable statics require explicit `mut`:

```
static mut INTERRUPT_COUNT: u64 = 0_u64;
```

Access to mutable global state must follow the safety rules in TTH-004, TTH-008, and TTH-010.

## **7.4 Type aliases**

```
type PhysicalAddress = u64;

type VirtualAddress = u64;

type ProcessId = u32;
```

Aliases do not create new nominal types.

Nominal type declarations will be handled separately in TTH-003.

## **7.5 Structures**

```
pub struct PageDescriptor {
    physical_address: u64,
    permissions: u32,
    flags: u32,
}
```

Every field MUST have an explicit type.

Fields MUST be explicitly initialized when constructing a value.

No implicit field initialization or default construction is permitted.

Example:

```
let page: PageDescriptor = PageDescriptor {
    physical_address: 0x1000_u64,
    permissions: 3_u32,
    flags: 0_u32,
};
```

Field shorthand is prohibited in revision 0.1.

## **7.6 Enumerations**

```
enum MemoryState {
    Uninitialized,
    Reserved,
    Available,
    Allocated,
}
```

Enumeration values MUST be explicitly named.

Where numerical representation is required, the representation and discriminants must be explicitly specified through the representation facilities defined in TTH-003 and TTH-012.

## **7.7 Unions**

Unions MAY be declared:

```
union RegisterValue {
    integer: u64,
    floating: f64,
}
```

Union access requires the appropriate safety rules.

The grammar does not grant permission to reinterpret inactive members safely.

## **7.8 Traits and implementations**

Traits define explicitly declared interfaces.

```
trait Allocator {
    fn allocate(
        self: &mut Self,
        size: usize,
        alignment: usize
    ) -> Result<RawPtr<u8>, AllocationError>
    effects {
        memory_write,
        allocation
    };
}
```

Implementations:

```
impl SystemAllocator {
    fn release(
        self: &mut Self,
        address: RawPtr<u8>
    ) -> Result<(), AllocationError>
    effects {
        memory_write,
        deallocation
    }
    {
        return Ok(());
    }
}
```

This syntax uses an explicit receiver parameter. Tether will not silently insert or infer a receiver borrow.

Trait coherence, generic constraints, and dispatch rules belong to TTH-003.

# **8. Functions**

## **8.1 Function declaration**

All functions MUST explicitly declare:

- Function name.
- Parameter names.
- Parameter types.
- Return type.
- Effects.
- Body or external declaration.

Example:

```
pub fn add(
    left: u32,
    right: u32
) -> Result<u32, ArithmeticError>
effects {
    memory_read
}
{
    return left.checked_add(right);
}
```

Even functions with no return value must specify `-> ()`.

Even functions with no effects must explicitly declare:

```
effects {}
```

There are no implicit effect signatures.

## **8.2 Parameter declarations**

```
fn process(
    buffer: &mut Buffer,
    count: usize,
    enabled: bool
) -> Result<(), ProcessError>
effects {
    memory_read,
    memory_write
}
{
    return Ok(());
}
```

Parameter types MUST be explicit.

Parameter defaults are prohibited.

## **8.3 Function return**

Every return must use `return`.

```
fn get_count() -> usize
effects {}
{
    return 100_usize;
}
```

Implicit return through the final expression is prohibited.

This prevents the function's return behavior from depending on whether the final expression happens to be present.

## **8.4 Generic functions**

Generic parameters MUST be declared explicitly.

```
fn identity<T>(
    value: T
) -> T
effects {}
{
    return value;
}
```

Generic arguments MUST be supplied explicitly at call sites.

```
let value: u32 = identity::<u32>(42_u32);
```

There is no generic argument inference.

## **8.5 Function contracts**

Contracts appear between the effect declaration and the function body.

```
fn divide(
    numerator: i64,
    denominator: i64
) -> Result<i64, DivisionError>
effects {}
requires denominator != 0_i64;
{
    return Ok(numerator / denominator);
}
```

Supported contract clauses:

```
requires
ensures
reads
modifies
decreases
```

Contract expressions MUST be syntactically distinguishable from executable statements.

Their semantic interpretation is defined in TTH-006.

# **9. Control flow**

## **9.1 Conditional statements**

Parentheses around conditional expressions are mandatory.

```
if (enabled) {
    initialize();
} else {
    shutdown();
}
```

Conditions MUST evaluate to `bool`.

No implicit truthiness is permitted.

## **9.2 While loops**

```
while (counter < limit) {
    counter = counter + 1_usize;
}
```

Loops MAY have invariants and termination declarations:

```
while (counter < limit)
invariant counter <= limit;
decreases limit - counter;
{
    counter = counter + 1_usize;
}
```

## **9.3 Infinite loops**

```
loop {
    poll_devices();
}
```

An infinite loop is an explicit control-flow construct.

Termination behavior must be addressed separately by the verifier when termination proofs are requested.

## **9.4 Break and continue**

```
while (true) {
    if (finished) {
        break;
    }

    if (should_skip) {
        continue;
    }

    process();
}
```

## **9.5 Match statements**

Tether supports exhaustive pattern matching.

```
match state {
    MemoryState::Uninitialized => {
        initialize_memory();
    }

    MemoryState::Reserved => {
        reserve_memory();
    }

    MemoryState::Available => {
        allocate_memory();
    }

    MemoryState::Allocated => {
        use_memory();
    }
}
```

Patterns MUST be checked for exhaustiveness.

Wildcard patterns are permitted, but SHOULD be avoided in safety-critical code when an explicit enumeration of possible states is more appropriate.

No implicit fallthrough is permitted.

## **9.6 Explicit ownership transfer**

Ownership transfers use `move`.

```
let destination: OwnedBuffer =
    move source;
```

The original binding becomes unavailable for ordinary use after the move, subject to the rules in TTH-004.

There is no implicit copy of a non-copyable owned value.

# **10. Resource cleanup**

Tether provides `defer` for explicitly registering cleanup operations.

```
let resource: Resource =
    acquire_resource()?;

defer release_resource(resource);
```

The cleanup operation MUST execute when the enclosing scope exits through applicable control-flow paths.

The compiler MUST verify that cleanup does not cause invalid ownership use.

`drop` explicitly destroys or releases an owned value:

```
drop(resource);
```

A cleanup operation MUST NOT silently be duplicated.

Detailed cleanup ordering and exception-free unwinding behavior will be specified in TTH-005 and TTH-009.

# **11. Unsafe and external declarations**

## **11.1 Unsafe blocks**

```
unsafe {
    let value: u32 = pointer.read();
}
```

Unsafe operations MUST be syntactically enclosed by an unsafe context.

The language MUST NOT allow an unsafe operation to become safe merely because it occurs inside an ordinary function.

## **11.2 External functions**

External declarations use explicit ABI notation.

```
extern "C" {
    fn device_initialize(
        identifier: u32
    ) -> i32
    effects {
        io_write,
        memory_write
    };
}
```

An external declaration MUST specify its calling convention.

C interoperability will use the C ABI as its stable baseline.

Native Rust ABI compatibility is not promised.

## **11.3 Attributes**

Attributes use the `@` prefix.

Examples:

```
@repr(C)
pub struct DeviceDescriptor {
    identifier: u32,
    address: u64,
}
```

```
@align(16_usize)
struct CacheLine {
    value: u64,
}
```

Attributes may modify declarations but MUST NOT silently change ownership semantics or waive safety guarantees.

Unknown mandatory attributes MUST cause compilation failure.

# **12. Expressions and precedence**

The following table establishes expression parsing precedence.

Higher precedence binds more tightly.

\| Priority | Operators | Associativity |\
\|---:|---|---|\
\| 1 | Function calls, indexing, member access, qualification | Left |\
\| 2 | Unary `!`, `~`, `-`, `*`, `&` | Right |\
\| 3 | `as` | Left |\
\| 4 | `*`, `/`, `%` | Left |\
\| 5 | `+`, `-` | Left |\
\| 6 | `<<`, `>>` | Left |\
\| 7 | `<`, `<=`, `>`, `>=` | Non-associative |\
\| 8 | `==`, `!=` | Non-associative |\
\| 9 | `&` | Left |\
\| 10 | `^` | Left |\
\| 11 | `|` | Left |\
\| 12 | `&&` | Left |\
\| 13 | `||` | Left |

Assignment is a statement, not an expression.

Nested expressions SHOULD use parentheses when their intended grouping is not immediately obvious.

## **12.1 Function calls**

```
initialize_memory();
```

Generic function calls:

```
allocate::<u8>(4096_usize);
```

Generic parameters MUST appear explicitly.

## **12.2 Field access**

```
let address: u64 = page.physical_address;
```

Field access MUST NOT implicitly dereference pointers or acquire borrows.

## **12.3 Indexing**

```
let byte: u8 = buffer[index];
```

Bounds behavior is governed by TTH-003 and TTH-005.

The compiler MAY eliminate runtime checks when it can establish their safety statically.

## **12.4 Cast expressions**

```
let value: u64 = input as u64;
```

The `as` operator is an explicit conversion form.

However, it does not automatically make narrowing conversions safe. TTH-003 will define which cast categories are permitted and which require checked conversion operations.

# **13. Formal grammar**

The following EBNF describes the initial Tether 0.1 grammar.

It is intended as the normative parser foundation. Semantic restrictions remain additional compiler obligations.

## **13.1 Grammar notation**

- `=` means definition.
- `|` means alternative.
- `{ X }` means zero or more repetitions.
- `[ X ]` means optional.
- `(* ... *)` represents grammar commentary.

## **13.2 Compilation unit**

```
compilation_unit =
    [ module_declaration ],
    { import_declaration },
    { top_level_declaration } ;

module_declaration =
    "module", module_path, ";" ;

import_declaration =
    "import", module_path, ";" ;

module_path =
    identifier, { "::", identifier } ;
```

## **13.3 Top-level declarations**

```
top_level_declaration =
    { attribute },
    [ visibility ],
    (
        function_declaration
      | struct_declaration
      | enum_declaration
      | union_declaration
      | trait_declaration
      | implementation_declaration
      | type_alias_declaration
      | constant_declaration
      | static_declaration
      | external_block
    ) ;

visibility =
    "pub" ;

attribute =
    "@", identifier, [ "(", attribute_arguments, ")" ] ;

attribute_arguments =
    expression, { ",", expression }, [ "," ] ;
```

## **13.4 Functions**

```
function_declaration =
    "fn", identifier,
    [ generic_parameters ],
    "(", [ parameter_list ], ")",
    "->", type,
    effect_declaration,
    { contract_clause },
    ( block | ";" ) ;

parameter_list =
    parameter, { ",", parameter }, [ "," ] ;

parameter =
    identifier, ":", type ;

effect_declaration =
    "effects", "{",
    [ effect_list ],
    "}" ;

effect_list =
    identifier, { ",", identifier }, [ "," ] ;

contract_clause =
      "requires", expression, ";"
    | "ensures", expression, ";"
    | "reads", "{", [ path_list ], "}", ";"
    | "modifies", "{", [ path_list ], "}", ";"
    | "decreases", expression, ";" ;
```

## **13.5 Generic declarations**

```
generic_parameters =
    "<", generic_parameter,
    { ",", generic_parameter },
    [ "," ], ">" ;

generic_parameter =
      type_parameter
    | lifetime_parameter
    | const_parameter ;

type_parameter =
    identifier, [ ":", trait_bounds ] ;

lifetime_parameter =
    lifetime ;

const_parameter =
    "const", identifier, ":", type ;

trait_bounds =
    trait_path, { "+", trait_path } ;
```

## **13.6 Structures and related types**

```
struct_declaration =
    "struct", identifier,
    [ generic_parameters ],
    (
        ";"
      | "{", [ field_list ], "}"
    ) ;

field_list =
    field_declaration, { ",", field_declaration }, [ "," ] ;

field_declaration =
    { attribute },
    [ visibility ],
    identifier, ":", type ;

enum_declaration =
    "enum", identifier,
    [ generic_parameters ],
    "{", [ variant_list ], "}" ;

variant_list =
    enum_variant, { ",", enum_variant }, [ "," ] ;

enum_variant =
    identifier,
    [ "(", type_list, ")" ] ;

union_declaration =
    "union", identifier,
    [ generic_parameters ],
    "{", field_list, "}" ;

type_alias_declaration =
    "type", identifier,
    [ generic_parameters ],
    "=", type, ";" ;

constant_declaration =
    "const", identifier, ":", type,
    "=", expression, ";" ;

static_declaration =
    "static", [ "mut" ],
    identifier, ":", type,
    "=", expression, ";" ;
```

## **13.7 Traits and implementations**

```
trait_declaration =
    "trait", identifier,
    [ generic_parameters ],
    "{", { function_declaration }, "}" ;

implementation_declaration =
    "impl", [ generic_parameters ],
    type,
    [ "where", trait_bounds ],
    "{", { function_declaration }, "}" ;
```

Trait implementation syntax and associated-type facilities will be expanded in TTH-003.

## **13.8 External declarations**

```
external_block =
    "extern", string_token,
    "{", { external_function }, "}" ;

external_function =
    { attribute },
    "fn", identifier,
    [ generic_parameters ],
    "(", [ parameter_list ], ")",
    "->", type,
    effect_declaration,
    ";" ;
```

External generic functions will be subject to additional ABI restrictions.

## **13.9 Types**

```
type =
      primitive_type
    | type_path
    | reference_type
    | raw_pointer_type
    | array_type
    | slice_type
    | tuple_type
    | function_type
    | dynamic_type
    | unit_type
    | never_type ;

reference_type =
    "&", lifetime, [ "mut" ], type ;

raw_pointer_type =
      "*const", type
    | "*mut", type ;

array_type =
    "[", type, ";", integer_literal, "]" ;

slice_type =
    "[", type, "]" ;

tuple_type =
    "(", type, ",", type, { ",", type }, [ "," ], ")" ;

function_type =
    "fn", "(", [ type_list ], ")",
    "->", type,
    effect_declaration ;

dynamic_type =
    "dyn", trait_path ;

unit_type =
    "(", ")" ;

never_type =
    "!" ;

type_list =
    type, { ",", type }, [ "," ] ;
```

## **13.10 Blocks and statements**

```
block =
    "{", { statement }, "}" ;

statement =
      variable_declaration
    | constant_declaration
    | assignment_statement
    | expression_statement
    | return_statement
    | if_statement
    | while_statement
    | loop_statement
    | match_statement
    | break_statement
    | continue_statement
    | unsafe_statement
    | defer_statement
    | drop_statement
    | assert_statement
    | assume_statement ;

variable_declaration =
      "let", identifier, ":", type,
      "=", expression, ";"
    | "var", identifier, ":", type,
      [ "=", expression ], ";" ;

assignment_statement =
    expression, "=", expression, ";" ;

expression_statement =
    expression, ";" ;

return_statement =
    "return", expression, ";" ;

break_statement =
    "break", ";" ;

continue_statement =
    "continue", ";" ;

unsafe_statement =
    "unsafe", block ;

defer_statement =
    "defer", expression, ";" ;

drop_statement =
    "drop", "(", expression, ")", ";" ;

assert_statement =
    "assert", expression, ";" ;

assume_statement =
    "assume", expression, ";" ;
```

## **13.11 Control-flow grammar**

```
if_statement =
    "if", "(", expression, ")",
    block,
    [ "else", ( block | if_statement ) ] ;

while_statement =
    "while", "(", expression, ")",
    { loop_contract },
    block ;

loop_statement =
    "loop",
    { loop_contract },
    block ;

loop_contract =
      "invariant", expression, ";"
    | "decreases", expression, ";" ;

match_statement =
    "match", expression,
    "{", match_arm, { match_arm }, "}" ;

match_arm =
    pattern, "=>", block ;

pattern =
      "_"
    | literal
    | path
    | path, "(", [ pattern_list ], ")" ;

pattern_list =
    pattern, { ",", pattern }, [ "," ] ;
```

## **13.12 Expressions**

```
expression =
    logical_or_expression ;

logical_or_expression =
    logical_and_expression,
    { "||", logical_and_expression } ;

logical_and_expression =
    bitwise_or_expression,
    { "&&", bitwise_or_expression } ;

bitwise_or_expression =
    bitwise_xor_expression,
    { "|", bitwise_xor_expression } ;

bitwise_xor_expression =
    bitwise_and_expression,
    { "^", bitwise_and_expression } ;

bitwise_and_expression =
    equality_expression,
    { "&", equality_expression } ;

equality_expression =
    relational_expression,
    { ("==" | "!="), relational_expression } ;

relational_expression =
    shift_expression,
    [ ("<" | "<=" | ">" | ">="), shift_expression ] ;

shift_expression =
    additive_expression,
    { ("<<" | ">>"), additive_expression } ;

additive_expression =
    multiplicative_expression,
    { ("+" | "-"), multiplicative_expression } ;

multiplicative_expression =
    cast_expression,
    { ("*" | "/" | "%"), cast_expression } ;

cast_expression =
    unary_expression,
    { "as", type } ;

unary_expression =
      { unary_operator }, postfix_expression ;

unary_operator =
      "-"
    | "!"
    | "~"
    | "*"
    | "&"
    | "&", "mut"
    | "move" ;

postfix_expression =
    primary_expression,
    { postfix_suffix } ;

postfix_suffix =
      "(", [ argument_list ], ")"
    | "[", expression, "]"
    | ".", identifier
    | "::", generic_arguments ;

argument_list =
    expression, { ",", expression }, [ "," ] ;
```

## **13.13 Primary expressions**

```
primary_expression =
      literal
    | identifier
    | path
    | struct_expression
    | tuple_expression
    | array_expression
    | parenthesized_expression ;

struct_expression =
    type_path,
    "{", field_initializer_list, "}" ;

field_initializer_list =
    field_initializer,
    { ",", field_initializer },
    [ "," ] ;

field_initializer =
    identifier, ":", expression ;

tuple_expression =
    "(", expression, ",",
    expression, { ",", expression }, [ "," ], ")" ;

array_expression =
    "[", expression, { ",", expression }, [ "," ], "]" ;

parenthesized_expression =
    "(", expression, ")" ;
```

## **13.14 Paths and generic arguments**

```
path =
    identifier,
    { "::", identifier } ;

type_path =
    path, [ generic_arguments ] ;

trait_path =
    type_path ;

generic_arguments =
    "::", "<",
    generic_argument,
    { ",", generic_argument },
    [ "," ],
    ">" ;

generic_argument =
      type
    | lifetime
    | expression ;
```

## **13.15 Lexical terminals**

```
identifier =
    identifier_start, { identifier_continue } ;

identifier_start =
      "A".."Z"
    | "a".."z"
    | "_" ;

identifier_continue =
      identifier_start
    | "0".."9" ;

lifetime =
    "'", identifier ;

integer_literal =
    integer_digits, integer_suffix ;

integer_suffix =
      "i8" | "i16" | "i32" | "i64" | "i128"
    | "u8" | "u16" | "u32" | "u64" | "u128"
    | "isize" | "usize" ;

literal =
      integer_literal
    | floating_literal
    | boolean_literal
    | character_literal
    | string_literal
    | byte_string_literal
    | c_string_literal ;

boolean_literal =
      "true"
    | "false" ;
```

The lexer defines the precise numeric and string token boundaries. The EBNF is supplemented by the lexical restrictions in Sections 3–5.

# **14. Explicitly prohibited syntax**

The following features are excluded from Tether 0.1.

| Feature                         | Reason                                      |
| ------------------------------- | ------------------------------------------- |
| Implicit type inference         | Violates Tether's explicit-type requirement |
| Implicit numeric conversions    | Conceals representation changes             |
| Implicit heap allocation        | Conceals resource consumption               |
| Implicit ownership transfers    | Conceals lifetime changes                   |
| Implicit function returns       | Conceals control flow                       |
| Implicit receiver borrowing     | Conceals aliasing behavior                  |
| Implicit pointer dereferencing  | Conceals memory access                      |
| Truthy/falsy conditions         | Weakens type clarity                        |
| Compound assignment             | Conceals read-modify-write operations       |
| Implicit default initialization | Conceals initialization state               |
| C-style casts                   | Ambiguous conversion semantics              |
| Implicit dynamic dispatch       | Conceals execution costs                    |
| Macro-based token substitution  | Complicates initial grammar and diagnostics |

These exclusions are deliberate. Future changes require an explicit specification revision.

# **15. Parser architecture requirements**

The Tether compiler MUST implement a parser that supports:

- Deterministic parsing.
- Complete source-position tracking.
- Explicit precedence and associativity.
- Reliable error recovery.
- Structured syntax-tree generation.
- Documentation preservation.
- Attribute preservation.
- Precise syntax diagnostics.

## **15.1 Syntax tree**

The parser MUST produce a typed-independent syntax representation.

The syntax representation must preserve:

- All declarations.
- All type annotations.
- All attributes.
- All source-level operators.
- All explicit control-flow constructs.
- All contract clauses.
- All ownership-related syntax.
- All unsafe blocks.
- Original source locations.

The parser MUST NOT discard information required by subsequent semantic analysis.

This also gives us a clean foundation for a lossless syntax tree rather than forcing later compiler stages to reconstruct source information.

## **15.2 Error recovery**

The parser SHOULD recover from local syntax errors when possible.

However, error recovery MUST NOT produce a successful compilation result from malformed source.

Recovered syntax nodes must retain an explicit invalid or erroneous status.

A compiler MUST NOT silently substitute valid-looking defaults for missing declarations or types.

## **15.3 Diagnostics**

Diagnostics must identify:

1. The exact source location.
2. The grammatical rule violated.
3. The offending token.
4. The expected construct.
5. A possible correction where one can be established reliably.

Example:

```
TTH-E002-001: Missing explicit type annotation.

File: kernel/memory.tth
Line: 18
Column: 9

Found:
    let page_size = 4096_u64;

Expected:
    let page_size: u64 = 4096_u64;

Reason:
    Tether does not support type inference.
```

# **16. Conformance requirements**

A Tether 0.1 compiler MUST satisfy the following tests.

| ID      | Test                                             | Expected result                                   |
| ------- | ------------------------------------------------ | ------------------------------------------------- |
| LEX-001 | Valid ASCII identifier                           | Accept                                            |
| LEX-002 | Unicode identifier                               | Reject                                            |
| LEX-003 | Valid nested block comment                       | Accept                                            |
| LEX-004 | Malformed escape sequence                        | Reject                                            |
| LEX-005 | Unsuffixed integer literal                       | Reject                                            |
| LEX-006 | Out-of-range integer literal                     | Reject                                            |
| PAR-001 | Missing declaration type                         | Reject                                            |
| PAR-002 | Missing function return type                     | Reject                                            |
| PAR-003 | Missing effect declaration                       | Reject                                            |
| PAR-004 | Missing function return statement where required | Semantic rejection                                |
| PAR-005 | Invalid operator grouping                        | Reject or correctly parse according to precedence |
| PAR-006 | Missing statement semicolon                      | Reject                                            |
| PAR-007 | Missing block braces                             | Reject                                            |
| PAR-008 | Incomplete match syntax                          | Reject                                            |
| PAR-009 | Invalid generic argument syntax                  | Reject                                            |
| PAR-010 | Invalid attribute syntax                         | Reject                                            |
| SYN-001 | Invalid ownership transfer                       | Semantic rejection                                |
| SYN-002 | Uninitialized variable read                      | Semantic rejection                                |
| SYN-003 | Invalid unsafe operation                         | Semantic rejection                                |

The compiler must also have:

- Lexer unit tests.
- Parser unit tests.
- Grammar conformance tests.
- Malformed-input tests.
- Fuzz testing.
- Differential tests against an independent grammar implementation.
- Regression tests for every accepted parser bug fix.

# **17. Open design questions**

TTH-002 establishes the initial grammar, but several issues deserve dedicated decisions before we freeze it.

| ID             | Open question                                    | Importance |
| -------------- | ------------------------------------------------ | ---------- |
| TTH-002-OQ-001 | Exact syntax for modules and visibility          | High       |
| TTH-002-OQ-002 | Explicit lifetime syntax and elision prohibition | Critical   |
| TTH-002-OQ-003 | Struct and enum constructor semantics            | High       |
| TTH-002-OQ-004 | Pattern matching and binding syntax              | High       |
| TTH-002-OQ-005 | Error propagation syntax                         | High       |
| TTH-002-OQ-006 | Compile-time evaluation syntax                   | High       |
| TTH-002-OQ-007 | Attribute namespace and validation rules         | Medium     |
| TTH-002-OQ-008 | Function and trait method syntax                 | High       |
| TTH-002-OQ-009 | Macro and metaprogramming policy                 | High       |
| TTH-002-OQ-010 | Operator overloading policy                      | High       |

My recommendation is to keep macros out of the initial language until the semantic and type systems are well established.

Metaprogramming is powerful, but an unrestricted macro system could undermine the very explicitness we are trying to establish.

# **18. Final specification requirements**

TTH-002 establishes the following permanent design commitments:

## **TTH-002 architectural commitments**

Established

1. UTF-8 source encoding with ASCII-only identifiers.
2. Explicit variable and parameter types.
3. No type inference.
4. Explicit function return types.
5. Mandatory function effect declarations.
6. Explicit numeric literal suffixes.
7. Explicit control-flow blocks.
8. Explicit ownership-transfer syntax.
9. Explicit external ABI declarations.
10. Explicit unsafe blocks.
11. Explicit resource cleanup registration.
12. Machine-readable grammar and conformance requirements.
13. Source-preserving syntax representation.
14. No implicit allocation or initialization syntax.

**Design status:** TTH-002 Revision 0.1 established as the foundational grammar proposal. The listed open questions remain unresolved and must not be treated as finalized semantics.

## **Next specification**

**TTH-003: Type System, Type Equivalence, Generics, and Type Safety**

This is where we need to get particularly rigorous.

I recommend dividing it into:

1. Primitive type definitions and representation.
2. Signed and unsigned integer semantics.
3. Floating-point semantics.
4. Structural versus nominal typing.
5. Type equivalence and compatibility.
6. Generic type systems.
7. Trait constraints and coherence.
8. Array, slice, tuple, and aggregate types.
9. Function types and calling conventions.
10. Type conversions and reinterpretation.
11. Nullability and optional types.
12. Uninitialized and partially initialized types.
13. Type-level constants.
14. Compile-time type validation.
15. LLVM type lowering and representation guarantees.

The most consequential decision will be **nominal versus structural typing**, especially for hardware registers, physical addresses, virtual addresses, file descriptors, and other values that may share an underlying integer representation but must never be accidentally interchangeable.

# **TTH-003: Type System and Type Inference**



Foundational specification

Revision 0.1

Design proposal



**Project:** Tether\
**Specification:** TTH-003\
**Subject:** Type Systems, Type Equivalence, Generics, Type Safety, and Representation\
**Dependencies:** TTH-001, TTH-002, TTH-004, TTH-005, TTH-006\
**Backend:** LLVM

## **1. Purpose**

TTH-003 establishes the complete type-system foundation of Tether.

The type system must guarantee that values are used according to their declared representations, permitted operations, ownership rules, and lifetime constraints.

The primary design objectives are:

1. Strong static typing.
2. Absolutely no type inference.
3. Nominal typing by default.
4. Explicit type conversions.
5. Explicit pointer and reference semantics.
6. Strict separation of logically different types.
7. Statically checked generic programming.
8. Predictable memory representation.
9. Compatibility with C and controlled Rust interoperability.
10. Native machine-code performance without mandatory runtime type machinery.

An important design decision:

**Tether will use nominal typing as its primary type identity model, with explicitly defined structural types where structural equivalence is appropriate.**

For example, a physical address and a virtual address might both use 64-bit unsigned integers internally, but they must not be interchangeable.

That distinction is particularly important in operating systems. A compiler should not allow a physical address to accidentally be passed to a function expecting a virtual address simply because both happen to occupy eight bytes.

# **2. Foundational type-system principles**

The following requirements are normative.

| ID       | Requirement                   | Rule                                                 |
| -------- | ----------------------------- | ---------------------------------------------------- |
| TYPE-001 | Static typing                 | Every value has a compile-time type                  |
| TYPE-002 | No inference                  | Every declaration specifies its type                 |
| TYPE-003 | Nominal identity              | Declared nominal types have unique identities        |
| TYPE-004 | Explicit conversion           | No implicit type conversion                          |
| TYPE-005 | Explicit generic arguments    | No generic argument inference                        |
| TYPE-006 | Strict compatibility          | Incompatible types cannot be assigned or substituted |
| TYPE-007 | Null safety                   | No implicit nullable references                      |
| TYPE-008 | Pointer safety                | Raw pointer operations require unsafe authorization  |
| TYPE-009 | Representation safety         | Type representation is defined by specification      |
| TYPE-010 | No implicit dispatch          | Dynamic dispatch must be explicitly requested        |
| TYPE-011 | No implicit initialization    | Initialization must be explicit                      |
| TYPE-012 | No implicit ownership changes | Ownership rules must be preserved                    |

## **2.1 No type inference**

Tether shall not perform source-level type inference.

This prohibition applies to:

- Local variables.
- Global variables.
- Function parameters.
- Function return types.
- Generic arguments.
- Constant generic arguments.
- Struct fields.
- Closure parameters, should closures be introduced.
- Numeric literals.
- Imported declarations.
- Function pointers.

Valid:

```
let counter: u64 = 0_u64;

let enabled: bool = true;

let address: PhysicalAddress =
    PhysicalAddress::new(0x1000_u64);
```

Invalid:

```
let counter = 0_u64;

let enabled = true;
```

There shall be no `auto`, `var`-without-type, inferred return type, or implicit default type.

`var` continues to indicate mutability, not type inference.

## **2.2 Compiler analysis is not type inference**

The prohibition does not prevent the compiler from performing:

- Type equivalence checking.
- Generic constraint verification.
- Lifetime analysis.
- Alias analysis.
- Constant propagation.
- Value-range analysis.
- Dead-code elimination.
- Escape analysis.
- Register allocation.
- Static bounds analysis.
- Interprocedural analysis.

These analyses operate on already declared types.

The distinction is important: **Tether prohibits inferring what a programmer intended to declare, not analyzing the consequences of what they actually declared.**

## **2.3 No implicit subtyping**

Tether shall have no general-purpose implicit subtyping system.

A value of type `Derived` cannot automatically become a value of type `Base`.

A type implementing a trait does not automatically become a trait object.

A reference with one lifetime cannot silently acquire another lifetime.

Any permitted conversion between distinct types must have a specified conversion operation.

# **3. Type classification**

Tether types are divided into the following categories.

**Primitive types**

Integers, floating-point values, booleans, characters, and architecture-dependent integer types.

**Nominal types**

Structures, enumerations, unions, newtypes, and explicitly declared interfaces.

**Composite types**

Arrays, slices, tuples, and other explicitly constructed aggregates.

**Reference types**

Shared references, exclusive mutable references, and explicitly scoped references.

**Pointer types**

Raw immutable and mutable pointers, function pointers, and hardware addresses.

**Generic types**

Types parameterized by explicitly supplied type, lifetime, and constant arguments.

**Special types**

Unit, never, optional, result, and dynamically dispatched trait types.

Each category has separate rules for equivalence, representation, validity, and permitted operations.

# **4. Primitive types**

## **4.1 Integer types**

Tether defines the following signed integer types:

| Type   | Width    | Range                             |
| ------ | -------- | --------------------------------- |
| `i8`   | 8 bits   | -128 to 127                       |
| `i16`  | 16 bits  | \\(-2^{15}\\) to \\(2^{15}-1\\)   |
| `i32`  | 32 bits  | \\(-2^{31}\\) to \\(2^{31}-1\\)   |
| `i64`  | 64 bits  | \\(-2^{63}\\) to \\(2^{63}-1\\)   |
| `i128` | 128 bits | \\(-2^{127}\\) to \\(2^{127}-1\\) |

Unsigned integer types:

| Type   | Width    | Range                |
| ------ | -------- | -------------------- |
| `u8`   | 8 bits   | 0 to \\(2^8-1\\)     |
| `u16`  | 16 bits  | 0 to \\(2^{16}-1\\)  |
| `u32`  | 32 bits  | 0 to \\(2^{32}-1\\)  |
| `u64`  | 64 bits  | 0 to \\(2^{64}-1\\)  |
| `u128` | 128 bits | 0 to \\(2^{128}-1\\) |

All signed integers MUST use two's-complement representation.

All integer widths are fixed independently of the target architecture, except `isize` and `usize`.

### **4.1.1 Arithmetic semantics**

Integer operations must never produce LLVM poison or undefined behavior as a consequence of safe Tether code.

The following operations are distinguished:

| Operation             | Semantics                                              |
| --------------------- | ------------------------------------------------------ |
| Checked arithmetic    | Returns an explicitly represented failure result       |
| Wrapping arithmetic   | Performs modular arithmetic                            |
| Saturating arithmetic | Clamps to the destination range                        |
| Ordinary arithmetic   | Performs overflow checking with a defined failure path |

Illustrative operations:

```
let result: Option<u32> =
    left.checked_add(right);

let wrapped: u32 =
    left.wrapping_add(right);

let saturated: u32 =
    left.saturating_add(right);
```

The ordinary arithmetic operators must not silently wrap.

Overflow behavior, failure propagation, and runtime handling will be formally specified in TTH-009.

### **4.1.2 Signedness**

Signed and unsigned integers are incompatible types.

The compiler MUST reject:

```
let a: i32 = 10_i32;
let b: u32 = a;
```

A programmer must explicitly convert the value.

## **4.2 Architecture-dependent integer types**

Tether provides:

```
usize
isize
```

Their widths correspond to the target's native pointer width.

For example:

| Target pointer width | `usize` | `isize` |
| -------------------- | ------- | ------- |
| 32-bit               | 32 bits | 32 bits |
| 64-bit               | 64 bits | 64 bits |

These types are intended for:

- Memory sizes.
- Array indexing.
- Object sizes.
- Pointer displacement calculations.
- Target-dependent machine interfaces.

They MUST NOT be treated as universally stable cross-architecture binary types.

A program's `usize` representation is determined by its compilation target.

For cross-platform file formats and network protocols, fixed-width types MUST be used.

## **4.3 Boolean type**

Tether provides:

```
bool
```

Its only valid logical values are:

```
true
false
```

A boolean is not an integer.

The following is prohibited:

```
let enabled: bool = 1_u8;
```

Boolean operations are defined separately from bitwise integer operations.

Its in-memory representation is target-defined unless an external ABI representation is explicitly requested.

The compiler MUST maintain the invariant that a valid Tether boolean contains exactly one of its two permitted values.

## **4.4 Floating-point types**

Tether initially provides:

| Type   | Format             | Width    |
| ------ | ------------------ | -------- |
| `f16`  | IEEE 754 binary16  | 16 bits  |
| `f32`  | IEEE 754 binary32  | 32 bits  |
| `f64`  | IEEE 754 binary64  | 64 bits  |
| `f128` | IEEE 754 binary128 | 128 bits |

The language semantics shall specify:

- Signed zero.
- Positive and negative infinity.
- NaN.
- Subnormal numbers.
- Rounding behavior.
- Overflow.
- Underflow.
- Floating-point comparisons.
- Conversion behavior.

Default floating-point evaluation MUST NOT permit optimizations that change IEEE-prescribed observable behavior.

In particular, the compiler MUST NOT assume that floating-point operations are associative.

Reassociation and other relaxed floating-point transformations require an explicit opt-in facility.

Hardware support is not mandatory for every format on every target. The compiler may use software implementations where necessary, without changing the specified language semantics.

## **4.5 Character type**

```
char
```

Represents one valid Unicode scalar value.

It is not equivalent to `u8`, a UTF-8 byte, or a UTF-16 code unit.

Conversions between characters and numeric representations must be explicit.

## **4.6 Unit type**

```
()
```

Represents the absence of a meaningful return value.

It is not interchangeable with an integer zero or a null pointer.

## **4.7 Never type**

```
!
```

Represents computations that cannot produce a normal return value.

Examples include functions that terminate the process or enter a non-returning kernel halt operation.

A never-typed expression may occupy any expression position where its absence of a normal value is compatible with the surrounding control flow.

# **5. Nominal and structural typing**

This is one of the most important decisions in Tether.

## **5.1 Nominal typing by default**

Every declared structure, enumeration, union, and newtype has a unique nominal identity.

Two types are not equivalent merely because they have identical fields or underlying representations.

Example:

```
struct PhysicalAddress {
    value: u64,
}

struct VirtualAddress {
    value: u64,
}
```

Both structures contain a `u64`, but they are different types.

This is invalid:

```
let physical: PhysicalAddress =
    PhysicalAddress { value: 0x1000_u64 };

let virtual_address: VirtualAddress = physical;
```

The compiler MUST reject this assignment.

Explicit conversion functions are required.

## **5.2 Newtypes**

Tether shall support nominal wrappers around existing types.

Proposed syntax:

```
newtype ProcessId = u32;

newtype PhysicalAddress = u64;

newtype VirtualAddress = u64;

newtype FileDescriptor = i32;
```

Each newtype has an identity distinct from its underlying type.

Example:

```
let process: ProcessId = ProcessId::new(42_u32);
```

A newtype MUST NOT automatically inherit every operation of its underlying type.

Operations must be explicitly implemented or made available through approved language-level interfaces.

This provides strong semantic separation without requiring additional runtime metadata.

**Performance requirement:** A newtype with a transparent representation MUST compile to the same underlying representation when the relevant representation requirements are satisfied.

## **5.3 Type aliases**

Type aliases are transparent names for existing types.

```
type AddressInteger = u64;
type Counter = u64;
```

These declarations do not produce new nominal types.

Consequently:

```
let a: AddressInteger = 10_u64;
let b: u64 = a;
```

This is valid.

Newtypes are used when identity matters. Aliases are used when naming matters.

## **5.4 Structural equivalence**

Structural equivalence is permitted for a restricted set of built-in composite types.

| Type category   | Equivalence                                                   |
| --------------- | ------------------------------------------------------------- |
| Primitive types | Primitive identity                                            |
| Tuples          | Structural                                                    |
| Arrays          | Structural, including element type and length                 |
| References      | Structural, including lifetime, mutability, and referent type |
| Raw pointers    | Structural, including mutability and pointee type             |
| Function types  | Structural, including effects and ABI                         |
| Structures      | Nominal                                                       |
| Enumerations    | Nominal                                                       |
| Unions          | Nominal                                                       |
| Newtypes        | Nominal                                                       |
| Type aliases    | Transparent                                                   |

For example:

```
let first: (u32, bool) = (10_u32, true);

let second: (u32, bool) = first;
```

The two tuple types are structurally equivalent.

However:

```
struct First {
    value: u32,
}

struct Second {
    value: u32,
}
```

`First` and `Second` remain different types.

## **5.5 No automatic structural conversion**

Structural equivalence does not authorize implicit conversions between nominal types.

The compiler MUST NOT automatically:

- Convert a struct into a tuple.
- Convert one struct into another.
- Convert a newtype into its underlying type.
- Reinterpret an enumeration as an integer.
- Reinterpret a pointer as an integer.

Representation similarity is not type equivalence.

# **6. Type compatibility and assignment**

## **6.1 Exact assignment compatibility**

An assignment requires compatible types.

For ordinary value assignment:

\\[ T\_{\text{source}} \equiv T\_{\text{destination}} \\]

where \\(\equiv\\) denotes type equivalence under the rules of this specification.

Example:

```
let first: u64 = 100_u64;
var second: u64 = 0_u64;

second = first;
```

Valid.

The following is invalid:

```
let first: u64 = 100_u64;
var second: i64 = 0_i64;

second = first;
```

No implicit numeric conversion is allowed.

## **6.2 Function argument compatibility**

Every function argument MUST satisfy the declared parameter type.

```
fn initialize(
    address: PhysicalAddress
) -> Result<(), MemoryError>
effects {
    memory_write
}
{
    return Ok(());
}
```

The caller must provide exactly the required type.

There is no automatic numeric conversion, newtype unwrapping, pointer coercion, or implicit reference creation.

## **6.3 Explicit conversions**

Tether distinguishes four conversion classes.

| Conversion            | Purpose                                          |
| --------------------- | ------------------------------------------------ |
| Checked conversion    | Conversion that can fail                         |
| Lossless conversion   | Conversion that preserves the complete value     |
| Truncating conversion | Explicitly discards unrepresentable information  |
| Bit reinterpretation  | Changes the type interpretation of a bit pattern |

Illustrative examples:

```
let small: u8 =
    large.checked_cast::<u8>()?;

let wide: u64 =
    small.lossless_cast::<u64>();

let truncated: u8 =
    large.truncating_cast::<u8>();
```

Bit reinterpretation is separate:

```
let bits: u32 =
    float.bitcast::<u32>();
```

The compiler MUST verify that bit reinterpretation has a valid, specified representation relationship.

Pointer reinterpretation requires unsafe authorization.

The `as` operator introduced in TTH-002 shall be restricted to explicitly permitted conversion operations. It MUST NOT silently perform arbitrary narrowing, wrapping, or pointer reinterpretation.

## **6.4 No implicit boolean conversion**

Conditions require `bool`.

Valid:

```
if (count != 0_u64) {
    process();
}
```

Invalid:

```
if (count) {
    process();
}
```

No truthiness rules exist.

# **7. Reference and pointer types**

Tether distinguishes references from raw pointers.

They must never be treated as interchangeable.

## **7.1 Shared references**

Syntax:

```
&'a T
```

A shared reference provides immutable access to its referent.

Example:

```
fn inspect<'a>(
    buffer: &'a Buffer
) -> usize
effects {
    memory_read
}
{
    return buffer.length;
}
```

Shared references MUST NOT provide mutation through ordinary access.

## **7.2 Exclusive mutable references**

Syntax:

```
&'a mut T
```

An exclusive reference permits mutable access.

Example:

```
fn clear<'a>(
    buffer: &'a mut Buffer
) -> Result<(), BufferError>
effects {
    memory_write
}
{
    buffer.clear();
    return Ok(());
}
```

An exclusive reference must satisfy the exclusivity conditions enforced by TTH-004.

Two simultaneously usable mutable references to overlapping memory are prohibited.

## **7.3 Explicit lifetimes**

All reference types in function signatures MUST explicitly specify their lifetimes.

This includes:

- Parameters.
- Return values.
- Generic reference types.
- Trait method signatures.
- Function-pointer signatures.

Example:

```
fn select<'a>(
    first: &'a Buffer,
    second: &'a Buffer
) -> &'a Buffer
effects {}
{
    return first;
}
```

The function explicitly establishes the lifetime relationship.

Lifetime elision in public and private function signatures is prohibited.

Lifetime checking is mandatory even when formal theorem proving is disabled.

## **7.4 Lifetime parameters**

Lifetimes are compile-time parameters, not runtime values.

They MUST NOT generate runtime reference counters, lifetime tags, or ownership metadata solely by virtue of their existence.

Example:

```
struct BufferView<'a> {
    data: &'a [u8],
}
```

The compiler must enforce that the referenced data remains valid for the required lifetime.

## **7.5 Raw pointers**

Tether supports:

```
*const T
*mut T
```

Raw pointers:

- May be null.
- May be dangling.
- May be unaligned.
- May refer to hardware addresses.
- Do not carry ordinary borrow guarantees.
- Do not guarantee the validity of their referents.

Their dereference operations require an unsafe context.

Example:

```
unsafe {
    let value: u32 = pointer.read();
}
```

A raw pointer MUST NOT automatically become a reference.

Reference construction from a raw pointer requires an explicit unsafe operation with documented validity, alignment, initialization, and aliasing conditions.

## **7.6 Nullability**

There is no implicit nullability for references.

A reference is always non-null and valid for its declared lifetime.

Raw pointers may be null.

For values that may be absent, Tether uses an explicit optional type:

```
Option<*mut u8>
```

Similarly:

```
Option<PhysicalAddress>
```

This avoids conflating absence with a particular numeric value or pointer representation.

## **7.7 Pointer arithmetic**

Pointer arithmetic is restricted.

The language shall distinguish:

- Pointer offset calculation.
- Pointer dereferencing.
- Pointer comparison.
- Pointer-to-integer conversion.
- Integer-to-pointer conversion.

Pointer offset calculations must satisfy the relevant allocation and provenance requirements.

Arbitrary integer manipulation must not silently establish pointer validity.

The detailed memory provenance model belongs to TTH-005 and TTH-010.

# **8. Composite types**

## **8.1 Arrays**

Array types have a compile-time-known length.

```
let pages: [PageDescriptor; 128_usize];
```

An array has:

- A fixed element type.
- A fixed length.
- Contiguous element storage.
- No implicit heap allocation.
- A statically defined alignment requirement.

Array types are structurally equivalent only when both their element types and lengths match.

For example:

```
[u8; 16]
[u8; 32]
```

are different types.

## **8.2 Slices**

Slices represent a dynamically sized sequence of elements.

```
&'a [u8]
&'a mut [u8]
```

A slice is not an array.

It represents a view over existing storage.

A slice MUST NOT independently allocate memory.

An ordinary safe slice carries sufficient length information for bounds-checked indexing.

Its underlying representation is not generally a stable external ABI.

## **8.3 Tuples**

Tuples are structurally typed aggregates.

```
let entry: (u64, u32, bool) =
    (0x1000_u64, 4_u32, true);
```

Tuple members are accessed by explicit positional indices.

```
let address: u64 = entry.0;
```

Tuples MUST have explicitly declared component types.

## **8.4 Structures**

Structures are nominally typed.

```
struct ThreadDescriptor {
    identifier: u64,
    stack_pointer: u64,
    state: u32,
}
```

All field types must be explicitly declared.

There shall be no anonymous implicit field types.

Field access cannot bypass ownership or visibility restrictions.

## **8.5 Enumerations**

Enumerations are nominal sum types.

```
enum ThreadState {
    Created,
    Ready,
    Running,
    Blocked,
    Terminated,
}
```

The compiler must guarantee that a valid enumeration value corresponds to one of its declared variants.

Invalid discriminants must not be treated as valid values in safe Tether code.

The representation of an enumeration is unspecified unless explicitly declared.

## **8.6 Unions**

Unions allow overlapping storage.

```
union RegisterData {
    integer: u64,
    floating: f64,
}
```

Union access requires unsafe authorization unless a separately verified representation guarantees the operation's validity.

A union MUST NOT be treated as a tagged union.

For safe alternatives, developers should use enumerations with associated data.

## **8.7 Optional types**

`Option<T>` represents either the presence or absence of a value.

```
let result: Option<u64> = Some(100_u64);
```

Or:

```
let result: Option<u64> = None;
```

`None` must always have an explicit generic type context:

```
let result: Option<u64> = Option::<u64>::None;
```

The compiler MUST NOT infer `T` from surrounding code.

## **8.8 Result types**

`Result<T, E>` represents success or failure.

```
let result: Result<u64, MemoryError> =
    Ok(4096_u64);
```

An error value must have an explicitly declared error type.

The compiler must not silently convert between unrelated error types.

# **9. Generic type system**

Generics are necessary for reusable memory managers, containers, allocators, synchronization primitives, and hardware abstractions.

Tether will support parametric generic programming with explicit arguments.

## **9.1 Generic declarations**

```
struct Buffer<T> {
    data: *mut T,
    length: usize,
}
```

Generic parameters MUST be explicitly declared.

## **9.2 Explicit generic arguments**

```
let buffer: Buffer<u8> =
    Buffer::<u8>::create();
```

The following is prohibited:

```
let buffer: Buffer<_> =
    Buffer::create();
```

Placeholder types such as `_` are not permitted.

## **9.3 Multiple generic parameters**

```
struct Mapping<K, V> {
    key: K,
    value: V,
}
```

Instantiation:

```
let mapping: Mapping<u64, PhysicalAddress> =
    Mapping::<u64, PhysicalAddress> {
        key: 1_u64,
        value: PhysicalAddress::new(0x1000_u64),
    };
```

Every generic argument must be supplied explicitly.

## **9.4 Generic constraints**

Generic parameters may require explicitly specified traits.

```
fn compare<T>(
    first: &T,
    second: &T
) -> bool
where T: Equatable
effects {}
{
    return first.equals(second);
}
```

Generic constraints MUST be checked during compilation.

A generic parameter does not automatically implement any user-defined trait.

## **9.5 Constant generics**

Tether supports compile-time constant parameters.

```
struct RingBuffer<T, const N: usize> {
    storage: [T; N],
}
```

Instantiation:

```
let queue: RingBuffer<u32, 256_usize>;
```

Constant arguments MUST be explicitly declared and supplied.

Constant generic expressions must satisfy the compile-time evaluation requirements of TTH-017.

## **9.6 Generic monomorphization**

The default generic implementation strategy shall be monomorphization.

Each concrete generic instantiation may receive specialized native code.

For example:

```
Buffer<u8>
Buffer<u32>
Buffer<PhysicalAddress>
```

may each receive distinct generated machine-code implementations.

This approach provides:

- Static dispatch.
- Compile-time specialization.
- No mandatory generic runtime metadata.
- No mandatory generic vtables.
- Opportunities for LLVM optimization.

The compiler MAY deduplicate identical generated implementations where it can establish semantic equivalence and preserve observable behavior.

The implementation strategy MUST NOT change the program's language-level semantics.

## **9.7 Generic specialization**

Specialization is not permitted in the initial specification.

Overlapping implementations create difficult questions involving coherence, ambiguity, and compilation order.

We should establish a predictable implementation-selection system first.

## **10. Traits and interfaces**

Traits define explicit behavioral contracts for types.

They are primarily a compile-time abstraction mechanism.

## **10.1 Trait declarations**

```
trait Equatable {
    fn equals(
        self: &Self,
        other: &Self
    ) -> bool
    effects {};
}
```

The receiver is explicitly declared.

Tether MUST NOT silently insert a shared or mutable receiver reference.

## **10.2 Trait implementations**

```
impl Equatable for ProcessId {
    fn equals(
        self: &Self,
        other: &Self
    ) -> bool
    effects {}
    {
        return self.value == other.value;
    }
}
```

Trait implementations MUST satisfy the declared trait contract.

A type cannot silently acquire an implementation merely because its structure happens to match a trait's requirements.

## **10.3 Explicit trait dispatch**

Tether will favor explicit trait-qualified calls.

```
let equal: bool =
    Equatable::equals(&first, &second);
```

Method-call syntax may be supported, but it MUST NOT introduce invisible receiver borrowing or ownership transfers.

The programmer must make the receiver's reference or value semantics explicit.

## **10.4 Trait coherence**

Tether shall enforce a coherence rule.

For a given trait and concrete type, there may be at most one applicable implementation.

Overlapping implementations are prohibited.

Additionally, at least one of the following must belong to the declaring package:

- The trait.
- The implementing type.

This prevents unrelated packages from independently introducing conflicting implementations.

## **10.5 Static dispatch**

Static dispatch is the default.

For generic code, trait calls should normally be resolved during compilation.

```
fn execute<T>(
    processor: &mut T
) -> Result<(), ProcessError>
where T: Processor
effects {
    memory_write
}
{
    return Processor::execute(processor);
}
```

The compiler resolves the implementation for the concrete type.

No mandatory vtable is generated.

## **10.6 Dynamic dispatch**

Dynamic dispatch requires explicit syntax.

```
let processor: &'a dyn Processor =
    dynamic_ref::<Processor>(&implementation);
```

This is illustrative syntax; the reference conversion operation will need a formally specified definition.

A dynamically dispatched trait object may contain runtime metadata, such as a vtable reference.

That cost is permitted because the programmer explicitly requests dynamic dispatch.

The compiler MUST NOT silently transform static dispatch into dynamic dispatch.

## **10.7 Associated types**

Associated types are permitted as explicit trait members.

```
trait Iterator {
    type Item;

    fn next(
        self: &mut Self
    ) -> Option<Self::Item>
    effects {
        memory_read,
        memory_write
    };
}
```

Every implementation must explicitly define its associated types.

Associated type resolution must be deterministic and unambiguous.

No associated type inference is permitted.

## **10.8 Operator overloading**

Operator overloading is prohibited in Tether 0.1.

Primitive operators have language-defined semantics.

Custom types must use explicitly named functions.

For example:

```
let result: Result<PhysicalAddress, AddressError> =
    PhysicalAddress::checked_add(address, offset);
```

This prevents overloaded operators from hiding:

- Allocations.
- Bounds checks.
- Locks.
- I/O.
- Ownership transfers.
- Unexpected algorithmic complexity.

We can reconsider operator overloading after the core type system and effect system have been implemented and tested.

# **11. Type variance**

Variance determines how parameterized types relate when their contained types or lifetimes differ.

Tether will make variance explicit.

## **11.1 Invariant by default**

All user-defined generic parameters MUST be invariant unless explicitly declared otherwise.

This includes:

- Type parameters.
- Lifetime parameters.
- Generic wrapper parameters.

No automatic variance inference is permitted.

## **11.2 Explicit variance declarations**

Proposed attribute:

```
@variance('a: covariant)
struct BufferView<'a, T> {
    data: &'a [T],
}
```

Supported variance classifications:

| Variance      | Meaning                                      |
| ------------- | -------------------------------------------- |
| Covariant     | Permits conversion in the same direction     |
| Contravariant | Permits conversion in the opposite direction |
| Invariant     | Permits no variance-based substitution       |

The compiler MUST verify that the declared variance is sound.

A declaration that contradicts actual type usage MUST be rejected.

Variance is a static type-system property. It must not require runtime checks.

This conservative default reduces the complexity of sound generic programming.

# **12. Special type capabilities**

Tether will have a controlled set of built-in marker capabilities.

These capabilities describe properties of types rather than introducing new runtime objects.

## **12.1&#x20;**`Sized`

`Sized` indicates that a type has a compile-time-known size.

Examples:

- Integers.
- Structures with statically known fields.
- Fixed-size arrays.
- Ordinary references.
- Newtypes with known representation.

Slices and certain dynamically sized types do not implement `Sized`.

Generic parameters are assumed to require `Sized` unless explicitly declared otherwise.

## **12.2&#x20;**`Copy`

`Copy` indicates that a value has permitted copy semantics.

Initially, it will be restricted to types whose complete representation can be safely duplicated without invoking resource-management behavior.

Examples include:

- Primitive integers.
- Primitive floating-point values.
- Booleans.
- Characters.
- Shared references, subject to the reference rules.
- Tuples composed entirely of `Copy` types.
- Arrays composed entirely of `Copy` types.

User-defined types may opt into `Copy` only when all relevant fields satisfy its requirements.

A type with externally owned resources, unique ownership, or explicit destruction obligations cannot implement `Copy`.

The compiler MUST reject unsound `Copy` implementations.

## **12.3 Move semantics**

Non-`Copy` values use move semantics.

```
let first: OwnedBuffer = allocate_buffer()?;

let second: OwnedBuffer = move first;
```

The original binding becomes unavailable after ownership transfer.

The compiler MUST NOT silently clone a non-`Copy` value.

## **12.4 Explicit duplication**

For types that support duplication beyond ordinary `Copy` semantics, duplication must use an explicitly declared operation.

```
let duplicated: Buffer =
    Buffer::clone_from(&original);
```

The clone operation may allocate and therefore must declare its effects.

## **12.5 Destruction capability**

Tether shall not introduce automatic destructor execution.

A resource may expose an explicit destruction operation.

```
drop(buffer)?;
```

Alternatively, cleanup may be explicitly registered using `defer`.

This preserves Tether's requirement that resource destruction and its control-flow consequences are visible.

## **12.6 Concurrency capabilities**

The following marker traits are reserved for TTH-008:

```
Send
Sync
```

Their rules will establish whether a type can safely cross execution contexts or be shared between concurrent execution contexts.

They MUST NOT be automatically implemented merely because a type's fields look structurally compatible.

# **13. Type-level properties**

Tether shall support compile-time type properties.

The intention is to allow the compiler to establish facts about types without introducing runtime machinery.

Examples of useful properties include:

- Type size.
- Type alignment.
- Field offsets.
- Array length.
- Whether a type is `Sized`.
- Whether a type implements a trait.
- Whether a type is compatible with a specified ABI.
- Whether a type is eligible for a specific allocation strategy.

Illustrative syntax:

```
const PAGE_SIZE: usize =
    size_of::<PageDescriptor>();

const PAGE_ALIGNMENT: usize =
    align_of::<PageDescriptor>();
```

Type-level operations MUST be evaluated during compilation when their operands are compile-time constants.

If an operation cannot be evaluated at compile time, the compiler must reject it in a compile-time-only context.

There must be no implicit runtime fallback.

# **14. Memory layout and representation**

The type system must distinguish between semantic type identity and physical representation.

Two nominal types may share a physical representation without becoming interchangeable.

## **14.1 Default representation**

By default, structure and enumeration layouts are compiler-controlled.

The compiler MAY optimize:

- Field placement.
- Padding.
- Alignment.
- Enumeration discriminant representation.
- Internal aggregate layout.

Such optimizations MUST preserve observable program behavior.

No stable external ABI is implied by default.

## **14.2 C representation**

Tether supports:

```
@repr(C)
struct DeviceDescriptor {
    identifier: u32,
    flags: u32,
    address: u64,
}
```

This requests layout compatible with the target C ABI.

The compiler MUST honor the target ABI's requirements for:

- Field ordering.
- Field alignment.
- Padding.
- Aggregate layout.
- Applicable enumeration representations.

This is essential for C FFI.

## **14.3 Transparent representation**

Proposed:

```
@repr(transparent)
newtype PhysicalAddress = u64;
```

A transparent newtype MUST have the same relevant ABI representation as its underlying type, subject to the formal restrictions of the attribute.

It remains a distinct nominal type inside Tether.

This is particularly useful for strongly typed kernel interfaces that must maintain C compatibility.

## **14.4 Explicit alignment**

```
@align(64_usize)
struct CacheLine {
    value: u64,
}
```

Requested alignment must be valid for the target.

The compiler must reject unsupported alignment requirements rather than silently weakening them.

## **14.5 Packed structures**

Packed structures MAY be supported through an explicit attribute.

```
@repr(packed(1_usize))
struct NetworkHeader {
    identifier: u16,
    length: u32,
}
```

Packed fields may be unaligned.

Consequently, obtaining references to potentially unaligned fields requires special handling and may require unsafe operations.

The compiler MUST NOT assume that ordinary packed-field addresses satisfy natural alignment.

## **14.6 No implicit representation conversions**

`@repr(C)` does not authorize:

- Converting unrelated nominal types.
- Ignoring field validity.
- Ignoring pointer provenance.
- Accessing invalid enumeration discriminants.
- Violating alignment requirements.

Representation compatibility is not semantic compatibility.

# **15. C and Rust interoperability**

Type safety must extend to foreign-function boundaries as far as the available ABI and external contracts permit.

## **15.1 C interoperability**

C interoperability shall support:

- C-compatible primitive types.
- C-compatible structures.
- Explicitly represented enumerations.
- Function pointers.
- Opaque foreign types.
- Explicit pointer ownership.
- Explicit nullability.
- Explicit alignment.
- Explicit calling conventions.

Example:

```
@repr(C)
struct CDevice {
    identifier: u32,
    flags: u32,
    address: u64,
}

extern "C" {
    fn device_register(
        device: *const CDevice
    ) -> i32
    effects {
        io_write,
        memory_write
    };
}
```

Foreign declarations MUST NOT inherit Tether's safety guarantees automatically.

C pointers are raw pointers unless an explicitly validated wrapper establishes stronger guarantees.

## **15.2 Rust interoperability**

Rust interoperability shall use controlled ABI-compatible representations.

Supported mechanisms:

1. C-compatible data representations.
2. C ABI function boundaries.
3. Generated Rust bindings.
4. Explicit ownership-transfer wrappers.
5. Explicit lifetime contracts.
6. Opaque Rust-owned objects.

Tether MUST NOT assume that Rust's native ABI is a stable cross-language interface.

A Tether type implementing `Copy` does not automatically mean that an externally defined Rust type implements Rust's `Copy` trait.

Foreign trait implementations and ownership contracts require explicit declarations and validation.

## **15.3 FFI type validation**

The compiler must validate:

- Argument representations.
- Return-value representations.
- Calling conventions.
- Integer widths.
- Struct layouts.
- Alignment requirements.
- Pointer mutability.
- Nullability contracts.
- Ownership-transfer rules.
- Variadic restrictions.

An incompatible FFI signature MUST be rejected.

# **16. Type checking algorithm**

The compiler must perform deterministic type checking.

## **16.1 Type-checking stages**

**1. Declaration collection**

Collect nominal types, aliases, functions, constants, and traits.

**2. Type identity resolution**

Establish nominal identity and structural equivalence.

**3. Declaration verification**

Validate explicit types, generic arguments, and constraints.

**4. Expression type checking**

Check operators, operands, calls, casts, and assignments.

**5. Trait and generic validation**

Resolve explicit generic implementations and constraints.

**6. Type-valid intermediate representation**

Produce an IR whose type invariants have been checked.

This stage is followed by ownership, lifetime, effect, and safety verification.

## **16.2 No inference during checking**

The type checker must never fill in an unspecified source-level type.

For instance:

```
let count: u64 = 10_u64;

let result: u64 = count + 1_u64;
```

Both expressions have explicitly determined types.

By contrast:

```
let result = count + 1_u64;
```

Must be rejected even though the compiler could determine that the result is `u64`.

This rule applies even when the type appears mathematically obvious.

## **16.3 Generic resolution**

Generic instantiations are resolved using explicitly provided arguments and declared constraints.

The compiler must reject:

- Missing generic arguments.
- Excess generic arguments.
- Ambiguous trait implementations.
- Unsatisfied constraints.
- Invalid constant arguments.
- Invalid lifetime relationships.
- Overlapping implementations.

No constraint may be silently assumed.

## **16.4 Error accumulation**

The compiler SHOULD report multiple independent type errors in one compilation.

However, dependent errors caused by a single earlier failure SHOULD be suppressed or marked as consequential.

This avoids flooding developers with diagnostics that are merely symptoms of one underlying mistake.

# **17. LLVM lowering and representation guarantees**

This section establishes requirements for implementing Tether's type system through LLVM.

LLVM is a backend, not the authority on Tether's type safety.

The source-language type system remains authoritative.

## **17.1 Type lowering**

Tether types shall be translated into suitable LLVM representations.

Illustrative mappings:

| Tether type    | LLVM representation                       |
| -------------- | ----------------------------------------- |
| `u8`           | `i8`                                      |
| `u16`          | `i16`                                     |
| `u32`          | `i32`                                     |
| `u64`          | `i64`                                     |
| `u128`         | `i128`                                    |
| `i32`          | `i32`                                     |
| `bool`         | Target-appropriate integer representation |
| `f32`          | `float`                                   |
| `f64`          | `double`                                  |
| References     | Pointer representation                    |
| Raw pointers   | Pointer representation                    |
| Fixed arrays   | LLVM aggregate arrays                     |
| Structures     | LLVM aggregate structures                 |
| Function types | LLVM function types                       |

The mapping is illustrative. Exact layout and address-space behavior are determined by the target data layout and Tether's representation rules.

## **17.2 Nominal identity preservation**

LLVM may represent two different nominal types using identical underlying LLVM types.

That does not authorize the Tether compiler to treat them as interchangeable.

Nominal identity MUST be preserved in the semantic type system and checked before lowering.

For example:

```
newtype PhysicalAddress = u64;
newtype VirtualAddress = u64;
```

Both may lower to LLVM `i64`.

Their source-level identities remain distinct.

## **17.3 Undefined behavior protection**

Tether's compiler MUST NOT lower ordinary safe operations into LLVM constructs that introduce undefined behavior unless the required preconditions have been established.

Particular attention is required for:

- Signed overflow flags.
- Unsigned overflow flags.
- `inbounds` pointer arithmetic.
- Alignment assumptions.
- Non-null assumptions.
- Dereferenceability assumptions.
- Aliasing and `noalias` attributes.
- Poison and undef values.
- Invalid enumeration representations.

For example, LLVM `nsw` and `nuw` flags MUST only be generated when their respective arithmetic conditions are established.

The compiler MUST NOT use these flags merely because the programmer declared a signed or unsigned integer type.

Similarly, `inbounds` GEP operations require a valid provenance and bounds argument.

## **17.4 Optimization restrictions**

All LLVM optimization passes must preserve Tether's specified observable behavior.

The compiler must not use an optimization mode that silently relaxes the language's integer or floating-point semantics.

Fast-math and other relaxed transformations require explicit language-level authorization.

## **17.5 Zero-cost type abstractions**

The following should normally generate no mandatory runtime metadata:

- Newtype identity.
- Type aliases.
- Generic parameters.
- Static trait dispatch.
- Lifetimes.
- Compile-time type constraints.
- Ownership checking.
- Static variance checking.
- Static nullability checks.

Dynamic dispatch is an exception because it explicitly requests runtime behavior.

## **17.6 No mandatory runtime type information**

Tether will not require RTTI.

A programmer may explicitly request runtime type information for a particular subsystem, but ordinary type-safe execution must not depend on it.

# **18. Type-system safety guarantees**

The following properties are mandatory for safe Tether code.

| Property                    | Required guarantee                                            |
| --------------------------- | ------------------------------------------------------------- |
| Type consistency            | Values are used according to their declared types             |
| No implicit conversion      | Different types cannot silently substitute for one another    |
| No invalid references       | Safe references satisfy their validity requirements           |
| No implicit null references | Safe references are non-null                                  |
| No invalid enum values      | Safe code cannot construct undeclared variants                |
| Initialization safety       | Uninitialized values cannot be read                           |
| Generic soundness           | Generic constraints are statically enforced                   |
| Representation safety       | Layout assumptions are checked                                |
| Ownership preservation      | Type operations cannot violate ownership rules                |
| FFI containment             | Foreign values do not automatically acquire Tether guarantees |

These properties remain mandatory in Standard, Verification, and Verified compilation profiles.

Formal verification may establish additional functional properties, but it is not a replacement for baseline type checking.

# **19. Diagnostics**

Tether's compiler must provide dedicated type-system error categories.

Proposed diagnostic identifiers:

| Code         | Description                     |
| ------------ | ------------------------------- |
| TTH-E003-001 | Missing explicit type           |
| TTH-E003-002 | Type mismatch                   |
| TTH-E003-003 | Invalid nominal conversion      |
| TTH-E003-004 | Invalid numeric conversion      |
| TTH-E003-005 | Invalid reference conversion    |
| TTH-E003-006 | Missing generic argument        |
| TTH-E003-007 | Generic constraint failure      |
| TTH-E003-008 | Ambiguous trait implementation  |
| TTH-E003-009 | Invalid variance declaration    |
| TTH-E003-010 | Invalid pointer operation       |
| TTH-E003-011 | Invalid FFI representation      |
| TTH-E003-012 | Invalid type layout             |
| TTH-E003-013 | Invalid `Copy` implementation   |
| TTH-E003-014 | Invalid enum representation     |
| TTH-E003-015 | Invalid type-level expression   |
| TTH-E003-016 | Unsupported implicit conversion |

Example diagnostic:

```
TTH-E003-003: Nominal type mismatch.

Expected:
    VirtualAddress

Found:
    PhysicalAddress

Source:
    kernel/memory.tth:84:17

Reason:
    PhysicalAddress and VirtualAddress are distinct
    nominal types despite sharing the same underlying
    representation.

Suggested correction:
    Use an explicitly declared conversion operation
    after validating the address-space relationship.
```

Diagnostics must identify the underlying type-system rule, not merely report that two types differ.

# **20. Required amendments to TTH-002**

TTH-003 introduces several language constructs that require TTH-002 grammar updates.

These amendments are part of the language design, not optional extensions.

## **20.1 Newtype declarations**

Add `newtype` as a reserved keyword.

```
newtype_declaration =
    "newtype", identifier,
    [ generic_parameters ],
    "=", type, ";" ;
```

Examples:

```
newtype PhysicalAddress = u64;
newtype VirtualAddress = u64;
newtype ProcessId = u32;
```

## **20.2 Associated types**

Extend trait declarations to include associated type declarations.

```
associated_type_declaration =
    "type", identifier,
    [ ":", trait_bounds ],
    ";" ;
```

## **20.3 Generic constraints**

Function, trait, and implementation declarations must support explicit `where` clauses.

```
where_clause =
    "where",
    generic_constraint,
    { ",", generic_constraint } ;

generic_constraint =
    identifier, ":", trait_bounds ;
```

## **20.4 Generic argument syntax correction**

We should standardize two distinct forms:

| Context               | Syntax                   |
| --------------------- | ------------------------ |
| Type instantiation    | `Buffer<u8>`             |
| Generic function call | `identity::<u32>(value)` |

This resolves an inconsistency in the initial TTH-002 grammar.

## **20.5 Explicit variance attributes**

Add variance metadata:

```
@variance('a: covariant, T: invariant)
struct BufferView<'a, T> {
    data: &'a [T],
}
```

The attribute syntax must recognize lifetime and variance classifications explicitly.

## **20.6 Function implementation grammar**

Trait implementation syntax must support:

```
impl Equatable for ProcessId {
    // Implementation.
}
```

The existing TTH-002 implementation grammar requires an amendment to include `for` and the implemented trait path.

# **21. Conformance requirements**

Every Tether compiler implementation must satisfy the following tests.

| ID            | Test                                  | Expected result            |
| ------------- | ------------------------------------- | -------------------------- |
| TYPE-TEST-001 | Explicit integer declaration          | Accept                     |
| TYPE-TEST-002 | Missing type annotation               | Reject                     |
| TYPE-TEST-003 | Signed-to-unsigned assignment         | Reject                     |
| TYPE-TEST-004 | Implicit numeric promotion            | Reject                     |
| TYPE-TEST-005 | Alias compatibility                   | Accept                     |
| TYPE-TEST-006 | Newtype substitution                  | Reject                     |
| TYPE-TEST-007 | Structural tuple equivalence          | Accept                     |
| TYPE-TEST-008 | Identical-field nominal structures    | Reject substitution        |
| TYPE-TEST-009 | Missing generic arguments             | Reject                     |
| TYPE-TEST-010 | Explicit generic instantiation        | Accept                     |
| TYPE-TEST-011 | Unsatisfied trait bound               | Reject                     |
| TYPE-TEST-012 | Duplicate trait implementation        | Reject                     |
| TYPE-TEST-013 | Invalid variance declaration          | Reject                     |
| TYPE-TEST-014 | Reference lifetime mismatch           | Reject                     |
| TYPE-TEST-015 | Implicit null reference               | Reject                     |
| TYPE-TEST-016 | Unsafe raw-pointer dereference        | Require unsafe context     |
| TYPE-TEST-017 | Invalid enumeration discriminant      | Reject in safe code        |
| TYPE-TEST-018 | Invalid `Copy` implementation         | Reject                     |
| TYPE-TEST-019 | Invalid C layout                      | Reject                     |
| TYPE-TEST-020 | Invalid generic constant              | Reject                     |
| TYPE-TEST-021 | Implicit trait-object conversion      | Reject                     |
| TYPE-TEST-022 | Implicit dynamic dispatch             | Reject                     |
| TYPE-TEST-023 | Unproven unsafe LLVM assumptions      | Reject or prevent lowering |
| TYPE-TEST-024 | Invalid floating-point representation | Reject                     |

Additional compiler testing requirements:

- Property-based type-system testing.
- Generic constraint fuzzing.
- Lifetime soundness testing.
- Type-equivalence testing.
- ABI layout testing against reference C compilers.
- LLVM lowering differential testing.
- Cross-target representation testing.
- Adversarial malformed-type testing.
- Regression testing for every type-system soundness defect.

The compiler must have an independent type-checking test suite, separate from parser tests.

# **22. Open design questions**

Several areas need further detailed specifications.

| ID             | Open question                                      | Importance |
| -------------- | -------------------------------------------------- | ---------- |
| TTH-003-OQ-001 | Exact integer overflow failure semantics           | Critical   |
| TTH-003-OQ-002 | Floating-point environment and rounding controls   | High       |
| TTH-003-OQ-003 | Exact pointer provenance model                     | Critical   |
| TTH-003-OQ-004 | Full trait coherence and associated-type rules     | High       |
| TTH-003-OQ-005 | Generic code specialization and code deduplication | High       |
| TTH-003-OQ-006 | Lifetime variance and reference conversion rules   | Critical   |
| TTH-003-OQ-007 | Precise C ABI type compatibility                   | Critical   |
| TTH-003-OQ-008 | Type layout stability across compiler versions     | High       |
| TTH-003-OQ-009 | Compile-time type operations                       | High       |
| TTH-003-OQ-010 | Foreign Rust ownership and lifetime contracts      | High       |
| TTH-003-OQ-011 | Function pointer nullability and representation    | High       |
| TTH-003-OQ-012 | Recursive and dynamically sized types              | High       |

My recommendations:

- Use checked arithmetic as the ordinary default.
- Use explicit wrapping and saturating operations.
- Keep pointer provenance strict.
- Keep generic implementations coherent.
- Default generic variance to invariant.
- Make public ABI layouts explicitly declared.
- Prohibit implicit foreign ownership conversions.

# **23. Final architectural commitments**

## **TTH-003 specification summary**

Design established

**Type system**

- No type inference whatsoever.
- Nominal typing by default.
- Restricted structural equivalence.
- No implicit subtyping.
- No implicit numeric conversions.
- No implicit pointer conversions.

**Memory and references**

- Explicit reference lifetimes.
- No lifetime elision.
- Shared and exclusive references.
- Explicit raw-pointer operations.
- No implicit nullability.
- Move semantics for non-Copy types.

**Generics**

- Explicit type arguments.
- Explicit constant arguments.
- Explicit trait constraints.
- Static dispatch by default.
- Generic monomorphization.
- Invariant generic parameters by default.
- No specialization in 0.1.

**Representation**

- Fixed-width integers.
- Defined floating-point formats.
- Nominal newtypes.
- Explicit C representation.
- Explicit transparent representation.
- Explicit alignment.
- No mandatory RTTI.

**Compiler**

- Deterministic type checking.
- No inferred source-level types.
- LLVM lowering after semantic validation.
- No unjustified LLVM poison or undefined-behavior assumptions.
- Compile-time elimination of zero-cost type abstractions.

## **24. Updated specification registry**

| ID      | Specification                                | Status                             |
| ------- | -------------------------------------------- | ---------------------------------- |
| TTH-001 | Language Philosophy and Safety Guarantees    | Established                        |
| TTH-002 | Lexical Structure and Grammar                | Established, amendments required   |
| TTH-003 | Type System and Type Inference               | Established, open questions remain |
| TTH-004 | Ownership, Borrowing, and Lifetimes          | Pending                            |
| TTH-005 | Memory Model and Allocation                  | Pending                            |
| TTH-006 | Contracts and Formal Verification            | Pending                            |
| TTH-007 | Effect System and Execution Semantics        | Pending                            |
| TTH-008 | Concurrency and Atomic Memory Model          | Pending                            |
| TTH-009 | Error Handling and Failure Semantics         | Pending                            |
| TTH-010 | Unsafe Operations and Trusted Computing Base | Pending                            |


# **TTH-004: Ownership, Borrowing, Lifetimes, and Aliasing Semantics**



Foundational specification

Revision 0.1

Strict safety profile



**Project:** Tether\
**Specification:** TTH-004\
**Subject:** Ownership, Borrowing, Lifetimes, Aliasing, and Memory Access Authorization\
**Dependencies:** TTH-001 through TTH-003\
**Backend:** LLVM

## **1. Purpose**

TTH-004 defines how Tether controls access to memory, manages ownership, prevents invalid references, and guarantees the validity of memory operations.

This specification is intentionally restrictive.

Tether will not optimize for making potentially dangerous operations convenient. It will optimize for making invalid operations difficult or impossible to express in safe code.

The central design objective is:

> Every access to mutable memory must be authorized by a valid ownership or borrowing relationship, and every owned value must have an explicitly accounted-for lifecycle.

We will not simply copy Rust's borrow-checking rules. We will establish an ownership model first, derive the borrowing rules from it, and then implement a compiler analysis that enforces those rules.

### **1.1 Non-negotiable requirements**

| ID      | Requirement                                         | Classification |
| ------- | --------------------------------------------------- | -------------- |
| OWN-001 | Every owned value has one logical owner             | Mandatory      |
| OWN-002 | Ownership transfer must be explicit                 | Mandatory      |
| OWN-003 | Copying must be explicit                            | Mandatory      |
| OWN-004 | Borrow creation must be explicit                    | Mandatory      |
| OWN-005 | Reference lifetimes must be explicit                | Mandatory      |
| OWN-006 | Mutable references must be exclusive                | Mandatory      |
| OWN-007 | Shared references must be immutable                 | Mandatory      |
| OWN-008 | Dangling references are prohibited                  | Mandatory      |
| OWN-009 | Use-after-move is prohibited                        | Mandatory      |
| OWN-010 | Double destruction is prohibited                    | Mandatory      |
| OWN-011 | Uninitialized reads are prohibited                  | Mandatory      |
| OWN-012 | Destruction must be explicit                        | Mandatory      |
| OWN-013 | Safe aliasing must be statically controlled         | Mandatory      |
| OWN-014 | Raw pointer operations require unsafe authorization | Mandatory      |
| OWN-015 | No automatic lifetime inference                     | Mandatory      |
| OWN-016 | No implicit borrowing or reborrowing                | Mandatory      |
| OWN-017 | No implicit ownership cleanup                       | Mandatory      |
| OWN-018 | Ownership invariants must survive optimization      | Mandatory      |

These requirements apply regardless of whether formal verification is enabled.

Formal verification may prove additional properties, but it cannot disable the ownership checker.

# **2. Ownership model**

## **2.1 Fundamental ownership rule**

Every initialized, non-duplicable value must have exactly one logical owner.

An owner is an entity authorized to determine the value's lifecycle.

Ownership may belong to:

- A local variable.
- A function parameter.
- A structure field.
- A static storage declaration.
- An explicitly managed memory allocation.
- Another explicitly designated ownership container.

Ownership is not synonymous with physical memory location.

A value may remain at the same address while ownership transfers between variables.

Conversely, a value may move to another address without changing its logical identity.

## **2.2 Ownership is affine**

Tether adopts an **affine ownership model**.

An owned value may be consumed at most once.

It may be:

1. Retained by its current owner.
2. Explicitly moved to another owner.
3. Explicitly copied if its type supports `Copy`.
4. Explicitly destroyed.
5. Explicitly transferred into a deferred cleanup action.

It cannot be silently duplicated.

Unlike a strictly linear type system, Tether permits values without mandatory resource obligations to be explicitly discarded.

However, resource-bearing values must satisfy their destruction obligations.

## **2.3 Ownership identity**

Every owned value has a logical ownership identity maintained by compiler analysis.

The ownership identity:

- Is established when the value is initialized.
- Transfers during a move.
- Is duplicated only through permitted copying.
- Is terminated by explicit destruction.
- Cannot be duplicated through ordinary assignment.
- Cannot be recovered after destruction.

Ownership identities are compiler analysis entities, not mandatory runtime identifiers.

There is no requirement to attach ownership metadata to ordinary release-build objects.

## **2.4 Ownership states**

Each tracked value must occupy one of these states:

| State               | Meaning                                               |
| ------------------- | ----------------------------------------------------- |
| `Uninitialized`     | No valid value exists                                 |
| `Initialized`       | A valid value exists and is owned                     |
| `Moved`             | Ownership has transferred elsewhere                   |
| `BorrowedShared`    | Access is governed by shared loans                    |
| `BorrowedExclusive` | Access is governed by an exclusive loan               |
| `Destroyed`         | The value has been explicitly consumed by destruction |

`BorrowedShared` and `BorrowedExclusive` describe access conditions, not separate ownership identities. The underlying owner still exists while borrowing occurs.

The compiler must track these states across every control-flow path.

## **2.5 No implicit ownership transfer**

Consider:

```
let first: OwnedBuffer = allocate_buffer()?;

let second: OwnedBuffer = move first;
```

This is valid.

The following is invalid:

```
let second: OwnedBuffer = first;
```

The compiler must not decide whether the programmer intended to copy, move, or borrow.

The operation must be explicit.

# **3. Copying and moving**

## **3.1 Explicit copying**

Even for types implementing `Copy`, copying must be explicitly requested.

Tether introduces the `copy` intrinsic:

```
let first: u64 = 100_u64;

let second: u64 = copy(first);
```

The compiler MUST reject copying types that do not implement `Copy`.

Copying must:

- Preserve the original value.
- Produce a separate logical value.
- Avoid implicit allocation.
- Avoid invoking resource destruction.
- Preserve the declared representation and semantics.

For a `Copy` type, the operation should compile into an ordinary machine-level copy or be eliminated entirely by optimization.

## **3.2 Explicit moving**

The `move` operator transfers ownership.

```
let first: OwnedBuffer = allocate_buffer()?;

let second: OwnedBuffer = move first;
```

Following the move:

- `second` owns the value.
- `first` is marked moved.
- `first` cannot be read.
- `first` cannot be copied.
- `first` cannot be moved again.
- `first` cannot be destroyed again.

The storage associated with `first` may still exist, but it no longer represents an initialized owned value.

## **3.3 Moving function arguments**

Function parameters receive ownership according to their declared types.

Example:

```
fn consume(
    buffer: OwnedBuffer
) -> ()
effects {
    memory_write
}
{
    drop(buffer);
    return ();
}
```

Calling this function requires explicit ownership transfer:

```
consume(move buffer);
```

Passing a non-`Copy` owned value without `move` is illegal.

## **3.4 Returning owned values**

Returning ownership requires an explicit move when returning a named owned variable.

```
fn transfer(
    buffer: OwnedBuffer
) -> OwnedBuffer
effects {}
{
    return move buffer;
}
```

Newly constructed temporary values may be returned directly because their ownership has not previously been assigned to a named variable.

## **3.5 No implicit cloning**

Tether does not provide implicit cloning.

A type may implement an explicit duplication interface, but duplication must be requested through a named operation.

```
let duplicate: Buffer =
    Buffer::clone_from(&original);
```

Any allocation, copying, or external resource acquisition performed by the operation must appear in its effect declaration.

# **4. Borrowing model**

Tether supports two safe reference permissions.

**Shared borrowing**

Read permission

```
&'a T
```

Allows reading through the reference. Multiple compatible shared references may coexist.

**Exclusive mutable borrowing**

Exclusive read/write permission

```
&'a mut T
```

Allows reading and modifying through the reference. No overlapping usable reference or direct owner access may coexist.

These are permissions, not merely pointer types.

## **4.1 Shared borrowing**

A shared borrow grants read access.

Example:

```
scope<'a> {
    let view: &'a Buffer =
        borrow<'a>(buffer);

    let length: usize =
        (*view).length;

    end_borrow(view);
}
```

During the borrow:

- The underlying value must remain initialized.
- The owner cannot directly access the borrowed place.
- The owner cannot modify the borrowed place.
- No exclusive borrow may overlap the shared loan.
- Additional shared borrows may be created when their lifetime constraints are satisfied.

For maximum clarity, Tether suspends direct owner access even for reads while a loan is active.

This is deliberately stricter than allowing simultaneous reads through the owner and shared references.

## **4.2 Exclusive borrowing**

An exclusive borrow grants read and write permission.

```
scope<'a> {
    let view: &'a mut Buffer =
        borrow_mut<'a>(buffer);

    (*view).clear();

    end_borrow(view);
}
```

While the exclusive borrow exists:

- The original owner is suspended for the borrowed place.
- No other shared borrow may overlap.
- No other exclusive borrow may overlap.
- All ordinary access must occur through the exclusive reference or a valid explicitly derived reborrow.

An exclusive reference cannot be copied.

## **4.3 No implicit borrowing**

A function parameter requiring a reference does not cause the caller's value to be automatically borrowed.

This is invalid:

```
inspect(buffer);
```

Where `inspect` expects `&'a Buffer`.

Instead:

```
scope<'a> {
    let view: &'a Buffer =
        borrow<'a>(buffer);

    inspect(move view);
}
```

The reference is explicitly created and transferred.

An explicit reborrow can be used instead when the caller needs to retain its existing reference.

## **4.4 No implicit dereferencing**

Access through references requires an explicit dereference.

```
let identifier: u64 =
    (*view).identifier;
```

There is no automatic dereferencing during field access or method resolution.

Raw pointer dereferencing requires an unsafe context.

Safe reference dereferencing does not.

## **4.5 Borrowing only valid places**

A borrow must refer to an existing, initialized storage location.

The following are prohibited:

- Borrowing an uninitialized variable.
- Borrowing a moved value.
- Borrowing a destroyed value.
- Borrowing a temporary whose storage cannot outlive the reference.
- Borrowing an invalid pointer.
- Creating a reference to an unaligned object.
- Creating a reference to an object whose lifetime cannot be established.

Borrowing a value must never create a new owner.

# **5. Explicit lifetime system**

No lifetime elision

Tether uses named, statically checked lifetimes.

No reference lifetime may be inferred from its context.

## **5.1 Lifetime declarations**

Function signatures declare their lifetime parameters explicitly.

```
fn inspect<'a>(
    buffer: &'a Buffer
) -> usize
effects {
    memory_read
}
{
    return (*buffer).length;
}
```

The lifetime `'a` represents the permitted validity interval of the reference.

Every reference type must specify a lifetime.

## **5.2 Local lifetime scopes**

Tether introduces explicit lifetime scopes:

```
scope<'a> {
    // Lifetime 'a exists within this scope.
}
```

A lifetime scope creates a statically defined validity region.

All references explicitly assigned to that lifetime must remain within its validity constraints.

Nested lifetime scopes are supported:

```
scope<'a> {
    let first: &'a Buffer =
        borrow<'a>(buffer);

    scope<'b> {
        let second: &'b Buffer =
            reborrow<'b>(first);

        inspect(move second);
    }

    end_borrow(first);
}
```

The compiler must establish:

\\[ 'a : 'b \\]

Meaning that lifetime `'a` outlives lifetime `'b`.

## **5.3 Lifetime relationships**

Lifetime relationships must be explicitly declared.

Proposed syntax:

```
fn compare<'a, 'b>(
    first: &'a Buffer,
    second: &'b Buffer
) -> bool
where 'a: 'b
effects {
    memory_read
}
{
    // Implementation.
    return true;
}
```

The compiler MUST NOT invent lifetime relationships merely because a particular call site happens to satisfy them.

## **5.4 Lifetime containment**

The following rules are mandatory:

1. A reference cannot outlive its referent.
2. A reference cannot escape the lifetime scope that authorizes it.
3. A shorter-lived reference cannot be stored where a longer-lived reference is required.
4. Returning a local reference is prohibited.
5. A reference cannot remain usable after its borrow has ended.
6. A reference cannot be resurrected after its referent is moved or destroyed.

## **5.5 Lexical lifetime enforcement**

Tether 0.1 will use explicit lexical lifetime scopes as its default borrow-duration model.

The compiler will not automatically shorten reference lifetimes based on last use.

Borrow durations end through either:

- An explicit `end_borrow`.
- The end of their declared lifetime scope.
- A valid ownership or reference transfer that preserves the same loan.

This is deliberately conservative.

It trades some programming flexibility for predictable borrow boundaries and simpler independent verification.

## **5.6 Static lifetime**

`'static` represents storage that remains valid for the entire program execution.

It does not mean that a value is immutable.

Static mutable storage still requires the applicable synchronization and unsafe access rules.

# **6. Reborrowing**

Reborrowing creates a new reference from an existing reference with a separately declared, shorter lifetime.

It is not an implicit operation.

## **6.1 Shared reborrowing**

```
scope<'a> {
    let first: &'a Buffer =
        borrow<'a>(buffer);

    scope<'b> {
        let second: &'b Buffer =
            reborrow<'b>(first);

        inspect(move second);
    }

    end_borrow(move first);
}
```

The child reference must not outlive its parent reference.

## **6.2 Mutable reborrowing**

A mutable reference may be explicitly reborrowed as either shared or mutable.

```
scope<'a> {
    let parent: &'a mut Buffer =
        borrow_mut<'a>(buffer);

    scope<'b> {
        let child: &'b mut Buffer =
            reborrow_mut<'b>(parent);

        modify(move child);
    }

    end_borrow(move parent);
}
```

During the child borrow:

- The parent reference is suspended.
- The parent cannot be read.
- The parent cannot be written.
- The parent cannot be moved.
- The parent cannot be destroyed.

When the child borrow ends, the parent becomes usable again.

## **6.3 Mutable-to-shared reborrowing**

An exclusive mutable reference may be explicitly reborrowed as a shared reference.

```
scope<'a> {
    let mutable: &'a mut Buffer =
        borrow_mut<'a>(buffer);

    scope<'b> {
        let readonly: &'b Buffer =
            reborrow<'b>(mutable);

        inspect(move readonly);
    }

    modify(move mutable);
}
```

During the shared reborrow, the original exclusive reference remains suspended.

This is important: the compiler does not permit modification through the parent while a shared child exists.

## **6.4 Reborrow restrictions**

The compiler MUST reject:

- Reborrowing a suspended parent.
- Reborrowing a destroyed reference.
- Reborrowing a moved reference.
- Extending a child beyond its parent.
- Creating overlapping incompatible children.
- Accessing a parent while an exclusive child exists.

## **6.5 Explicit early termination**

The `end_borrow` intrinsic consumes a reference and releases its loan when no other reference handles belonging to that loan remain.

```
end_borrow(move view);
```

For shared references, all explicitly copied handles must be consumed before the underlying loan can end.

The compiler must reject premature termination.

This gives programmers precise control over borrow boundaries without relying on last-use lifetime inference.

# **7. Aliasing semantics**

This is the foundation of Tether's mutable-memory safety.

## **7.1 Exclusive access rule**

For any particular memory location, safe mutable access must have exactly one active authorization.

The authorization may be:

- The original owner, when no conflicting borrow exists.
- One active exclusive reference.
- One active exclusive child reborrow.

Multiple shared references may authorize read-only access.

There can never be simultaneously active shared and exclusive authorizations to overlapping memory locations.

## **7.2 Formal permissions**

For a place \\(p\\), define:

- \\(R(p)\\): number of active shared reference handles.
- \\(W(p)\\): number of active exclusive reference authorizations.
- \\(O(p)\\): whether its owner is currently permitted direct access.

The following invariants must hold:

\\[ W(p) \in \\{0,1\\} \\]

\\[ R(p)>0 \implies W(p)=0 \\]

\\[ W(p)=1 \implies R(p)=0 \\]

\\[ R(p)>0 \lor W(p)=1 \implies O(p)=0 \\]

The last condition expresses Tether's strict owner-suspension rule.

For an exclusively borrowed location, the exclusive reference is the only active access authority.

For a shared-borrowed location, only the shared references may access it.

These are compile-time invariants, not mandatory runtime counters.

## **7.3 Non-aliasing mutable references**

Two mutable references to overlapping memory MUST NOT coexist as usable references.

Consider:

```
scope<'a> {
    let first: &'a mut Buffer =
        borrow_mut<'a>(buffer);

    let second: &'a mut Buffer =
        borrow_mut<'a>(buffer);
}
```

This is rejected.

The original owner is already suspended by the first borrow.

The second borrow cannot be established.

## **7.4 Multiple shared references**

Multiple shared references are permitted.

```
scope<'a> {
    let first: &'a Buffer =
        borrow<'a>(buffer);

    let second: &'a Buffer =
        borrow<'a>(buffer);
}
```

Both references authorize read-only access to the same place.

They cannot modify it.

## **7.5 Aliasing through nested structures**

Aliasing checks must apply recursively to nested structures.

For example:

```
struct Process {
    identifier: u64,
    state: ThreadState,
    memory: MemoryManager,
}
```

A borrow of the entire `Process` conflicts with any overlapping borrow of one of its fields.

Borrowing a field does not automatically authorize access to unrelated fields.

Disjoint field borrowing is defined separately below.

## **7.6 Interior mutability**

Safe Tether 0.1 will prohibit unrestricted interior mutability.

Shared references cannot be used to mutate the underlying value.

Any exception must be represented through an explicitly specified synchronization or interior-mutability abstraction.

Initial permitted exception candidates:

- Atomic integer types.
- Atomic boolean types.
- Explicitly synchronized kernel objects.

These will have their own rules in TTH-008.

There will be no general-purpose safe equivalent of unrestricted `UnsafeCell` in the initial language.

# **8. Place analysis and disjoint memory**

Tether must distinguish between different memory locations.

A place is a statically identifiable storage location or sublocation.

Examples:

```
process.identifier
process.state
buffer[4_usize]
```

## **8.1 Field-sensitive borrowing**

Tether supports borrowing distinct, non-overlapping structure fields.

Example:

```
scope<'a> {
    let identifier: &'a mut u64 =
        borrow_mut<'a>(process.identifier);

    let state: &'a mut ThreadState =
        borrow_mut<'a>(process.state);
}
```

This is permitted when the compiler establishes that the fields are disjoint.

The two borrows do not overlap.

However, the entire `process` object remains unavailable for direct access while either field is borrowed.

## **8.2 Overlapping projections**

The compiler must reject overlapping place borrows.

For example:

```
borrow_mut<'a>(process.memory);
borrow<'b>(process.memory);
```

The second borrow conflicts with the first.

A parent structure borrow also overlaps every contained field.

## **8.3 Arrays**

Array element borrowing is supported.

```
scope<'a> {
    let first: &'a mut u32 =
        borrow_mut<'a>(values[0_usize]);

    let second: &'a mut u32 =
        borrow_mut<'a>(values[1_usize]);
}
```

The compiler may establish disjointness when indices are compile-time constants and unequal.

For dynamic indices, the compiler must conservatively assume possible overlap unless a separately verified non-overlap condition exists.

## **8.4 Slices**

Borrowing a slice grants access to its complete represented range.

Two slices must be treated as potentially overlapping unless the compiler can establish otherwise.

Range splitting must use a dedicated operation with a verifiable non-overlap guarantee.

## **8.5 Unions**

Safe disjoint-field borrowing does not apply to unions.

All union fields are treated as overlapping storage.

Access requires unsafe authorization or a separately verified abstraction.

## **8.6 Packed structures**

Packed structure fields may have unaligned representations.

A normal typed reference cannot be created to a potentially unaligned field.

The compiler must reject such reference creation.

Explicit unaligned access operations must be used instead.

# **9. Initialization and partial initialization**

Uninitialized memory is a major source of systems vulnerabilities.

Tether will track initialization at the granularity of individual fields and aggregate elements where possible.

## **9.1 Definite initialization**

Every value read by safe code must be initialized.

```
var count: u64;

count = 10_u64;

use_count(count);
```

Valid.

The following is invalid:

```
var count: u64;

use_count(count);
```

No implicit zero initialization is permitted.

## **9.2 Initialization tracking**

The compiler must track:

- Whether a variable is initialized.
- Whether an aggregate is fully initialized.
- Which fields are initialized.
- Which array elements are initialized when statically tractable.
- Whether a value was moved.
- Whether a value was destroyed.

A variable with uncertain initialization state cannot be read.

## **9.3 Field-by-field initialization**

Partial initialization is permitted.

```
var process: Process;

process.identifier = 10_u64;
process.state = ThreadState::Ready;
process.memory = initialize_memory()?;
```

The compiler must not permit whole-structure access until every required field has been initialized.

Fields with explicitly defined optional initialization semantics may be handled separately in TTH-003.

## **9.4 Partial moves**

Tether 0.1 permits explicit field-level moves only when the compiler can precisely track the resulting initialization state.

Example:

```
let identifier: u64 =
    move process.identifier;
```

After this operation:

- `process.identifier` is uninitialized.
- The remaining fields retain their initialization states.
- The entire structure cannot be accessed as a fully initialized value.
- The moved field cannot be read or destroyed a second time.
- The structure cannot be passed to a function requiring a fully initialized `Process`.

## **9.5 Reinitialization**

A moved or uninitialized field may be assigned a new value.

```
process.identifier = 20_u64;
```

The compiler restores the field's initialized state.

The entire object becomes fully initialized again only when all required fields satisfy their initialization requirements.

## **9.6 No implicit aggregate recovery**

Moving or destroying a field does not cause the compiler to invent a replacement value.

There is no automatic default initialization.

There is no implicit zeroing.

There is no hidden constructor invocation.

# **10. Destruction and resource lifecycle**

Strict resource accounting

Tether must prevent resource leaks as well as memory corruption.

A memory-safe program that permanently loses ownership of file descriptors, device handles, locked resources, or allocated memory is not sufficiently safe for operating-system development.

## **10.1 No implicit destruction**

Tether MUST NOT silently destroy owned values at the end of a scope.

This includes:

- Stack scope exit.
- Function return.
- Conditional branch exit.
- Loop iteration completion.
- Error propagation.
- Ownership-container replacement.

Every non-`Copy` owned value must have an explicitly accounted-for terminal action.

Permitted terminal actions:

| Action                       | Effect                                                    |
| ---------------------------- | --------------------------------------------------------- |
| `move`                       | Transfers ownership                                       |
| `drop`                       | Explicitly destroys a value                               |
| `defer`                      | Transfers ownership into registered cleanup               |
| Explicit consuming operation | Transfers or releases ownership under a declared contract |

A non-`Copy` local value that reaches scope exit without such an action MUST cause a compilation error.

## **10.2 Explicit destruction**

Syntax:

```
drop(move resource);
```

The operation consumes the value exactly once.

A second destruction attempt must be rejected.

```
drop(move resource);
drop(move resource); // Compile-time error.
```

Destruction may invoke a user-defined destruction implementation.

## **10.3 Destruction trait**

Proposed interface:

```
trait Drop {
    fn destroy(
        self: Self
    ) -> ()
    effects {
        memory_write
    };
}
```

This is a consuming operation.

The value is transferred into its destruction implementation.

The implementation must account for all owned resources belonging to the value.

## **10.4 Destruction restrictions**

Destruction implementations:

- MUST NOT panic.
- MUST NOT return an error.
- MUST NOT resurrect the destroyed object.
- MUST NOT access resources already destroyed.
- MUST NOT leave owned child resources unaccounted for.
- MUST declare all effects.
- MUST execute in a deterministic, explicitly specified order.

Fallible operations such as closing a device that may reject a request must be performed explicitly before final destruction.

For example:

```
resource.close()?;

drop(move resource);
```

A failure to close must be represented as an ordinary error, not hidden inside destruction.

## **10.5 Aggregate destruction**

Tether does not automatically invoke destructors recursively.

A resource-containing aggregate must explicitly account for its fields.

```
struct DeviceResources {
    memory: OwnedMemory,
    interrupt: InterruptHandle,
}
```

Its destruction implementation must explicitly release both resources.

The compiler must verify that the destruction implementation consumes every required field.

A type with a destruction implementation cannot be partially moved in Tether 0.1.

This avoids creating an object whose destructor assumes a complete object when some fields have already disappeared.

## **10.6 Mandatory consumption**

Tether introduces the `MustConsume` capability.

A type that represents an externally owned resource or requires a guaranteed cleanup action must implement this capability.

Examples:

- Heap allocation handles.
- File descriptors.
- Device handles.
- Lock guards.
- Interrupt registrations.
- DMA mappings.
- Kernel resource handles.

A `MustConsume` type must have an approved consuming destruction or release operation.

An aggregate containing a `MustConsume` field inherits the obligation unless its ownership is explicitly transferred into another tracked owner.

The compiler MUST reject:

- Silent discarding of a `MustConsume` value.
- Returning from a function while retaining an unaccounted resource.
- Overwriting a live resource.
- Moving a resource into an untracked foreign boundary.
- Destroying a resource more than once.

## **10.7 Deferred cleanup**

The existing `defer` construct is retained.

Example:

```
let resource: DeviceResource =
    acquire_resource()?;

defer release_resource(move resource);
```

Semantics:

1. The cleanup operation is explicitly registered.
2. Ownership transfers to the deferred action.
3. The original binding becomes unavailable.
4. The cleanup executes exactly once.
5. Cleanup executes on every applicable exit from the enclosing scope.

Multiple deferred actions execute in reverse registration order.

Deferred cleanup operations must be non-failing and non-panicking.

Fallible cleanup must use an explicit operation before leaving the scope.

**Important:** `defer` is not an implicit destructor. It is an explicit transfer of ownership into a compiler-managed cleanup obligation.

# **11. Ownership across control flow**

Ownership correctness must hold across every possible execution path.

This is particularly important for kernels, drivers, and concurrent systems.

## **11.1 Conditional branches**

Consider:

```
var buffer: OwnedBuffer;

if (condition) {
    buffer = allocate_buffer()?;
} else {
    buffer = allocate_buffer()?;
}
```

After the conditional, the compiler may establish that `buffer` is initialized on every reachable path.

However:

```
var buffer: OwnedBuffer;

if (condition) {
    buffer = allocate_buffer()?;
}

use_buffer(move buffer);
```

Must be rejected because the value is not initialized on every path.

## **11.2 Ownership state merging**

At control-flow joins, the compiler must establish compatible ownership states.

For every tracked place:

\\[ State\_{\text{merge}}(p) = \bigcap\_{b \in Branches} State_b(p) \\]

Incompatible initialization or ownership states cannot be silently merged into an initialized value.

The compiler must track path-sensitive state where necessary and reject accesses whose validity cannot be established.

## **11.3 Loops**

Every loop back edge must satisfy ownership consistency.

A value cannot be moved during one iteration and then assumed initialized during the next.

The compiler must validate:

- Initialization state.
- Active borrow state.
- Ownership transfers.
- Deferred cleanup obligations.
- Resource consumption.
- Reference validity.

A loop cannot indefinitely accumulate unbounded ownership obligations without explicit resource management.

## **11.4 Error propagation**

Error propagation must preserve ownership validity.

For:

```
let buffer: OwnedBuffer =
    allocate_buffer()?;
```

The compiler must account for all previously acquired resources on the error path.

A `?` operation cannot bypass outstanding ownership obligations.

The compiler must reject an error-propagation path if it would abandon a `MustConsume` resource without an explicit cleanup action.

## **11.5 Returns**

Before a function returns, the compiler must validate all local ownership obligations.

Every non-`Copy` owned value must have been:

- Transferred into the return value.
- Explicitly destroyed.
- Transferred to a deferred cleanup action that executes before function exit.
- Transferred through another approved consuming operation.

No implicit cleanup is permitted.

# **12. Raw pointers and ownership boundaries**

Raw pointers are intentionally outside ordinary borrowing guarantees.

However, Tether must still define how they interact with owned values.

## **12.1 Raw pointers do not establish ownership**

Creating a raw pointer does not:

- Transfer ownership.
- Extend a lifetime.
- Create a valid reference.
- Prevent deallocation.
- Prevent mutation.
- Guarantee initialization.
- Establish exclusive access.

Raw pointers are merely addresses with a declared pointee type and mutability.

## **12.2 Raw pointer creation**

A safe reference may be converted into a raw pointer through an explicitly named operation.

Illustrative syntax:

```
let pointer: *const Buffer =
    raw_ptr(view);
```

The conversion does not extend the reference's lifetime.

The resulting pointer must not be used after the underlying storage becomes invalid.

## **12.3 Raw pointer dereferencing**

```
unsafe {
    let value: u32 =
        pointer.read();
}
```

Unsafe dereferencing must satisfy all applicable requirements:

- Valid allocation or hardware mapping.
- Correct alignment.
- Correct object lifetime.
- Valid initialization.
- Correct mutability.
- Correct aliasing.
- Valid pointer provenance.
- Correct hardware access requirements.

The complete proof obligations will be specified in TTH-010.

## **12.4 Raw pointer aliasing**

Multiple raw pointers may refer to overlapping memory.

This does not grant permission to use them simultaneously.

Every unsafe memory access must establish compatibility with all active safe references and ownership permissions.

An unsafe block cannot invalidate an outstanding safe reference.

The programmer must ensure that raw-pointer operations preserve the invariants promised to safe code.

## **12.5 Raw pointer to reference conversion**

This operation is unsafe.

It requires proof that:

1. The pointer is non-null.
2. The target memory is valid.
3. The target is correctly aligned.
4. The target is initialized.
5. The target remains valid for the requested lifetime.
6. Shared or exclusive aliasing rules are satisfied.
7. The reference does not outlive the allocation.

The compiler must not treat a raw pointer cast as sufficient evidence.

# **13. Interior mutability and special access capabilities**

Tether 0.1 adopts a very restricted interior-mutability policy.

## **13.1 General prohibition**

Mutation through shared references is prohibited.

A shared reference cannot authorize modification of the underlying memory.

This restriction applies recursively to ordinary fields and aggregate values.

## **13.2 Atomics**

Atomic values are a specifically declared exception.

```
let counter: AtomicU64 =
    AtomicU64::new(0_u64);
```

Atomic operations will be governed by TTH-008.

Their synchronization semantics must be explicitly declared.

An atomic operation does not grant permission to mutate unrelated ordinary memory.

## **13.3 Explicit synchronization**

A lock or synchronization object must grant a separately defined access capability.

For example, a valid lock guard may grant exclusive access to protected data.

That capability must be tied to the guard's ownership and lifetime.

The guard cannot be silently copied, discarded, or transferred in violation of its synchronization obligations.

## **13.4 No unrestricted mutable cells**

There will be no unrestricted safe mutable cell abstraction in revision 0.1.

Any future interior-mutability type must specify:

- Its synchronization model.
- Its aliasing rules.
- Its mutation permissions.
- Its interaction with references.
- Its memory-ordering guarantees.
- Its relationship to interrupts and concurrent execution.

# **14. Ownership and Borrow Analysis**

Mandatory compiler subsystem

Tether will implement a dedicated ownership analysis subsystem.

Proposed name:

**TOBA: Tether Ownership and Borrow Analysis**

TOBA is a mandatory compiler component, not an optional optimization or verification pass.

It must establish that every safe memory access is authorized.

## **14.1 TOBA architecture**

**Typed semantic representation**

Explicit source types, places, and declarations

**Control-flow graph construction**

Basic blocks, branches, loops, and exits

**Ownership analysis**

Move state, initialization, destruction, ownership identity

**Loan analysis**

Shared loans, exclusive loans, parent-child relationships

**Place analysis**

Field projections, ranges, memory overlap

**Lifetime analysis**

Scope containment, lifetime bounds, reference validity

**Path-sensitive state validation**

Verify all reachable execution paths

**Ownership-valid intermediate representation**

No unresolved ownership or borrowing violations

## **14.2 Ownership state representation**

For every tracked place, TOBA maintains:

```
OwnershipState {
    initialization_state;
    ownership_identity;
    copy_capability;
    destruction_obligation;
    active_loans;
    deferred_cleanup;
    projection_state;
}
```

The implementation may use different internal data structures, but it must preserve these logical properties.

No runtime ownership structure is required for ordinary statically verified code.

## **14.3 Loan representation**

Every borrow creates a statically identifiable loan.

A loan contains:

```
Loan {
    loan_id;
    borrowed_place;
    permission;
    lifetime;
    parent_loan;
    child_loans;
    reference_handles;
    source_location;
}
```

Permission:

```
Shared
Exclusive
```

Loan identities exist for compiler analysis.

They do not have to exist in generated machine code.

## **14.4 Place-overlap analysis**

TOBA must determine whether two places potentially overlap.

A place consists of:

- A storage root.
- A sequence of projections.
- A set of applicable lifetime and allocation constraints.

Projections include:

- Structure fields.
- Array indices.
- Array ranges.
- Dereferenced references.
- Union members.
- Explicit memory projections.

The analysis must recognize statically disjoint places.

Unknown overlap MUST conservatively be treated as overlap.

The compiler must never assume two locations are disjoint merely because their source expressions look different.

## **14.5 Borrow validation**

On every borrow operation, TOBA must validate:

1. The source place exists.
2. The source place is initialized.
3. Its owner is available.
4. The requested permission is valid.
5. No incompatible active loan exists.
6. The requested lifetime is permitted.
7. The referent outlives the requested lifetime.
8. The source storage cannot be moved or destroyed while borrowed.
9. The operation does not violate an existing parent loan.

Failure of any required condition causes compilation failure.

## **14.6 Move validation**

Before moving a value, TOBA must establish:

- The value is initialized.
- The value has an available owner.
- No conflicting loan is active.
- The value has not already been moved.
- No destruction obligation has already been discharged.
- The move does not violate aggregate destruction requirements.

Moving a value with an active borrow is prohibited.

## **14.7 Control-flow data-flow analysis**

TOBA must analyze all reachable control-flow paths.

This includes:

- Normal execution.
- Conditional branches.
- Loop iterations.
- Early returns.
- Error propagation.
- Break and continue edges.
- Unsafe boundaries.
- Deferred cleanup execution.

The analysis must converge on a valid state or reject the program.

Unknown state must never be treated as initialized or safe.

## **14.8 No last-use borrow inference**

TOBA MUST NOT use last-use analysis to shorten declared lifetimes.

The declared lexical lifetime is authoritative.

Static optimization may eliminate unnecessary operations, but cannot change the source-level validity period of a reference.

## **14.9 Independent verification**

TOBA should eventually support a machine-readable ownership certificate containing:

- Ownership transition records.
- Loan creation and termination records.
- Lifetime containment evidence.
- Place-disjointness results.
- Initialization-state proofs.
- Control-flow consistency results.

An independent checker should be able to validate these records without trusting the entire optimizing compiler.

This is an optional additional assurance mechanism. TOBA itself remains mandatory.

# **15. Formal ownership model**

We should establish a mathematical model before treating TOBA as complete.

## **15.1 Memory locations**

Let:

\\[ \mathcal{P} = \\{p_1,p_2,\ldots,p_n\\} \\]

represent the set of statically tracked memory places.

Define an overlap relation:

\\[ Overlap(p_i,p_j) \\]

This relation must be:

- Symmetric.
- Reflexive.
- Conservative when exact disjointness is unknown.

Two places are considered disjoint only when the compiler can establish that they cannot designate overlapping storage.

## **15.2 Ownership function**

Define:

\\[ Owner : \mathcal{P} \rightarrow \mathcal{O} \cup \\{\bot\\} \\]

Where:

- \\(\mathcal{O}\\) is the set of ownership identities.
- \\(\bot\\) represents no initialized owner.

For every initialized non-duplicable object:

\\[ Owner(p) \neq \bot \\]

An ownership transfer changes the owner identity associated with the source and destination without creating a duplicate owner.

## **15.3 Loan function**

Define:

\\[ Loans(p) = \\{l_1,l_2,\ldots,l_k\\} \\]

Each loan has a permission:

\\[ Permission(l) \in \\{Shared,Exclusive\\} \\]

For every place and its overlapping projections, the following constraints must hold:

\\[ \neg\left( Shared(p) \land Exclusive(p) \right) \\]

\\[ ExclusiveCount(p)\leq 1 \\]

Every active loan must also satisfy:

\\[ Lifetime(l) \subseteq Lifetime(Referent(l)) \\]

An exclusive parent loan may be suspended by a valid child reborrow, but it cannot be used while that child remains active.

## **15.4 Initialization function**

Define:

\\[ Init(p)\in \\{Uninitialized,Initialized,Destroyed\\} \\]

A safe read is valid only when:

\\[ Init(p)=Initialized \\]

and the accessing reference or owner holds the required permission.

A move transitions the source:

\\[ Initialized \rightarrow Uninitialized \\]

A destruction operation transitions:

\\[ Initialized \rightarrow Destroyed \\]

A successful initialization transitions:

\\[ Uninitialized \rightarrow Initialized \\]

The compiler must reject invalid state transitions.

## **15.5 State-transition preservation**

Every valid Tether operation must preserve the ownership invariants.

Let \\(S\\) be the program's ownership state and \\(op\\) a permitted operation.

Then:

\\[ Valid(S)\land Precondition(op,S) \implies Valid(Transition(S,op)) \\]

This becomes a fundamental proof obligation for the ownership implementation.

## **15.6 Safety theorem target**

The desired theorem is:

> Every execution of a well-typed, ownership-checked safe Tether program performs memory accesses only through valid, initialized, appropriately authorized references or owners, subject to the validity contracts of external and unsafe operations.

This theorem depends on the soundness of the language implementation, runtime environment, target ABI, and compiler trusted computing base.

It must be formally established rather than assumed.

# **16. Concurrency and execution-context boundaries**

Ownership and borrowing must also protect concurrent execution.

TTH-008 will define the complete concurrency memory model, but TTH-004 establishes these foundational restrictions.

1. Ordinary references cannot be transferred between independent execution contexts without an explicit concurrency capability.
2. Exclusive references cannot be duplicated or independently shared.
3. Shared references do not automatically establish thread safety.
4. Moving an owned object between execution contexts requires the applicable `Send` capability.
5. Sharing an object requires the applicable `Sync` capability or an explicitly synchronized access abstraction.
6. Interrupt handlers cannot retain ordinary references beyond their authorized execution lifetime.
7. DMA and device access require explicit hardware-memory authorization.

The ownership checker must not treat single-threaded borrow validity as proof of concurrent safety.

# **17. FFI ownership boundaries**

Foreign code is outside the ordinary Tether ownership model unless its interface establishes an enforceable contract.

## **17.1 Ownership transfer**

A Tether-owned resource passed to C or Rust must use an explicitly declared transfer policy.

Possible policies:

- Borrowed for the duration of the call.
- Ownership transferred to the foreign implementation.
- Ownership retained by Tether.
- Ownership shared through a separately specified mechanism.

## **17.2 Foreign retention**

A foreign function must not retain a borrowed pointer beyond its declared lifetime.

Any interface that permits retention must explicitly transfer ownership or define a longer-lived external resource contract.

## **17.3 Foreign release**

Foreign code cannot silently deallocate Tether-owned memory.

A deallocation operation must use the allocator or release mechanism that owns the allocation.

## **17.4 Unsafe foreign interfaces**

An external function whose ownership behavior cannot be fully established must be treated as unsafe to call.

A safe wrapper may be provided only after its obligations have been established.

# **18. LLVM integration and zero-cost implementation**

The ownership system must not impose unnecessary runtime overhead.

## **18.1 Compile-time ownership enforcement**

The following properties must be enforced before LLVM lowering:

| Property                        | Runtime cost |
| ------------------------------- | ------------ |
| Ownership identity              | Zero         |
| Move validation                 | Zero         |
| Copy validation                 | Zero         |
| Borrow validation               | Zero         |
| Lifetime validation             | Zero         |
| Reborrow validation             | Zero         |
| Aliasing validation             | Zero         |
| Initialization analysis         | Zero         |
| Destruction obligation checking | Zero         |
| Field-disjointness analysis     | Zero         |

All are compiler responsibilities.

## **18.2 LLVM aliasing metadata**

Tether may exploit its ownership guarantees to improve LLVM optimization.

However, compiler-generated LLVM metadata must be sound.

In particular:

- `noalias` may only be emitted when its complete LLVM aliasing requirements are satisfied.
- `nonnull` may only be emitted for proven non-null pointers.
- `dereferenceable` requires an established validity and size guarantee.
- Alignment metadata requires proven alignment.
- Lifetime intrinsics must not be used to extend the source-level validity of references.
- Pointer provenance must remain valid across optimization.

The compiler must never manufacture aliasing guarantees simply because a source declaration uses `&mut`.

## **18.3 Optimization preservation**

Every LLVM transformation must preserve the memory-access guarantees established by TOBA.

Tether must also test optimized and unoptimized builds against the same ownership conformance suite.

An optimization that introduces an invalid access is a compiler correctness defect.

## **18.4 No mandatory runtime borrow checking**

Tether 0.1 will not require runtime borrow counters, reference-counting structures, or runtime lifetime metadata.

Optional runtime instrumentation may be provided for debugging, but ordinary release builds must not depend on it.

# **19. Compiler diagnostics**

TOBA must produce precise diagnostics.

Proposed error identifiers:

| Code         | Description                                   |
| ------------ | --------------------------------------------- |
| TTH-E004-001 | Use after move                                |
| TTH-E004-002 | Invalid ownership transfer                    |
| TTH-E004-003 | Unauthorized implicit copy                    |
| TTH-E004-004 | Invalid shared borrow                         |
| TTH-E004-005 | Conflicting mutable borrow                    |
| TTH-E004-006 | Shared and exclusive loan conflict            |
| TTH-E004-007 | Reference outlives referent                   |
| TTH-E004-008 | Invalid reborrow                              |
| TTH-E004-009 | Parent reference used while suspended         |
| TTH-E004-010 | Direct owner access during active borrow      |
| TTH-E004-011 | Uninitialized read                            |
| TTH-E004-012 | Invalid partial move                          |
| TTH-E004-013 | Double destruction                            |
| TTH-E004-014 | Unconsumed resource                           |
| TTH-E004-015 | Invalid deferred cleanup                      |
| TTH-E004-016 | Invalid raw-pointer reference construction    |
| TTH-E004-017 | Aliasing violation                            |
| TTH-E004-018 | Invalid lifetime relationship                 |
| TTH-E004-019 | Invalid concurrent ownership transfer         |
| TTH-E004-020 | Invalid destruction implementation            |
| TTH-E004-021 | Borrow of invalid storage                     |
| TTH-E004-022 | Invalid ownership state at control-flow merge |

Example:

```
TTH-E004-005: Conflicting mutable borrow.

File: kernel/memory.tth
Line: 82
Column: 17

Existing loan:
    &'a mut PageDescriptor

Existing location:
    process.memory.pages[4]

Conflicting operation:
    borrow_mut<'b>(
        process.memory.pages[4]
    )

Reason:
    The requested mutable borrow overlaps an existing
    exclusive loan.

Resolution:
    End the existing borrow before creating another,
    or establish that the requested memory places
    are disjoint.
```

Diagnostics SHOULD identify the original borrow, not just the statement where the conflict was discovered.

# **20. Conformance and adversarial testing**

TTH-004 requires considerably more than ordinary unit tests.

The compiler must test both individual ownership rules and interactions between them.

## **20.1 Mandatory test matrix**

| ID           | Test                                                 | Expected                                       |
| ------------ | ---------------------------------------------------- | ---------------------------------------------- |
| OWN-TEST-001 | Single ownership                                     | Accept                                         |
| OWN-TEST-002 | Duplicate ownership transfer                         | Reject                                         |
| OWN-TEST-003 | Explicit Copy of Copy type                           | Accept                                         |
| OWN-TEST-004 | Copy of non-Copy type                                | Reject                                         |
| OWN-TEST-005 | Explicit move                                        | Accept                                         |
| OWN-TEST-006 | Use after move                                       | Reject                                         |
| OWN-TEST-007 | Shared borrowing                                     | Accept                                         |
| OWN-TEST-008 | Multiple shared borrows                              | Accept                                         |
| OWN-TEST-009 | Exclusive borrowing                                  | Accept                                         |
| OWN-TEST-010 | Multiple overlapping exclusive borrows               | Reject                                         |
| OWN-TEST-011 | Shared/exclusive overlap                             | Reject                                         |
| OWN-TEST-012 | Explicit reborrow                                    | Accept                                         |
| OWN-TEST-013 | Reborrow beyond parent lifetime                      | Reject                                         |
| OWN-TEST-014 | Parent use during child exclusive borrow             | Reject                                         |
| OWN-TEST-015 | Borrow of uninitialized data                         | Reject                                         |
| OWN-TEST-016 | Borrow of moved data                                 | Reject                                         |
| OWN-TEST-017 | Borrow of destroyed data                             | Reject                                         |
| OWN-TEST-018 | Reference outliving storage                          | Reject                                         |
| OWN-TEST-019 | Valid disjoint field borrowing                       | Accept                                         |
| OWN-TEST-020 | Overlapping field borrowing                          | Reject                                         |
| OWN-TEST-021 | Proven disjoint constant indices                     | Accept                                         |
| OWN-TEST-022 | Potentially overlapping dynamic indices              | Reject unless proven disjoint                  |
| OWN-TEST-023 | Partial initialization                               | Accept when properly tracked                   |
| OWN-TEST-024 | Invalid partial destruction                          | Reject                                         |
| OWN-TEST-025 | Unconsumed resource                                  | Reject                                         |
| OWN-TEST-026 | Explicit destruction                                 | Accept                                         |
| OWN-TEST-027 | Double destruction                                   | Reject                                         |
| OWN-TEST-028 | Deferred cleanup                                     | Accept                                         |
| OWN-TEST-029 | Missing error-path cleanup                           | Reject                                         |
| OWN-TEST-030 | Raw-pointer reference creation without authorization | Reject                                         |
| OWN-TEST-031 | Invalid pointer alignment                            | Reject                                         |
| OWN-TEST-032 | Unsafe aliasing that invalidates safe references     | Reject or require a valid alternative contract |
| OWN-TEST-033 | Ownership across loop iterations                     | Verify all paths                               |
| OWN-TEST-034 | Ownership across conditional branches                | Verify all paths                               |
| OWN-TEST-035 | Invalid ownership across FFI                         | Reject                                         |
| OWN-TEST-036 | Invalid cross-thread reference transfer              | Reject                                         |

## **20.2 Property-based testing**

We should additionally generate random programs containing:

- Nested structures.
- Mixed ownership transfers.
- Multiple borrow scopes.
- Nested reborrows.
- Branch-dependent initialization.
- Partial moves.
- Repeated destruction attempts.
- Nested deferred cleanup.
- Dynamic array indexing.
- Complex control-flow graphs.

The compiler must never accept a program that violates the formal ownership model.

## **20.3 Differential testing**

We should eventually maintain an independent reference ownership checker.

The production TOBA implementation and reference checker should be run against the same generated programs.

Disagreements must be investigated.

Neither implementation should be treated as automatically authoritative merely because it is the more complicated one.

## **20.4 Compiler fuzzing**

The following should receive dedicated fuzzing:

- Ownership transitions.
- Loan creation and expiration.
- Lifetime scopes.
- CFG state merging.
- Place overlap analysis.
- Partial initialization.
- Deferred cleanup lowering.
- Unsafe boundary verification.

A compiler crash is a defect, but silently accepting an unsafe program is a much more severe defect.

# **21. TTH-004 amendments to earlier specifications**

TTH-004 exposes several places where the initial TTH-002 and TTH-003 syntax needs tightening.

These changes should be incorporated rather than allowing contradictory language rules to accumulate.

## **21.1 TTH-002 grammar amendments**

New reserved keywords:

```
scope
copy
```

New constructs:

```
lifetime_scope =
    "scope", "<", lifetime_parameter_list, ">", block ;

lifetime_parameter_list =
    lifetime_parameter,
    { ",", lifetime_parameter } ;

copy_expression =
    "copy", "(", expression, ")" ;
```

Borrow operations use explicit lifetime arguments:

```
borrow::<'a>(value)
borrow_mut::<'a>(value)
reborrow::<'b>(reference)
reborrow_mut::<'b>(reference)
```

The ownership termination operation is:

```
end_borrow(move reference);
```

The destruction operation is:

```
drop(move value);
```

Lifetime bounds must also be added to generic constraint grammar:

```
lifetime_bound =
    lifetime, ":", lifetime ;
```

## **21.2 Explicit value access**

TTH-004 establishes an additional strictness rule:

**A named place cannot be silently loaded as a value.**

A named value must be accessed through one of these operations:

| Syntax                    | Meaning                                |
| ------------------------- | -------------------------------------- |
| `copy(value)`             | Explicit duplication of a `Copy` value |
| `move value`              | Explicit ownership transfer            |
| `borrow::<'a>(value)`     | Explicit shared borrow                 |
| `borrow_mut::<'a>(value)` | Explicit exclusive borrow              |

This also applies to primitive values.

For example:

```
var counter: u64 = 0_u64;

counter = copy(counter) + 1_u64;
```

Rather than silently reading and copying `counter`.

This rule makes data movement visible in source code.

It is deliberately stricter than ordinary systems languages.

## **21.3 TTH-003 amendments**

TTH-003 must explicitly establish:

- Copy operations are syntactically explicit.
- Non-Copy values cannot be implicitly duplicated.
- All reference lifetimes must be named.
- Reborrowing must be explicit.
- References cannot be implicitly dereferenced.
- `MustConsume` is a resource-accounting capability.
- Types with destruction obligations cannot be silently discarded.
- Types implementing `Drop` cannot undergo partial moves.
- A safe reference's existence does not automatically establish concurrency safety.

# **22. Open design questions**

TTH-004 establishes the principal ownership model, but several details need dedicated specifications or further resolution.

| ID             | Question                                               | Importance |
| -------------- | ------------------------------------------------------ | ---------- |
| TTH-004-OQ-001 | Exact reference and allocation provenance model        | Critical   |
| TTH-004-OQ-002 | Formal rules for overlapping dynamic memory ranges     | Critical   |
| TTH-004-OQ-003 | Self-referential structures and pinned allocations     | Critical   |
| TTH-004-OQ-004 | Ownership-aware closure and callback captures          | High       |
| TTH-004-OQ-005 | Ownership transfer through asynchronous operations     | High       |
| TTH-004-OQ-006 | Destruction implementation verification                | Critical   |
| TTH-004-OQ-007 | Ownership semantics of memory-mapped hardware          | Critical   |
| TTH-004-OQ-008 | Borrowing across interrupts and execution contexts     | Critical   |
| TTH-004-OQ-009 | Safe APIs for split mutable slices                     | High       |
| TTH-004-OQ-010 | Ownership proofs at FFI boundaries                     | Critical   |
| TTH-004-OQ-011 | Reentrant operations and temporary access capabilities | High       |
| TTH-004-OQ-012 | Interaction with lock-free data structures             | High       |

Some of these will depend on TTH-005 and TTH-008.

## **22.1 My recommendations**

**Self-referential structures:** Prohibit them in safe Tether 0.1 unless a dedicated pinned-storage abstraction proves address stability.

**Dynamic memory ranges:** Treat unknown overlap as overlap. Never optimize based on speculative non-overlap.

**Callbacks:** Require explicit ownership and lifetime declarations for every captured value.

**Interrupts:** Treat interrupt execution as a distinct access and synchronization context.

**Destruction:** Require explicit resource-accounting verification for all destruction implementations.

**FFI:** An external function that might retain a pointer must never be exposed as an ordinary safe borrowed call without an independently established lifetime contract.

# **23. Final architectural commitments**

## **TTH-004 established design**

Core ownership model established

**Ownership**

- Affine ownership.
- One logical owner per owned value.
- Explicit moves.
- Explicit copies, including primitive values.
- Explicit resource consumption.
- No implicit destruction.

**Borrowing**

- Shared immutable references.
- Exclusive mutable references.
- Explicit borrow creation.
- Explicit reborrowing.
- Explicit reference dereferencing.
- Explicit early loan termination.
- No implicit borrowing.

**Lifetimes**

- Named lifetimes everywhere.
- No lifetime elision.
- Explicit lexical lifetime scopes.
- No last-use inference.
- No reference escaping its referent's lifetime.

**Aliasing**

- Strict exclusive-access model.
- Multiple compatible shared references.
- No overlapping mutable references.
- Owner suspension during active borrows.
- Field-sensitive disjoint access.
- Conservative unknown-overlap handling.
- No unrestricted interior mutability.

**Resource management**

- Mandatory resource accounting.
- Explicit destruction.
- Explicit deferred cleanup.
- No automatic destructors.
- No silent resource loss.
- Verified ownership transitions across control flow.

**Compiler**

- Mandatory TOBA.
- Path-sensitive ownership analysis.
- Explicit loan tracking.
- Static lifetime verification.
- Initialization-state verification.
- Sound LLVM alias metadata.
- Zero mandatory runtime borrow-checking overhead.

# **24. Updated specification registry**

| ID      | Specification                                 | Status                           |
| ------- | --------------------------------------------- | -------------------------------- |
| TTH-001 | Language Philosophy and Safety Guarantees     | Established                      |
| TTH-002 | Lexical Structure and Grammar                 | Established, amendments required |
| TTH-003 | Type System and Type Inference                | Established, amendments required |
| TTH-004 | Ownership, Borrowing, Lifetimes, and Aliasing | Established, details remain open |
| TTH-005 | Memory Model and Allocation                   | Next                             |
| TTH-006 | Contracts and Formal Verification             | Pending                          |
| TTH-007 | Effect System and Execution Semantics         | Pending                          |
| TTH-008 | Concurrency and Atomic Memory Model           | Pending                          |
| TTH-009 | Error Handling and Failure Semantics          | Pending                          |
| TTH-010 | Unsafe Operations and Trusted Computing Base  | Pending                          |


# **TTH-005: Memory Model, Allocation, Storage, and Memory Provenance**



Foundational specification

Revision 0.1

Strict safety profile



**Project:** Tether\
**Specification:** TTH-005\
**Subject:** Memory Representation, Allocation, Storage, Provenance, and Memory Safety\
**Dependencies:** TTH-001 through TTH-004\
**Backend:** LLVM

## **1. Purpose**

TTH-005 defines how Tether programs interact with memory.

It establishes the rules governing:

- Memory addresses.
- Allocated storage.
- Object creation and initialization.
- Object lifetime.
- Stack allocation.
- Static storage.
- Heap allocation.
- Region-based allocation.
- Physical memory.
- Virtual memory.
- Memory-mapped hardware.
- DMA.
- Pointer provenance.
- Memory permissions.
- Memory deallocation.
- Allocation failure.
- Memory safety verification.

This specification is particularly important because Tether is intended for operating systems, kernels, hypervisors, firmware, and device drivers.

Those environments require direct control over memory, but direct control must not mean uncontrolled access.

### **1.1 Fundamental principle**

> An address is not an object. An allocated object is not automatically initialized. A pointer is not automatically valid. A valid pointer does not automatically authorize access.

Tether shall model these concepts independently.

For example, possessing the numerical value `0x1000` does not establish that:

- Memory exists at that address.
- The memory belongs to the current process.
- A valid object exists there.
- The object is initialized.
- The address is correctly aligned.
- The current execution context may access it.
- The address has valid provenance.

Every operation must establish the necessary conditions.

## **1.2 Non-negotiable requirements**

| ID      | Requirement                                                      | Classification |
| ------- | ---------------------------------------------------------------- | -------------- |
| MEM-001 | Memory addresses and pointers are distinct concepts              | Mandatory      |
| MEM-002 | Allocated storage and initialized objects are distinct           | Mandatory      |
| MEM-003 | Every object has a defined storage lifetime                      | Mandatory      |
| MEM-004 | Safe references must have valid provenance                       | Mandatory      |
| MEM-005 | Safe memory accesses must be bounds-checked or statically proven | Mandatory      |
| MEM-006 | Allocation strategy must be explicit                             | Mandatory      |
| MEM-007 | Allocation failure must have defined semantics                   | Mandatory      |
| MEM-008 | Uninitialized memory cannot be read safely                       | Mandatory      |
| MEM-009 | Deallocation requires valid ownership                            | Mandatory      |
| MEM-010 | Use-after-free is prohibited                                     | Mandatory      |
| MEM-011 | Double deallocation is prohibited                                | Mandatory      |
| MEM-012 | Invalid pointer arithmetic is prohibited in safe code            | Mandatory      |
| MEM-013 | Alignment requirements must be enforced                          | Mandatory      |
| MEM-014 | Memory permissions must be enforced                              | Mandatory      |
| MEM-015 | Executable and writable memory must be separated by default      | Mandatory      |
| MEM-016 | Hardware memory must be distinct from ordinary RAM               | Mandatory      |
| MEM-017 | DMA ownership must be explicit                                   | Mandatory      |
| MEM-018 | Memory reclamation must respect outstanding references           | Mandatory      |
| MEM-019 | Memory-management operations must declare effects                | Mandatory      |
| MEM-020 | Memory safety cannot depend on optimization settings             | Mandatory      |

# **2. The Tether memory object model**

Tether will define five distinct layers of memory identity.

**1. Numerical address**

An integer representing an address in a specified address space.

**2. Memory mapping or allocation**

A valid range of storage associated with an allocator, mapping, or storage region.

**3. Object**

A typed entity whose storage, representation, and lifetime are established.

**4. Initialization state**

Whether the object's value or particular subobjects are initialized and valid.

**5. Access authorization**

An owner, valid reference, hardware capability, or explicitly authorized unsafe operation.

These layers must not be collapsed into one concept.

## **2.1 Numerical addresses**

A numerical address represents a location in an identified address space.

It may be represented by a fixed-width unsigned integer or an explicitly defined address type.

Examples:

```
newtype PhysicalAddress = u64;
newtype VirtualAddress = u64;
newtype IoPortAddress = u16;
```

These types are nominally distinct.

The compiler must reject accidental substitution between them.

A numerical address does not grant access to memory.

## **2.2 Allocated storage**

Allocated storage is a range of bytes whose existence and validity have been established by an allocation or mapping operation.

An allocation must identify:

- Its address space.
- Its base location.
- Its size.
- Its alignment.
- Its allocation source.
- Its owner.
- Its lifetime.
- Its memory permissions.
- Its reclamation mechanism.

An allocation may contain no initialized Tether objects.

## **2.3 Typed objects**

A typed object exists when the language has established that an appropriate storage range contains an object of the declared type.

Object creation and initialization are separate operations.

For example, obtaining 4096 bytes does not automatically create an initialized object of type `Buffer<4096>`.

The programmer must explicitly establish the object and its initialization state.

## **2.4 Initialization state**

Every object or tracked subobject must have an initialization state.

The initial states are:

| State                  | Meaning                                                       |
| ---------------------- | ------------------------------------------------------------- |
| `Unallocated`          | No valid storage exists                                       |
| `Uninitialized`        | Storage exists, but no valid initialized value is established |
| `PartiallyInitialized` | Only certain fields or elements are initialized               |
| `Initialized`          | A valid value is established                                  |
| `Destroyed`            | The object's value has been destroyed                         |
| `Deallocated`          | The underlying storage is no longer valid                     |

A safe read is permitted only for initialized objects.

`Destroyed` and `Deallocated` are distinct states. An object can be destroyed while its underlying allocation remains available for reuse.

## **2.5 Access authorization**

A valid object does not automatically authorize arbitrary access.

Access must comply with TTH-004.

The compiler must establish:

- Ownership or borrow validity.
- Initialization.
- Lifetime.
- Alignment.
- Bounds.
- Provenance.
- Mutability permission.
- Execution-context permissions.

Hardware accesses require additional authorization under this specification.

# **3. Address spaces**

Tether will explicitly distinguish memory address spaces.

## **3.1 Address-space classes**

The initial language defines:

| Address space   | Purpose                            |
| --------------- | ---------------------------------- |
| `Virtual`       | CPU-visible virtual addresses      |
| `Physical`      | Physical RAM addresses             |
| `Device`        | Device memory and device apertures |
| `IoPort`        | Port-mapped I/O addresses          |
| `KernelVirtual` | Kernel virtual address space       |
| `UserVirtual`   | User-process virtual address space |

These names describe logical address-space categories. The target architecture and operating-system configuration determine their concrete representation.

## **3.2 Address-space identity**

An address from one address space cannot be used as an address from another.

For example:

```
let physical: PhysicalAddress =
    PhysicalAddress::new(0x1000_u64);

let virtual_address: VirtualAddress =
    VirtualAddress::new(0x1000_u64);
```

Both values may contain identical bits.

They are not interchangeable.

A physical address must not be dereferenced as a virtual pointer.

A virtual address must not be interpreted as a physical address without an explicit translation operation.

## **3.3 Explicit address conversion**

Address conversion must occur through an operation that establishes the relevant relationship.

For example:

```
let physical: PhysicalAddress =
    translate_to_physical(mapping, virtual_address)?;
```

The operation must declare the required memory-management effects.

A translation operation does not necessarily establish that a page is accessible or that a typed object exists there.

## **3.4 Address-space qualifiers**

Every pointer type must identify its address space.

Illustrative syntax:

```
*const[KernelVirtual] u8

*mut[UserVirtual] u8

*mut[Device] u32
```

A pointer without an established address-space identity cannot be used for safe dereferencing.

The default address space for ordinary references is the address space of the referent, but the compiler must preserve that information internally.

## **3.5 Address arithmetic**

Address arithmetic and pointer arithmetic are separate operations.

A numerical address can be calculated using explicitly permitted integer arithmetic.

However, the resulting number does not automatically acquire pointer provenance or memory-access authorization.

Pointer arithmetic is governed by Section 13.

# **4. Storage classes**

Tether retains the five memory-management strategies established in TTH-001.

They have different allocation, ownership, and reclamation rules.

| Storage class | Lifetime                            | Reclamation                              |
| ------------- | ----------------------------------- | ---------------------------------------- |
| Static        | Program or module lifetime          | Explicit shutdown or process termination |
| Stack         | Lexical activation lifetime         | Explicit scope cleanup                   |
| Region        | Region lifetime                     | Explicit region destruction              |
| Heap          | Allocated object lifetime           | Explicit deallocation                    |
| Hardware      | Mapping or device-resource lifetime | Explicit unmapping or hardware release   |

## **4.1 Storage versus physical placement**

The storage class describes the language-level lifetime and management model.

It does not require a particular machine location in every case.

For example:

- A compiler may keep a stack-local value in a register.
- A heap allocator may use a physical page pool.
- A region may use a contiguous allocation or a collection of pages.
- Static storage may be relocated by the loader.
- Hardware mappings may refer to physical device memory.

Optimizations may change implementation details as long as they preserve observable storage semantics.

## **4.2 Ordinary local values**

An ordinary `let` or `var` binding creates a lexically scoped language value.

Its physical representation may be held in registers or memory as determined by the compiler.

Ordinary local values do not imply heap allocation.

When a value needs an addressable storage location because of an explicit borrow or another language operation, the compiler may materialize appropriate storage without changing the value's lifetime or ownership semantics.

For storage whose stack placement is itself important, Tether provides explicit stack-storage declarations.

## **4.3 No implicit heap allocation**

No ordinary declaration or expression may silently request heap storage.

Heap allocation must use an explicit allocator operation.

A container's construction must declare whether it uses:

- Inline storage.
- Stack storage.
- Static storage.
- Region storage.
- Heap storage.

The container cannot silently switch allocation strategy.

# **5. Stack allocation**

## **5.1 Stack-storage declarations**

Tether provides explicit stack allocation.

Illustrative syntax:

```
stack let buffer: Buffer<4096_usize>;
```

This requests stack-backed storage with the declared lifetime.

The compiler must account for:

- Required object size.
- Required alignment.
- Stack-frame requirements.
- Lifetime.
- Initialization state.
- Destruction obligations.

## **5.2 Stack allocation limits**

The compiler must statically calculate stack requirements wherever possible.

Dynamic stack allocations must specify an explicit upper bound.

Example:

```
stack let buffer: [u8; 4096_usize];
```

The compiler must reject a declaration whose statically determinable size exceeds the configured stack allocation budget.

Where exact stack consumption depends on target layout or calling convention, the compiler must report the calculated or bounded value for the selected target.

## **5.3 Dynamic stack allocation**

Tether 0.1 should prohibit unbounded dynamic stack allocation.

A bounded dynamic allocation MAY be supported:

```
stack_alloc::<u8, 16384_usize>(requested_size)?;
```

The operation must:

1. Verify that the requested size does not exceed the bound.
2. Verify alignment.
3. Establish a valid stack allocation.
4. Return an explicit allocation result.
5. Maintain lexical lifetime restrictions.

It must not silently overflow the stack.

## **5.4 Stack exhaustion**

Stack exhaustion must have defined behavior.

Tether must not assume that a stack is infinite or that every target provides automatic stack-growth protection.

The compiler and runtime configuration must specify one of:

- Statically bounded stack usage.
- Guard-page-protected stack growth.
- Explicit stack-extension operations.
- A target-specific stack-failure mechanism.

For kernels and interrupt handlers, statically bounded stack usage is strongly preferred.

## **5.5 Stack destruction**

Stack-backed objects become invalid when their storage lifetime ends.

Before that point:

- All outstanding references must end.
- All required resource destruction must occur.
- All deferred cleanup obligations must be discharged.
- No pointer may be retained beyond the storage lifetime.

Tether does not automatically destroy resource-bearing objects on stack-scope exit.

The programmer must explicitly account for their lifecycle under TTH-004.

# **6. Static storage**

Static storage provides objects whose storage duration spans the lifetime of the relevant program or module.

## **6.1 Static declarations**

Example:

```
static KERNEL_VERSION: u32 = 1_u32;

static PAGE_SIZE: usize = 4096_usize;
```

Static declarations MUST:

- Specify their complete type.
- Have explicitly established initialization.
- Have statically defined storage duration.
- Declare their mutability.
- Satisfy the target's alignment requirements.

## **6.2 Static initialization**

Static initialization must be deterministic.

The initial specification permits:

- Compile-time constant initialization.
- Explicit linker-provided initialization.
- Explicit runtime initialization functions.

Dynamic initialization must not happen invisibly before program entry.

For operating systems, the initialization order must be explicitly controlled.

## **6.3 Mutable static storage**

Mutable static storage requires explicit declaration:

```
static mut INTERRUPT_COUNT: u64 = 0_u64;
```

Access to mutable static storage is unsafe unless it uses an explicitly synchronized abstraction.

The compiler must not treat mutable globals as ordinary immutable shared references.

## **6.4 Zero initialization**

A zero-filled static region does not automatically mean every possible Tether type stored inside it is valid.

The compiler must establish that the zero representation is valid for the declared type.

This is especially important for:

- Enumerations.
- References.
- Non-null pointer wrappers.
- Structures containing validity-constrained fields.
- Resource handles.
- Types with custom representation requirements.

Zeroing memory and initializing an object are different operations.

## **6.5 Static resource destruction**

Static resource-bearing objects require explicit shutdown procedures when their resources must be released.

There is no implicit global destructor execution order.

Tether shall not rely on unspecified module initialization or destruction ordering.

# **7. Heap allocation**

Explicit allocation only

Heap allocation must always identify its allocator and allocation semantics.

## **7.1 Allocator abstraction**

Tether defines an allocator interface.

Illustrative syntax:

```
trait Allocator {
    fn allocate(
        self: &mut Self,
        size: usize,
        alignment: usize
    ) -> Result<RawAllocation, AllocationError>
    effects {
        allocation,
        memory_write
    };

    fn deallocate(
        self: &mut Self,
        allocation: RawAllocation
    ) -> ()
    effects {
        deallocation,
        memory_write
    };
}
```

The allocator interface must establish:

- Size requirements.
- Alignment requirements.
- Allocation domain.
- Ownership.
- Failure semantics.
- Deallocation compatibility.

The example is an interface sketch. The final allocator contract must also prevent double deallocation and incompatible allocator use.

## **7.2 Explicit heap allocation**

A typed heap allocation must be explicit.

```
let buffer: Owned<Buffer, Heap> =
    heap.allocate_value::<Buffer>(initial_value)?;
```

The returned object has explicit ownership.

The allocation operation must declare its effects.

No type constructor, container operation, or generic abstraction may silently allocate heap memory.

## **7.3 Raw storage allocation**

Tether also needs allocation of storage that has not yet been initialized as a typed object.

Illustrative syntax:

```
let allocation: Owned<Block<Uninitialized>, Heap> =
    heap.allocate_layout::<4096_usize, 64_usize>()?;
```

The returned block represents raw storage.

It is not an initialized object of an arbitrary type.

A typed object must subsequently be established through an explicit initialization operation.

This separation is essential for:

- Kernel allocators.
- Page tables.
- Object pools.
- Slab allocators.
- Network buffers.
- Firmware structures.
- DMA buffers.

## **7.4 Allocation failure**

Allocation must return an explicit result.

```
let allocation: Result<OwnedBuffer, AllocationError> =
    heap.allocate_value::<OwnedBuffer>(initial_value);
```

Allocation MUST NOT:

- Silently return null in place of an owned object.
- Silently substitute a smaller allocation.
- Silently switch to another memory domain.
- Abort execution through an undocumented mechanism.
- Assume unlimited memory.

The programmer must handle or explicitly propagate allocation failure.

## **7.5 Deallocation**

Deallocation must consume the exact allocation handle.

```
heap.deallocate(move allocation);
```

The operation must verify:

- The allocation belongs to the specified allocator.
- The allocation has not already been released.
- No live object remains within the released storage.
- No valid references or loans remain.
- All mandatory resource destruction has occurred.
- The deallocation size and alignment match the allocation contract.

A pointer alone is insufficient authorization to deallocate.

## **7.6 Reallocation**

Reallocation is an explicit operation.

```
let resized: Result<OwnedBuffer, AllocationError> =
    heap.reallocate::<2048_usize>(move buffer);
```

Reallocation may move storage.

Therefore, the operation invalidates the old allocation identity and establishes a new one.

All outstanding references and pointers into the original allocation must be absent before reallocation.

On failure, the allocator must have a precisely defined preservation guarantee.

The recommended default is:

**Failure leaves the original allocation and its contents owned and valid.**

This permits reliable error recovery.

## **7.7 Zero-sized allocations**

Tether must define zero-sized allocation semantics.

The initial recommendation is:

- Zero-sized values may exist without consuming physical storage.
- A zero-sized heap allocation must not claim ownership of a real byte range.
- Its allocation identity must remain distinct where identity is observable.
- Deallocation must not release unrelated storage.
- Pointer arithmetic must not use a zero-sized allocation to establish access to arbitrary memory.

# **8. Region-based allocation**

Hybrid memory strategy

Regions provide grouped allocation and deterministic bulk reclamation.

They are especially useful in operating systems, where subsystems frequently have predictable construction and destruction phases.

Examples:

- Boot-time allocations.
- Process initialization.
- Request processing.
- Temporary kernel operations.
- Driver initialization.
- Per-CPU scratch storage.

## **8.1 Region creation**

Illustrative syntax:

```
let region: Region<4096_usize> =
    Region::create()?;
```

A region must have:

- A declared capacity or capacity policy.
- An allocation strategy.
- An alignment policy.
- An explicit lifetime.
- An owner.
- A destruction procedure.

## **8.2 Region allocation**

```
let buffer: Owned<Buffer, RegionStorage> =
    region.allocate_value::<Buffer>(initial_value)?;
```

Region allocation must not silently fall back to heap allocation.

Insufficient capacity must return an explicit failure.

## **8.3 Region lifetime**

Every region has a unique lifetime.

Objects allocated inside it cannot outlive it.

For example:

```
scope<'r> {
    let region: Region<'r, 65536_usize> =
        Region::create()?;

    let buffer: Owned<Buffer, Region<'r>> =
        region.allocate_value::<Buffer>(initial_value)?;

    // Use buffer.
}
```

The exact generic representation may be refined, but the lifetime relationship is mandatory.

## **8.4 Region destruction**

Region destruction requires:

1. No outstanding references into the region.
2. No active loans.
3. No live independently owned objects backed by the region.
4. All required destructors to have executed.
5. All region-owned resources to have been accounted for.
6. No active device or DMA ownership.
7. No outstanding operation capable of accessing the region.

Destruction must be explicit:

```
region.destroy(move region);
```

The operation cannot proceed while any of its prerequisites remain unsatisfied.

## **8.5 Region allocation strategies**

Tether should initially support these region implementations:

| Strategy           | Behavior                                    |
| ------------------ | ------------------------------------------- |
| Linear region      | Sequential allocation                       |
| Bump region        | Constant-time cursor advancement            |
| Fixed-block region | Allocation from predefined blocks           |
| Segmented region   | Allocation across multiple storage segments |

A compiler does not need to know which physical algorithm is used to enforce region lifetime safety.

The chosen strategy must be exposed through the allocator's documented performance contract.

## **8.6 Individual destruction within regions**

Bulk region reclamation does not authorize skipping required object destruction.

An object with a `MustConsume` obligation must be explicitly destroyed or have ownership transferred before region destruction.

Trivially disposable objects may be reclaimed by the region without individual resource cleanup.

This distinction must be represented by type capabilities, not programmer convention.

## **8.7 Region reset**

Resetting a region invalidates every object allocated within it.

Therefore, reset must have the same outstanding-reference and resource-accounting requirements as destruction.

The region's allocation epoch must advance after a successful reset.

Pointers and handles from previous epochs must not become valid again merely because the same numerical addresses are reused.

# **9. Allocation capabilities and memory domains**

A major requirement for Tether is to prevent an allocator from being used for memory it cannot correctly manage.

## **9.1 Typed allocator capabilities**

Every allocator must declare its supported memory domain.

Proposed domains:

```
KernelHeap
UserHeap
PhysicalFrames
VirtualMappings
DeviceMemory
DmaCoherent
DmaNonCoherent
StackStorage
StaticStorage
```

An allocator cannot silently convert one domain into another.

For example, a `UserHeap` allocator cannot be passed where a `PhysicalFrames` allocator is required.

## **9.2 Allocation constraints**

Allocators must declare their guarantees.

| Property            | Example                                             |
| ------------------- | --------------------------------------------------- |
| Alignment           | 16-byte aligned                                     |
| Contiguity          | Virtually contiguous                                |
| Physical contiguity | Physically contiguous                               |
| Zero initialization | Guaranteed or not guaranteed                        |
| Access permissions  | Read/write                                          |
| Allocation bound    | Maximum number of blocks                            |
| Failure behavior    | Explicit allocation error                           |
| Thread safety       | Requires synchronization or internally synchronized |

The language type system may encode these properties when statically known.

## **9.3 Real-time allocation restrictions**

Tether should support allocation-free execution regions.

Example:

```
fn interrupt_handler()
effects {
    memory_read,
    memory_write,
    interrupt
}
{
    // Heap allocation prohibited by the function's
    // execution and effect contract.
}
```

A function declared allocation-free must not call operations that can dynamically allocate.

The compiler must verify this through effect propagation.

## **9.4 Bounded allocation**

For real-time and kernel execution, the compiler must support statically bounded allocation policies.

These may declare:

- Maximum allocation size.
- Maximum allocation count.
- Maximum allocator operations.
- Maximum stack consumption.
- Whether allocation can block.
- Whether allocation can trigger page faults.

This is important for predictable execution, not merely memory safety.

# **10. Object creation and initialization**

This section defines when allocated bytes become a valid Tether object.

## **10.1 Storage does not imply object existence**

An allocation provides storage.

It does not necessarily provide a valid initialized object.

For example:

```
let allocation: Owned<Block<Uninitialized>, Heap> =
    heap.allocate_layout::<4096_usize, 16_usize>()?;
```

This allocation contains storage, but no initialized `Buffer` object has been established.

Reading from it as a `Buffer` is prohibited.

## **10.2 Typed initialization**

Object initialization must be explicit.

```
let object: Owned<Buffer, Heap> =
    allocation.initialize::<Buffer>(initial_value)?;
```

The operation must establish:

- Sufficient storage size.
- Correct alignment.
- Valid representation.
- Valid initialization of all required fields.
- Correct object provenance.
- Correct ownership.
- Correct lifetime.

The compiler must reject initialization into insufficient or incorrectly aligned storage.

## **10.3 Initialization state tracking**

Initialization analysis must be field-sensitive.

For example:

```
struct Device {
    identifier: u32,
    address: u64,
    enabled: bool,
}
```

An object with only `identifier` initialized cannot be accessed as a fully initialized `Device`.

The compiler may permit access to the initialized field through an explicitly authorized partial-object operation.

Ordinary whole-object reads remain prohibited.

## **10.4 Explicit uninitialized storage**

Tether requires an explicit type for storage that intentionally contains no initialized value.

Proposed type:

```
Uninit<T>
```

Example:

```
let storage: Uninit<Device> =
    Uninit::<Device>::allocate_in(region)?;
```

This type does not provide ordinary access to `Device`.

It provides only the permitted initialization operations.

## **10.5 Writing into uninitialized storage**

Initialization must use a consuming or state-transitioning operation.

Illustrative syntax:

```
let initialized: Device =
    storage.write(initial_device);
```

After this operation:

- The storage contains a valid `Device`.
- The `Uninit<Device>` handle is consumed.
- A valid initialized object is established.
- The resulting object receives an ownership identity.

Writing into already initialized storage must use a separate replacement operation.

## **10.6 Partial initialization**

Partial initialization is permitted only through explicit field or element operations.

The compiler must track the initialization status of each subobject.

For aggregate initialization, the transition to `Initialized` occurs only when every required subobject has been established.

## **10.7 Initialization failure**

If initialization can fail, its failure semantics must be explicit.

The compiler must know whether:

- The original storage remains uninitialized.
- Some subobjects were initialized and require destruction.
- The allocation remains owned.
- The allocation may be safely reused.

A failed initializer must not leave an ambiguous ownership state.

## **10.8 Zero initialization**

Zero initialization is a distinct operation.

```
let allocation: Owned<Block<Uninitialized>, Heap> =
    heap.allocate_zeroed::<4096_usize, 16_usize>()?;
```

This establishes zeroed bytes, not necessarily a valid typed object.

A subsequent typed initialization must still validate the target type's representation.

For a type whose every zeroed bit pattern is valid, a separately specified initialization operation may establish the object without writing every byte again.

The compiler must never infer that arbitrary types are valid when zero-filled.

## **10.9 Validity invariants**

Every Tether type must have an explicitly defined set of valid values or representations.

For example:

- Every bit pattern is valid for `u8`.
- Only `true` and `false` representations are valid for `bool`.
- Only declared variants are valid for an enumeration.
- A reference must represent a valid referent.
- A non-null pointer wrapper cannot represent a null pointer.

The compiler must prevent safe code from creating invalid representations.

## **10.10 Initialization and resource ownership**

Initializing a resource-bearing object establishes its destruction obligations.

The resulting object must be fully accounted for under TTH-004.

A partially initialized aggregate may not be treated as having completed its normal resource lifecycle.

# **11. Object layout and alignment**

Tether must define object size, alignment, and field placement independently from logical type identity.

## **11.1 Object size**

Every `Sized` object must have a determinable size for its target compilation.

```
const DEVICE_SIZE: usize =
    size_of::<Device>();
```

The size must include all required padding and representation storage.

The compiler must account for:

- Field sizes.
- Field alignment.
- Aggregate padding.
- Representation attributes.
- Target-specific layout requirements.

## **11.2 Object alignment**

Every object has a required alignment.

An object's starting address must satisfy:

\\[ Address(object) \bmod Alignment(object)=0 \\]

The compiler and allocator must enforce this requirement.

A mismatch cannot be silently ignored.

## **11.3 Field alignment**

Every field must satisfy the alignment requirements of its declared type, unless an explicitly defined packed representation is used.

References to unaligned fields are prohibited.

## **11.4 Explicit alignment attributes**

Tether retains:

```
@align(64_usize)
struct CacheLine {
    value: u64,
}
```

The compiler must reject:

- Zero alignment.
- Non-power-of-two alignment where the target ABI requires a power of two.
- Unsupported target alignment.
- Alignment weaker than a required representation constraint.
- Alignment arithmetic overflow.

## **11.5 Packed representations**

Packed structures require explicit representation attributes.

```
@repr(packed(1_usize))
struct WireHeader {
    identifier: u16,
    length: u32,
}
```

A packed structure must not receive ordinary references to potentially unaligned fields.

Explicit unaligned read and write operations must be used.

## **11.6 Layout compatibility**

Two types with identical size and alignment are not necessarily layout-compatible.

Nominal identity remains separate from representation identity.

Tether must not infer type compatibility from equal sizes.

## **11.7 Layout stability**

Default structure layout is not guaranteed to remain stable across compiler versions.

External formats and stable binary interfaces must use explicitly specified representations.

This rule applies to:

- C structures.
- Disk structures.
- Network packets.
- Firmware interfaces.
- Hardware descriptors.
- Persistent kernel data.
- Cross-language shared memory.

# **12. Memory permissions and protection**

Memory permissions are a first-class part of Tether's memory model.

## **12.1 Permission classes**

Tether defines the following basic permissions:

| Permission | Meaning                    |
| ---------- | -------------------------- |
| `Read`     | Read memory                |
| `Write`    | Modify memory              |
| `Execute`  | Execute instructions       |
| `Map`      | Establish a mapping        |
| `Unmap`    | Remove a mapping           |
| `Protect`  | Change mapping permissions |

These permissions are distinct.

Owning an allocation does not automatically grant every possible permission.

## **12.2 Read-only memory**

Read-only memory cannot be modified through safe access.

A read-only view must not become mutable without an explicit authorized permission transition.

## **12.3 Writable memory**

Writable memory permits modification subject to the ownership and aliasing rules.

A write-permission mapping does not authorize conflicting safe references.

Hardware permissions and language-level access permissions are separate requirements.

Both must be satisfied.

## **12.4 Executable memory**

Executable memory must be explicitly declared or created through a privileged memory-management operation.

Ordinary heap allocations MUST NOT be executable.

Ordinary writable memory MUST NOT silently acquire execute permission.

## **12.5 Write XOR Execute**

Tether adopts W^X as its default memory-protection policy:

\\[ Writable \land Executable = False \\]

A memory mapping cannot simultaneously possess ordinary write and execute permissions.

Exceptions, when required by a specialized execution environment, must use a dedicated privileged operation with an explicit security contract.

## **12.6 Permission transitions**

Changing memory permissions requires an explicit operation.

Illustrative syntax:

```
mapping.protect::<ReadOnly>()?;
```

The operation must verify:

- Mapping ownership.
- Page alignment.
- Mapping boundaries.
- Current execution context.
- Required privilege.
- Outstanding access restrictions.
- Hardware support.

A successful transition must update the language-level permission capability.

## **12.7 Hardware enforcement**

Where hardware memory protection is available, the operating-system implementation must ensure that its software permission model and hardware page-table permissions remain consistent.

The language cannot assume hardware protection merely because a type says `ReadOnly`.

## **12.8 Permission revocation**

Revoking access must account for:

- Outstanding references.
- Outstanding mappings.
- TLB entries.
- Concurrent execution contexts.
- Device access.
- DMA activity.
- Page-table synchronization.

An address must not be reclaimed while the hardware or another execution context may still access it.

The exact synchronization protocol belongs to TTH-008 and the operating-system memory-management interface.

# **13. Pointer provenance and arithmetic**

Critical safety boundary

Pointer provenance is one of the most important components of Tether's design.

An ordinary integer cannot establish authority to access arbitrary memory.

## **13.1 Provenance model**

Every valid Tether pointer must be associated with a provenance identity.

Provenance establishes the relationship between a pointer and the allocation or mapping from which its access permission originates.

A pointer's logical identity includes:

- Address space.
- Numerical address.
- Provenance identity.
- Allocation or mapping bounds.
- Referent type.
- Access permissions.
- Required alignment.
- Validity lifetime.

These are abstract semantic properties.

They need not all be stored as runtime metadata.

## **13.2 Provenance inheritance**

A pointer derived through permitted pointer arithmetic retains its original provenance.

A pointer derived from a reference inherits the underlying access restrictions.

A new allocation establishes a new provenance identity.

Reusing the same numerical address does not resurrect the provenance of an earlier allocation.

This is essential for preventing stale pointers from becoming valid merely because an allocator reuses memory.

## **13.3 Strict pointer provenance**

Tether adopts a strict provenance model.

Integer-to-pointer conversion does not automatically create valid provenance.

For example:

```
let address: usize = 0x1000_usize;

let pointer: *mut u32 =
    address as *mut u32;
```

This must not create an authorized pointer.

The operation may be syntactically available within unsafe code as an address reinterpretation, but the resulting pointer cannot be dereferenced until an appropriate provenance and mapping authorization have been established.

## **13.4 Exposed addresses**

Tether may expose a pointer's numerical address:

```
let address: usize =
    pointer.expose_address();
```

The resulting integer contains address information, not access authorization.

Recovering pointer access requires a separately established capability.

The compiler must not treat an integer round-trip as proof that provenance was preserved.

## **13.5 Pointer arithmetic**

Pointer arithmetic is restricted to the bounds of the original allocation or mapping.

For an allocation spanning:

\\[ [base, base+size) \\]

permitted pointer positions include the valid object range and, where appropriate, the one-past-the-end position.

A one-past-the-end pointer may be used for valid range comparisons and iteration termination, but never dereferenced.

All arithmetic must avoid overflow.

## **13.6 Cross-allocation pointer arithmetic**

Pointer arithmetic cannot move a pointer from one allocation into another allocation merely because the numerical addresses happen to be adjacent.

Adjacent storage does not establish shared provenance.

## **13.7 Pointer comparisons**

Pointer equality and ordering require explicit semantics.

- Equality may compare address and provenance according to the pointer category.
- Ordering is only defined for pointers within an appropriate common allocation or ordering domain.
- Unrelated pointers cannot be treated as members of one valid memory range merely because their numerical addresses are comparable.

## **13.8 Pointer casts**

Pointer casts must preserve or explicitly change the required properties.

A cast must not silently:

- Change address-space identity.
- Create alignment guarantees.
- Establish a valid object.
- Extend a lifetime.
- Establish new provenance.
- Increase access permissions.

Reinterpretation of an incompatible pointer type is unsafe.

## **13.9 Provenance recovery for OS development**

Operating systems need to establish access to memory whose addresses originate outside ordinary allocations.

Examples:

- Firmware-provided memory maps.
- Physical memory frames.
- Device apertures.
- Bootloader memory.
- Hypervisor-provided mappings.

Tether will support explicit privileged operations for these cases.

Illustrative operation:

```
let mapping: Result<PhysicalMapping<u8>, MappingError> =
    physical_memory.map::<u8>(
        physical_address,
        mapping_length,
        MemoryPermissions::ReadWrite
    );
```

This operation must require an appropriate memory-management capability.

The capability establishes authority to map the requested address range.

The operation must validate the memory map, size, alignment, permissions, and architecture-specific requirements.

A numerical address alone is insufficient.

# **14. Physical memory and virtual memory**

Tether must support operating-system memory management directly.

Physical memory and virtual memory are distinct resources with different ownership and access rules.

## **14.1 Physical memory**

Physical memory represents actual machine memory locations or frames.

Tether provides nominal physical-memory abstractions:

```
newtype PhysicalFrameNumber = u64;

newtype PhysicalAddress = u64;
```

A physical frame must be obtained through an authorized physical memory manager.

A numerical physical address does not grant permission to read or write that frame.

## **14.2 Physical frame allocation**

Illustrative interface:

```
trait PhysicalFrameAllocator {
    fn allocate(
        self: &mut Self,
        count: usize,
        alignment: usize
    ) -> Result<OwnedFrames, FrameAllocationError>
    effects {
        allocation,
        memory_write
    };

    fn release(
        self: &mut Self,
        frames: OwnedFrames
    ) -> ()
    effects {
        deallocation,
        memory_write
    };
}
```

An allocated frame collection must explicitly describe:

- Number of frames.
- Frame size.
- Physical alignment.
- Contiguity guarantees.
- Allocation owner.
- Memory classification.
- Reclamation requirements.

## **14.3 Contiguous allocation**

Physical contiguity must be distinguished from virtual contiguity.

A virtually contiguous allocation does not guarantee physically contiguous storage.

Tether must provide separate allocation constraints:

```
VirtualContiguous
PhysicalContiguous
ScatterGather
```

A function requiring physically contiguous memory must not accept an allocation that only guarantees virtual contiguity.

This is especially important for DMA and device drivers.

## **14.4 Virtual memory**

Virtual memory mappings establish a relationship between virtual address ranges and backing memory.

A mapping must specify:

- Virtual base address.
- Mapped size.
- Backing resource.
- Backing offset.
- Page permissions.
- Memory attributes.
- Address-space identity.
- Mapping lifetime.

The backing resource may be:

- Physical frames.
- File-backed storage.
- Shared memory.
- Device memory.
- Another explicitly supported memory source.

## **14.5 Mapping ownership**

A virtual mapping is an independently managed resource.

Creating a mapping does not transfer ownership of its backing frames unless the operation explicitly specifies that transfer.

Removing a mapping does not necessarily deallocate the backing frames.

These are separate operations.

## **14.6 Page sizes**

The language must not assume a universal page size.

Supported page sizes are target- and platform-dependent.

The memory-management library must expose supported page sizes as explicit target capabilities.

For example:

```
let page_size: usize =
    memory_system.base_page_size();
```

The compiler may specialize code when page-size information is a compile-time target constant.

## **14.7 Page-table operations**

Page-table modification requires an explicit privileged capability.

It must establish:

- Correct entry representation.
- Valid physical frame references.
- Permitted access permissions.
- Correct page size.
- Valid address-space ownership.
- Required synchronization.
- Required translation-cache invalidation.

Ordinary typed memory writes must not silently acquire page-table authority.

## **14.8 Mapping reclamation**

A mapping cannot be reclaimed while any authorized access or outstanding hardware translation may still refer to it.

The operating system must account for:

- CPUs executing within the address space.
- TLB entries.
- Cached page-walk information.
- Concurrent mappings.
- Device mappings.
- Outstanding DMA.

The exact invalidation and synchronization protocols will be specified in TTH-008 and the architecture-specific memory-management interfaces.

# **15. Memory-mapped I/O**

Hardware access boundary

Memory-mapped hardware is not ordinary RAM.

Tether must make that distinction impossible to ignore in safe APIs.

## **15.1 Device memory**

Device memory may have:

- Read side effects.
- Write side effects.
- Restricted access widths.
- Required access ordering.
- Nonstandard caching behavior.
- Device-specific alignment.
- Hardware-defined access semantics.

Consequently, ordinary memory references must not be used as unrestricted device-access interfaces.

## **15.2 MMIO handles**

Tether shall introduce a dedicated MMIO abstraction.

Illustrative syntax:

```
let registers: Mmio<DeviceRegisters, ReadWrite> =
    device.map_registers(
        base_address,
        register_size
    )?;
```

This produces an MMIO capability, not an ordinary `&mut DeviceRegisters`.

## **15.3 MMIO reads and writes**

```
let status: u32 =
    registers.read_volatile::<u32>(STATUS_REGISTER)?;

registers.write_volatile::<u32>(
    CONTROL_REGISTER,
    CONTROL_ENABLE
)?;
```

MMIO operations must declare:

- Access width.
- Required alignment.
- Read/write permission.
- Volatile behavior.
- Memory ordering requirements.
- Device memory attributes.

## **15.4 No ordinary references to MMIO**

Tether 0.1 prohibits ordinary shared and mutable references to MMIO registers.

An MMIO handle provides the permitted operations.

This prevents ordinary optimizations from:

- Removing hardware-visible writes.
- Combining register accesses.
- Caching device register values across required reads.
- Reordering operations contrary to device requirements.

## **15.5 Volatile semantics**

Volatile operations guarantee their specified observable access behavior.

However, volatile does not automatically provide:

- Atomicity.
- Mutual exclusion.
- CPU memory ordering.
- Device synchronization.
- DMA synchronization.

These are separate requirements.

The compiler MUST NOT represent volatile access as an ordinary non-volatile load or store.

## **15.6 Memory attributes**

MMIO mappings must specify the target memory attributes.

Examples include:

- Uncacheable.
- Device memory.
- Write-combining where supported and explicitly permitted.
- Architecture-specific ordered device memory.

The compiler and operating-system library must not assume that ordinary cacheable RAM semantics apply.

## **15.7 Register-specific access restrictions**

Some hardware registers have special behavior.

Examples:

- Read-to-clear registers.
- Write-one-to-clear registers.
- Write-only registers.
- Read-only status registers.
- Registers requiring paired access.
- Registers that prohibit repeated reads.

These should be represented by distinct interfaces or access capabilities rather than a generic unrestricted structure.

## **15.8 Device lifetime**

An MMIO handle becomes invalid when its mapping is removed or its device-access authority is revoked.

The compiler must prevent safe use after unmapping.

# **16. DMA and device-visible memory**

DMA introduces a second actor that can access memory independently of the CPU.

Tether must represent this explicitly.

## **16.1 DMA allocation**

DMA buffers require dedicated allocation capabilities.

```
let buffer: DmaBuffer<NetworkDevice, u8> =
    dma_allocator.allocate::<4096_usize>()?;
```

The allocation must declare:

- Device compatibility.
- DMA addressability.
- Physical contiguity or scatter/gather support.
- Required alignment.
- Cache coherence properties.
- Ownership protocol.
- Mapping lifetime.

## **16.2 CPU and device ownership**

A DMA buffer must have an explicit ownership state.

Proposed states:

```
CpuOwned
DeviceOwned
Transitioning
Completed
Released
```

The CPU must not freely modify a buffer while the device owns the relevant memory range.

Similarly, the device must not retain access after CPU ownership has been reclaimed.

## **16.3 Ownership transfer**

Submitting a DMA operation transfers access authority to the device.

Illustrative syntax:

```
let submission: DmaSubmission<NetworkDevice> =
    device.submit_dma(move buffer)?;
```

The original buffer becomes unavailable for CPU mutation.

The device submission object represents the outstanding device access obligation.

## **16.4 DMA completion**

Ownership returns only after completion has been established.

```
let buffer: DmaBuffer<NetworkDevice, u8> =
    submission.complete()?;
```

Completion must validate the device's completion protocol.

A timeout does not automatically prove that the device has stopped accessing memory.

Cancellation must have a separately defined hardware protocol.

## **16.5 Cache coherency**

Tether distinguishes:

- Coherent DMA.
- Non-coherent DMA.

For non-coherent DMA, explicit cache synchronization operations may be required.

Examples:

```
buffer.sync_for_device()?;

buffer.sync_for_cpu()?;
```

These operations must be tied to the ownership transition and architecture-specific cache behavior.

Calling a synchronization operation at an invalid point must be rejected.

## **16.6 DMA lifetime**

A DMA buffer cannot be deallocated or unmapped while an external device may still access it.

This requirement remains mandatory even if all CPU references have ended.

Hardware ownership is an independent reclamation constraint.

## **16.7 DMA and safe references**

Tether must not permit ordinary safe references to a device-owned mutable DMA region.

CPU access resumes only after the required completion and synchronization protocol has established that the device no longer has conflicting access.

This is a particularly important separation between language-level borrowing and hardware-level ownership.

# **17. Memory reclamation and deallocation**

Memory reclamation must be distinct from object destruction.

## **17.1 Two-phase lifecycle**

Tether adopts a two-phase model:

**Phase 1: Object destruction**

Destroy initialized objects and discharge resource obligations.

**Phase 2: Storage reclamation**

Release the underlying allocation or memory mapping.

Destroying an object does not necessarily release its memory.

Releasing storage invalidates all objects and pointers backed by that storage.

## **17.2 Deallocation prerequisites**

Before an allocation can be deallocated, the compiler or authorized runtime operation must establish:

1. The allocation is still live.
2. The caller possesses the correct ownership capability.
3. No initialized resource-bearing object remains.
4. No mandatory destruction obligation remains.
5. No active safe reference remains.
6. No relevant raw-pointer operation remains outstanding under its contract.
7. No device or DMA access remains active.
8. The allocator and size metadata are valid.
9. The allocation is being released through its authorized allocator.

## **17.3 Allocation generations**

Every allocation identity must be distinct from previous allocations occupying the same numerical address.

Conceptually:

```
Address: 0x1000
Allocation generation: 17
```

After deallocation and reuse:

```
Address: 0x1000
Allocation generation: 18
```

Pointers from generation 17 must not gain validity merely because generation 18 occupies the same address.

Generation identity is a semantic property. Runtime generation counters are not mandatory.

## **17.4 Memory pools**

Tether should support explicit memory pools.

A pool must declare:

- Its storage source.
- Capacity.
- Allocation policy.
- Alignment.
- Object-size classes.
- Thread-safety guarantees.
- Reclamation mechanism.

Pool allocation must preserve normal ownership and provenance rules.

## **17.5 Memory quarantine**

For security-sensitive builds, the allocator MAY support quarantine.

Quarantined allocations are not immediately reusable.

This can reduce exploitation opportunities associated with rapid address reuse.

Quarantine is an optional allocator policy and must not be required for the zero-cost baseline.

## **17.6 Concurrent reclamation**

TTH-005 does not itself permit reclamation while concurrent access may be possible.

TTH-008 must define the synchronization mechanisms for reclamation across execution contexts.

Candidates include:

- Reference-counted ownership where explicitly requested.
- Epoch-based reclamation.
- Hazard pointers.
- Read-copy-update.
- Explicit quiescent-state protocols.

These mechanisms must be independently specified. Merely choosing one does not automatically make its use safe.

# **18. Allocation failure and memory faults**

Memory failure must have defined behavior.

Tether distinguishes expected resource exhaustion from invalid memory access and hardware faults.

## **18.1 Allocation failure**

All potentially failing allocation operations must return an explicit error.

Proposed error categories:

```
enum AllocationError {
    OutOfMemory,
    CapacityExceeded,
    InvalidAlignment,
    SizeOverflow,
    AddressSpaceExhausted,
    UnsupportedMemoryDomain,
    Fragmentation,
    PermissionDenied,
}
```

The precise set may vary by allocator, but failures must not be hidden.

## **18.2 Integer overflow in allocation calculations**

Allocation calculations must use checked arithmetic.

For example, calculating:

\\[ Size = Count \times ElementSize \\]

must establish:

\\[ Count \times ElementSize \leq usize::MAX \\]

before requesting the allocation.

The compiler must never allow overflow to produce an undersized allocation that is subsequently treated as large enough.

## **18.3 Stack exhaustion**

Stack exhaustion must have a defined failure mechanism.

A kernel function with a statically bounded stack requirement that exceeds its permitted budget must fail compilation under the configured stack limit.

Runtime stack exhaustion must produce a defined target-specific fault or failure path.

## **18.4 Page faults**

Page faults are hardware events, not automatically memory-safety violations.

Tether distinguishes:

- Valid demand-paging faults.
- Permission faults.
- Unmapped-address faults.
- Guard-page faults.
- Hardware-reported memory faults.

The operating system determines how these events are handled.

However, safe Tether code must never use a page fault as a substitute for ordinary bounds checking or initialization checking.

## **18.5 Access violations**

An operation that violates memory permissions must not be treated as a valid memory access.

Hardware protection mechanisms should reject it where available.

A language-level contract may establish additional conditions, but cannot substitute for hardware enforcement.

## **18.6 No silent recovery**

The compiler and runtime must not silently transform an invalid memory operation into an unrelated valid operation.

Examples of prohibited recovery:

- Returning arbitrary zero data after an invalid read.
- Returning an unrelated address after allocation failure.
- Silently switching memory domains.
- Ignoring an invalid deallocation.
- Treating a stale pointer as valid because its address was reused.

# **19. Memory safety and access invariants**

The following invariants must hold for every safe memory operation.

## **19.1 Read invariant**

A safe read from a place \\(p\\) requires:

\\[ Allocated(p) \\]

\\[ Initialized(p) \\]

\\[ InBounds(p) \\]

\\[ Aligned(p) \\]

\\[ ProvenanceValid(p) \\]

\\[ ReadAuthorized(p) \\]

All conditions must hold simultaneously.

## **19.2 Write invariant**

A safe ordinary write requires:

\\[ Allocated(p) \\]

\\[ Writable(p) \\]

\\[ InBounds(p) \\]

\\[ Aligned(p) \\]

\\[ ProvenanceValid(p) \\]

\\[ WriteAuthorized(p) \\]

The write must also preserve the type's validity invariants.

## **19.3 Object destruction invariant**

A valid destruction operation requires:

\\[ Initialized(p) \land Owned(p) \land NoActiveLoans(p) \\]

All mandatory resource obligations must be discharged by the operation.

## **19.4 Storage reclamation invariant**

A valid reclamation operation requires:

\\[ NoLiveObjects(p) \land NoSafeReferences(p) \land NoOutstandingHardwareAccess(p) \\]

The allocator must also establish that the caller has authority to release the storage.

## **19.5 Permission invariant**

A memory access must be consistent with both its language-level authorization and the hardware mapping permissions.

For example, a writable Rust-like reference cannot override a read-only page-table mapping.

Likewise, a writable page-table mapping does not authorize conflicting safe mutable references.

## **19.6 No safety-by-assumption**

All these invariants must be checked by one or more of:

- Static compiler analysis.
- Explicitly verified contracts.
- Hardware access controls.
- A designated trusted operation with documented obligations.

An undocumented assumption is not sufficient.

# **20. Memory and effect-system integration**

TTH-005 must integrate with TTH-007.

Memory operations introduce effects that must be visible in function signatures.

Proposed memory effects:

| Effect              | Meaning                            |
| ------------------- | ---------------------------------- |
| `memory_read`       | Reads ordinary memory              |
| `memory_write`      | Writes ordinary memory             |
| `allocation`        | Creates allocated storage          |
| `deallocation`      | Releases storage                   |
| `mapping`           | Establishes a memory mapping       |
| `unmapping`         | Removes a memory mapping           |
| `memory_protect`    | Changes mapping permissions        |
| `io_read`           | Reads device or port I/O           |
| `io_write`          | Writes device or port I/O          |
| `dma_submit`        | Transfers device access authority  |
| `dma_complete`      | Reclaims device access authority   |
| `cache_maintenance` | Performs explicit cache operations |

Example:

```
fn allocate_page(
    allocator: &mut PhysicalFrameAllocator
) -> Result<OwnedFrames, FrameAllocationError>
effects {
    allocation,
    memory_write
}
{
    return allocator.allocate(
        1_usize,
        PAGE_ALIGNMENT
    );
}
```

Effects must propagate through function calls.

An allocation-free function cannot call an allocator unless its effect contract explicitly permits the allocation.

A function that only reads ordinary memory must not silently perform device I/O.

The effect checker must distinguish ordinary memory accesses from hardware accesses.

# **21. LLVM backend integration**

Tether's memory model must remain authoritative when translated into LLVM IR.

LLVM is not permitted to redefine Tether's object validity, ownership, provenance, or safety semantics.

## **21.1 Address-space lowering**

Tether memory address spaces should map to LLVM address spaces where the target supports the relevant distinctions.

For example:

| Tether category             | LLVM treatment                                         |
| --------------------------- | ------------------------------------------------------ |
| Ordinary virtual memory     | Target default address space                           |
| Device memory               | Target-specific address space where appropriate        |
| Specialized hardware memory | Target-specific address space where supported          |
| Physical addresses          | Integer or architecture-specific representation        |
| MMIO access                 | Explicit volatile operations through approved lowering |

Physical addresses must not automatically become dereferenceable LLVM pointers.

## **21.2 Opaque pointer handling**

LLVM's opaque pointer representation does not eliminate Tether's source-level type distinctions.

The frontend must preserve:

- Pointee type.
- Alignment.
- Address-space identity.
- Provenance.
- Bounds.
- Mutability.
- Object lifetime.
- Access permissions.

These must be represented in the compiler's own typed intermediate representation before lowering.

## **21.3 Memory intrinsic restrictions**

The compiler may generate LLVM memory intrinsics for appropriate operations.

However, it must establish all required preconditions.

For example:

- `memcpy` requires valid non-overlapping source and destination ranges.
- `memmove` permits overlapping ranges.
- `memset` writes bytes but does not automatically establish arbitrary typed initialization.
- Lifetime intrinsics must not authorize access outside the object's language-level lifetime.

The compiler must distinguish byte-level storage operations from typed object operations.

## **21.4 LLVM alignment assumptions**

Alignment metadata must be emitted only when alignment has been proven.

The backend must never attach an alignment guarantee merely because the source type usually has that alignment.

Packed storage, unsafe foreign memory, and untrusted hardware mappings require separate treatment.

## **21.5 LLVM aliasing and provenance**

The backend must use aliasing metadata only when the complete required guarantees have been established.

The compiler must not assume that:

- Different source variable names imply disjoint memory.
- Different nominal types imply non-aliasing.
- Different pointers imply non-aliasing.
- A mutable reference automatically proves every backend aliasing restriction.

## **21.6 Allocation lowering**

Tether allocation operations may lower to:

- Explicit allocator calls.
- Target-specific runtime functions.
- Kernel-provided allocation interfaces.
- Statically reserved storage.
- Dedicated architecture instructions where applicable.

No mandatory general-purpose memory allocator is required by the language.

## **21.7 Optimization requirements**

The optimizer may eliminate memory operations only when it proves that the resulting program preserves the source-level semantics.

It must not:

- Eliminate required volatile MMIO operations.
- Reorder device accesses contrary to their contract.
- Remove initialization writes required by observable behavior.
- Assume invalid pointer values cannot occur across unsafe boundaries.
- Extend object lifetimes through unsupported transformations.
- Reintroduce use-after-free behavior through code motion.

## **21.8 LLVM version management**

Tether should target the newest supported stable LLVM release through an explicit compatibility policy.

The compiler must pin an exact LLVM revision for each compiler release, maintain a supported-release matrix, and run the complete memory-safety and backend conformance suite before upgrading.

LLVM upgrades must not automatically change Tether language semantics.

LLVM verification passes should be part of the backend pipeline, but LLVM verification alone does not establish Tether memory safety.

# **22. Amendments to TTH-002, TTH-003, and TTH-004**

TTH-005 establishes several additional syntax and semantic requirements.

These amendments must be integrated into the earlier specifications.

## **22.1 TTH-002 grammar amendments**

Add the following reserved keywords:

```
stack
scope
region
```

Additional proposed operations:

```
allocate
deallocate
initialize
uninitialize
destroy
map
unmap
protect
```

The grammar should support explicit stack declarations:

```
stack let buffer: [u8; 4096_usize];
```

And explicit storage initialization:

```
let value: Buffer =
    storage.write(initial_value);
```

The precise parsing rules must be defined in the next grammar revision.

## **22.2 TTH-003 type-system amendments**

Add these foundational types:

```
Uninit<T>
Block<T, Domain>
Owned<T, Domain>
Region<'r, Capacity>
PhysicalAddress
VirtualAddress
PhysicalFrameNumber
DeviceAddress
DmaBuffer<Device, T>
Mmio<T, Access>
```

These are proposed built-in or standard-library abstractions. They must not all be treated as compiler magic.

Only the compiler-defined properties necessary for soundness should receive privileged status.

The remainder should be ordinary types whose contracts and implementations can be examined.

## **22.3 TTH-004 ownership amendments**

The ownership model must recognize:

- Allocation ownership.
- Object ownership.
- Region ownership.
- Mapping ownership.
- Device ownership.
- DMA ownership.

These ownership categories must not be conflated.

For example, owning a virtual mapping is not necessarily equivalent to owning its physical backing frames.

Deallocation must consume the appropriate allocation or mapping capability.

## **22.4 TTH-004 destruction clarification**

TTH-004's intended destruction operation is non-failing and non-panicking.

The final syntax should be:

```
drop(move resource);
```

Fallible release operations must happen separately:

```
resource.close()?;

drop(move resource);
```

This avoids ambiguous behavior when resource cleanup fails.

# **23. Formal memory model**

Tether needs a mathematical memory model that can be used by:

- The compiler's static analyses.
- The optional formal verification engine.
- The independent ownership checker.
- Runtime memory-management components.
- Compiler backend verification.
- Architecture-specific memory implementations.

This model must not depend on one particular allocator implementation.

## **23.1 Memory universe**

Define the memory universe:

\\[ \mathcal{M} = \\{M_1,M_2,\ldots,M_n\\} \\]

Each memory object has a unique semantic identity.

A memory object is described by:

\\[ M=(A,S,L,P,I,O,G) \\]

Where:

| Symbol  | Meaning                |
| ------- | ---------------------- |
| \\(A\\) | Address-space identity |
| \\(S\\) | Storage extent         |
| \\(L\\) | Storage lifetime       |
| \\(P\\) | Memory permissions     |
| \\(I\\) | Initialization state   |
| \\(O\\) | Ownership identity     |
| \\(G\\) | Allocation generation  |

These fields represent semantic properties. The compiler need not store all of them at runtime.

## **23.2 Allocation validity**

For an allocation \\(M\\), define:

\\[ ValidAllocation(M) \\]

This requires:

\\[ Allocated(M) \land AlignmentValid(M) \land BoundsValid(M) \land LifetimeActive(M) \\]

The allocation must also have a valid allocator or mapping authority.

## **23.3 Object validity**

An object \\(O\\) in an allocation \\(M\\) is valid only when:

\\[ ValidObject(O,M) \\]

Which requires:

\\[ ValidAllocation(M) \land Initialized(O) \land RepresentationValid(O) \land TypeCompatible(O) \\]

An object may be destroyed while its allocation remains valid.

Consequently:

\\[ ValidAllocation(M) \not\implies ValidObject(O,M) \\]

## **23.4 Pointer validity**

A pointer \\(p\\) is valid for a particular operation only when:

\\[ ValidPointer(p,op) \\]

This requires:

1. Valid provenance.
2. Active allocation or mapping.
3. Correct address space.
4. In-bounds access.
5. Appropriate alignment.
6. Compatible object representation.
7. Sufficient memory permissions.
8. Valid object lifetime.
9. Initialization where required.
10. An authorized access operation.

Pointer validity is operation-dependent.

A pointer may be valid for address comparison but invalid for dereferencing.

## **23.5 Reference validity**

A safe reference requires:

\\[ ValidReference(r) \\]

Which requires:

\\[ ValidPointer(r,deref) \land LifetimeValid(r) \land PermissionValid(r) \land AliasValid(r) \\]

Safe references must always satisfy these conditions.

## **23.6 Deallocation safety**

Define:

\\[ CanReclaim(M) \\]

This requires:

\\[ NoLiveObjects(M) \\]

\\[ NoActiveLoans(M) \\]

\\[ NoOutstandingHardwareAccess(M) \\]

\\[ NoUnresolvedOwnershipObligations(M) \\]

\\[ AllocatorAuthorityValid(M) \\]

Only then may the storage be reclaimed.

## **23.7 Fundamental memory theorem**

The desired Tether memory-safety theorem is:

> Every memory access performed by a well-typed, ownership-checked safe Tether program must operate on valid, initialized storage through an authorized access path, with correct bounds, alignment, provenance, lifetime, and memory permissions.

The theorem must also account for concurrency, external interfaces, hardware interaction, and unsafe operations through their respective specifications.

This is a theorem target, not a claim that the compiler has already been formally verified.

# **24. TOBA integration: Tether Memory Analysis**

TTH-004 established TOBA, the ownership and borrowing analyzer.

TTH-005 introduces its companion subsystem:

**TMA: Tether Memory Analysis**

TMA verifies storage, object, allocation, and pointer properties.

## **24.1 TMA responsibilities**

| Subsystem                | Responsibility                         |
| ------------------------ | -------------------------------------- |
| Allocation analysis      | Allocation validity and ownership      |
| Object analysis          | Typed object establishment             |
| Initialization analysis  | Initialized bytes and subobjects       |
| Bounds analysis          | Range validity                         |
| Alignment analysis       | Required object alignment              |
| Provenance analysis      | Pointer-to-allocation relationships    |
| Permission analysis      | Read, write, and execute authorization |
| Lifetime analysis        | Storage validity intervals             |
| Reclamation analysis     | Safe deallocation                      |
| Hardware memory analysis | MMIO and DMA access validity           |

TOBA and TMA must exchange validated information.

For example, TOBA may establish that a borrow is exclusive, while TMA establishes that the underlying allocation remains valid and correctly aligned.

Neither subsystem can independently establish the complete safety of every memory operation.

## **24.2 Combined compiler analysis**

The combined analysis should be:

**Typed Tether IR**

**TOBA**

Ownership · Borrowing · Aliasing · Lifetime

**TMA**

Storage · Objects · Provenance · Permissions

**Cross-analysis validation**

Validate ownership against storage and access validity.

**Memory-safe typed IR**

All required static memory-safety conditions established.

## **24.3 Analysis conservatism**

When the compiler cannot establish a required memory property, it must not assume that the property is true.

For example:

- Unknown pointer overlap means potential overlap.
- Unknown allocation lifetime means potentially invalid.
- Unknown alignment means insufficient alignment.
- Unknown initialization means potentially uninitialized.
- Unknown provenance means unauthorized access.

The compiler must reject the operation or require an explicitly unsafe operation with documented obligations.

There is no automatic fallback to unchecked memory access.

# **25. Conformance requirements and adversarial testing**

TTH-005 requires independent testing of every memory-model layer.

A compiler passing ordinary language tests is not sufficient.

## **25.1 Allocation testing**

| ID           | Test                                   | Expected result |
| ------------ | -------------------------------------- | --------------- |
| MEM-TEST-001 | Valid heap allocation                  | Accept          |
| MEM-TEST-002 | Explicit allocation failure            | Defined error   |
| MEM-TEST-003 | Implicit heap allocation               | Reject          |
| MEM-TEST-004 | Size multiplication overflow           | Reject          |
| MEM-TEST-005 | Invalid alignment                      | Reject          |
| MEM-TEST-006 | Deallocation with live references      | Reject          |
| MEM-TEST-007 | Double deallocation                    | Reject          |
| MEM-TEST-008 | Wrong allocator deallocation           | Reject          |
| MEM-TEST-009 | Allocation reuse with stale provenance | Reject          |
| MEM-TEST-010 | Invalid zero-sized allocation behavior | Reject          |

## **25.2 Object initialization testing**

| ID           | Test                                    | Expected result |
| ------------ | --------------------------------------- | --------------- |
| MEM-TEST-011 | Read uninitialized storage              | Reject          |
| MEM-TEST-012 | Valid typed initialization              | Accept          |
| MEM-TEST-013 | Partial structure initialization        | Track fields    |
| MEM-TEST-014 | Invalid enum representation             | Reject          |
| MEM-TEST-015 | Zeroing invalid type representation     | Reject          |
| MEM-TEST-016 | Read after destruction                  | Reject          |
| MEM-TEST-017 | Invalid initialization size             | Reject          |
| MEM-TEST-018 | Invalid object alignment                | Reject          |
| MEM-TEST-019 | Reinitialization of uninitialized field | Accept          |
| MEM-TEST-020 | Initialization failure                  | Defined state   |

## **25.3 Pointer and provenance testing**

| ID           | Test                                              | Expected result |
| ------------ | ------------------------------------------------- | --------------- |
| MEM-TEST-021 | Pointer within allocation                         | Accept          |
| MEM-TEST-022 | Pointer outside allocation                        | Reject          |
| MEM-TEST-023 | One-past-end dereference                          | Reject          |
| MEM-TEST-024 | Cross-allocation arithmetic                       | Reject          |
| MEM-TEST-025 | Integer-to-pointer dereference without provenance | Reject          |
| MEM-TEST-026 | Stale pointer after free                          | Reject          |
| MEM-TEST-027 | Invalid address-space conversion                  | Reject          |
| MEM-TEST-028 | Invalid pointer alignment                         | Reject          |
| MEM-TEST-029 | Out-of-range pointer arithmetic                   | Reject          |
| MEM-TEST-030 | Invalid pointer lifetime                          | Reject          |

## **25.4 Storage testing**

| ID           | Test                                  | Expected result           |
| ------------ | ------------------------------------- | ------------------------- |
| MEM-TEST-031 | Valid stack allocation                | Accept                    |
| MEM-TEST-032 | Stack bound exceeded                  | Reject or defined failure |
| MEM-TEST-033 | Stack reference escapes scope         | Reject                    |
| MEM-TEST-034 | Static initialization                 | Accept                    |
| MEM-TEST-035 | Invalid mutable static access         | Reject                    |
| MEM-TEST-036 | Region allocation                     | Accept                    |
| MEM-TEST-037 | Region destruction with active borrow | Reject                    |
| MEM-TEST-038 | Region capacity exceeded              | Defined error             |
| MEM-TEST-039 | Region reset with live resource       | Reject                    |
| MEM-TEST-040 | Region allocation fallback to heap    | Reject                    |

## **25.5 Hardware-memory testing**

| ID           | Test                                       | Expected result    |
| ------------ | ------------------------------------------ | ------------------ |
| MEM-TEST-041 | Authorized MMIO mapping                    | Accept             |
| MEM-TEST-042 | Ordinary reference to MMIO                 | Reject             |
| MEM-TEST-043 | Invalid volatile access width              | Reject             |
| MEM-TEST-044 | MMIO access after unmapping                | Reject             |
| MEM-TEST-045 | Invalid device-memory permissions          | Reject             |
| MEM-TEST-046 | DMA submission                             | Transfer ownership |
| MEM-TEST-047 | CPU write during device ownership          | Reject             |
| MEM-TEST-048 | DMA reclamation before completion          | Reject             |
| MEM-TEST-049 | Missing non-coherent cache synchronization | Reject             |
| MEM-TEST-050 | DMA mapping with incompatible device       | Reject             |

## **25.6 Backend testing**

The LLVM backend must be tested against:

- Unoptimized builds.
- Optimized builds.
- Whole-program optimization.
- Link-time optimization.
- Cross-compilation.
- Different pointer widths.
- Different target data layouts.
- Different memory-address-space configurations.
- Aggressive alias analysis.
- Dead-store elimination.
- Memory intrinsic lowering.
- Volatile hardware access.

Every accepted source program must preserve the specified memory semantics across supported compilation configurations.

## **25.7 Memory-model fuzzing**

We should develop generators that construct malformed memory operations and adversarial storage lifecycles.

Important test families:

- Random pointer derivations.
- Allocation and deallocation sequences.
- Stale pointer reuse.
- Partial initialization.
- Invalid representation construction.
- Nested region lifetimes.
- Conflicting mappings.
- Incorrect page permissions.
- Repeated MMIO access.
- DMA ownership transitions.
- Cross-thread reclamation.

The test suite must include reduced counterexamples for every discovered safety defect.

# **26. Open design questions**

The following decisions should be resolved before TTH-005 receives a final design freeze.

| ID             | Open question                                          | Importance |
| -------------- | ------------------------------------------------------ | ---------- |
| TTH-005-OQ-001 | Formal pointer provenance and exposed-address recovery | Critical   |
| TTH-005-OQ-002 | Physical memory ownership and reservation              | Critical   |
| TTH-005-OQ-003 | Exact region destruction and object-lifetime rules     | Critical   |
| TTH-005-OQ-004 | Self-referential objects and pinned allocations        | Critical   |
| TTH-005-OQ-005 | Stack growth and stack-exhaustion handling             | High       |
| TTH-005-OQ-006 | Allocator concurrency guarantees                       | High       |
| TTH-005-OQ-007 | Memory reclamation across CPUs                         | Critical   |
| TTH-005-OQ-008 | DMA cancellation and failed completion                 | Critical   |
| TTH-005-OQ-009 | MMIO ordering and architecture-specific barriers       | Critical   |
| TTH-005-OQ-010 | Persistent-memory and crash-consistency semantics      | High       |
| TTH-005-OQ-011 | Page-table ownership and mapping capabilities          | Critical   |
| TTH-005-OQ-012 | Memory encryption and confidential-memory domains      | High       |
| TTH-005-OQ-013 | NUMA-aware allocation and placement guarantees         | Medium     |
| TTH-005-OQ-014 | Large-page and huge-page allocation semantics          | High       |
| TTH-005-OQ-015 | Memory tagging and hardware-assisted protection        | High       |
| TTH-005-OQ-016 | Zero-sized object and allocation identity semantics    | Medium     |

# **27. Final architectural commitments**

## **TTH-005 design commitments**

Foundational model established

**Memory identity**

- Numerical addresses are not pointers.
- Allocations are not initialized objects.
- Object existence is separate from initialization.
- References require provenance and access authorization.
- Address spaces are distinct.

**Allocation**

- Static storage.
- Stack storage.
- Region storage.
- Heap storage.
- Hardware mappings.
- Explicit allocators.
- Explicit allocation failure.
- No implicit heap allocation.

**Object safety**

- Explicit initialization.
- Field-sensitive initialization tracking.
- Validity invariants for every type.
- Explicit object destruction.
- Separate object destruction and storage reclamation.

**Pointer safety**

- Strict provenance.
- Explicit address-space identity.
- Bounded pointer arithmetic.
- No integer-to-pointer authorization.
- No cross-allocation pointer arithmetic.
- No stale-pointer resurrection.

**Hardware memory**

- Physical memory management.
- Virtual memory mappings.
- Page permissions.
- MMIO-specific access.
- Explicit volatile semantics.
- DMA ownership transfer.
- Explicit cache synchronization.


# **28. Updated Tether specification registry**

| ID      | Specification                                     | Status                           |
| ------- | ------------------------------------------------- | -------------------------------- |
| TTH-001 | Language Philosophy and Safety Guarantees         | Established                      |
| TTH-002 | Lexical Structure and Grammar                     | Established, amendments required |
| TTH-003 | Type System and Type Inference                    | Established, amendments required |
| TTH-004 | Ownership, Borrowing, Lifetimes, and Aliasing     | Established, open questions      |
| TTH-005 | Memory Model, Allocation, Storage, and Provenance | Established, open questions      |
| TTH-006 | Contracts and Formal Verification                 | Next                             |
| TTH-007 | Effect System and Execution Semantics             | Pending                          |
| TTH-008 | Concurrency and Atomic Memory Model               | Pending                          |
| TTH-009 | Error Handling and Failure Semantics              | Pending                          |
| TTH-010 | Unsafe Operations and Trusted Computing Base      | Pending                          |
| TTH-011 | C Interoperability                                | Pending                          |
| TTH-012 | Rust Interoperability                             | Pending                          |

Correct. I introduced two architectural inconsistencies. Both need to be corrected throughout Tether, not just patched in TTH-005.

We're using **Rust-like source syntax and LLVM as the backend**, not inventing an alternative attribute system or building a competing optimizer.

## **1. Attribute syntax: Rust-style exclusively**

Tether will use `#[...]` attributes.

| Incorrect          | Correct              |
| ------------------ | -------------------- |
| `@repr(C)`         | `#[repr(C)]`         |
| `@repr(packed(1))` | `#[repr(packed(1))]` |
| `@align(64)`       | `#[repr(align(64))]` |

Example:

```
#[repr(C)]
struct DeviceHeader {
    identifier: u32,
    address: u64,
    enabled: bool,
}

#[repr(packed(1))]
struct NetworkHeader {
    identifier: u16,
    length: u32,
}

#[repr(align(64))]
struct CacheLine {
    value: u64,
}
```

Additional rules:

- No `@` attribute syntax.
- Attributes use square brackets and `#`.
- Attribute names and semantics are explicitly specified.
- Unknown attributes are compile errors.
- Attributes cannot silently weaken safety guarantees.
- Attribute placement and applicability are defined by the grammar.

We should maintain familiarity with Rust syntax without blindly copying Rust's semantics.

## **2. LLVM owns optimization**

This is an important architectural boundary.

## **Tether compiler architecture**

**Tether source code**

Parsing, grammar, attributes

**Tether frontend**

Type checking · Ownership · Borrowing · Lifetimes · Effects · Safety verification

**Tether-to-LLVM lowering**

Valid LLVM IR generation and target-specific representation

**LLVM**

IR verification · Optimization passes · Code generation · Register allocation · Machine code

### **Responsibility boundaries**

| Responsibility                   | Owner          |
| -------------------------------- | -------------- |
| Parsing and type checking        | Tether         |
| Ownership and borrowing analysis | Tether         |
| Memory safety analysis           | Tether         |
| Effect checking                  | Tether         |
| Formal verification integration  | Tether         |
| LLVM IR generation               | Tether backend |
| LLVM IR optimization             | LLVM           |
| Instruction selection            | LLVM           |
| Register allocation              | LLVM           |
| Machine code generation          | LLVM           |

Tether may configure LLVM's optimization pipeline and provide target information, but it does not implement a competing optimization engine.

The frontend can perform semantic transformations required for correct lowering. Those are not a separate optimization framework.

Most importantly, **Tether's safety guarantees must hold independently of LLVM optimization settings.**

An unoptimized build and an aggressively optimized build must preserve the same language-level safety guarantees.

## **3. Amendments to TTH-005**

The following corrections are mandatory:

1. Replace every `@` attribute example with Rust-style `#[...]`.
2. Remove any implication that Tether owns LLVM optimization.
3. Define Tether's intermediate representation as a frontend representation used for semantic analysis and lowering, not a replacement for LLVM IR.
4. Treat LLVM IR as the backend representation.
5. Make LLVM optimization correctness a backend integration requirement.
6. Keep memory safety verification in Tether's frontend, independent of LLVM optimizations.




# **TTH-006: Contracts and Formal Verification**

Proposed specification

Core design

TTH-006 defines how Tether expresses program properties, checks those properties at runtime, and optionally proves them statically.

The central distinction is:

**Tether's intrinsic safety guarantees are mandatory. Formal verification is optional. Contracts make additional correctness properties explicit, and verification determines how strongly those properties are enforced.**

A program must never become memory-unsafe merely because a contract was omitted, disabled, or incorrectly specified.

## **1. Design objectives**

TTH-006 has eight primary objectives:

1. Provide explicit preconditions, postconditions, and invariants.
2. Support mathematical specification of algorithms and data structures.
3. Enable modular verification without requiring whole-program proofs.
4. Support runtime contract checking without hidden allocation or uncontrolled side effects.
5. Support static proof generation and independently checked proof certificates.
6. Provide ghost state and proof-only computations with zero runtime cost.
7. Preserve the distinction between verified claims, runtime-checked claims, and unverified specifications.
8. Integrate with Tether's ownership, memory, and effect systems without replacing them.

Formal verification must be useful for ordinary application code as well as extremely low-level code such as allocators, schedulers, synchronization primitives, and memory managers.

## **2. Contract model**

A contract is a specification attached to a program entity. It describes conditions that must hold before execution, conditions guaranteed afterward, or properties that must remain true throughout some execution boundary.

Tether defines five fundamental contract categories.

| Contract    | Purpose                                                  |
| ----------- | -------------------------------------------------------- |
| `requires`  | Preconditions imposed on callers                         |
| `ensures`   | Postconditions guaranteed by implementations             |
| `invariant` | Properties that must remain true at specified boundaries |
| `modifies`  | Explicitly permitted modification footprint              |
| `decreases` | Ranking condition used to establish termination          |

Contracts are declarative. They do not independently authorize memory access, mutation, unsafe operations, or effects.

### **2.1 Preconditions**

A precondition specifies what must be true when a function is entered.

Illustrative syntax:

```
#[requires(index < self.len)]
pub fn get<'a>(&'a self, index: usize) -> &'a T {
    return &self.storage[index];
}
```

The caller is responsible for satisfying the precondition.

The implementation may rely on the precondition during a formal proof, but an unproved precondition does not authorize the compiler to remove ordinary runtime safety checks.

For example, disabling contract checks must not turn an invalid array access into undefined behavior.

### **2.2 Postconditions**

A postcondition specifies what must be true when a function returns normally.

```
#[requires(self.len < self.capacity)]
#[ensures(self.len == old(self.len) + 1)]
pub fn increment_length(&mut self) {
    self.len = self.len + 1;
}
```

Tether provides two special contract expressions:

- `old(expression)` evaluates an expression in the function's entry state.
- `result` refers to the function's returned value.

`old` captures the logical value at entry. It does not silently clone arbitrary heap objects. Runtime evaluation of an old-state expression must have an explicitly supported, bounded representation. If it cannot be evaluated safely and predictably, runtime-contract mode must reject that expression rather than secretly allocating memory.

Postconditions apply to every normal return, including returning an error value such as `Result::Err`. Abnormal termination and unwinding behavior must follow TTH-009.

### **2.3 Type and object invariants**

An invariant describes a property that must hold whenever an object is externally observable.

```
#[invariant(self.len <= self.capacity)]
pub struct Buffer<T> {
    storage: *mut T,
    len: usize,
    capacity: usize,
}
```

This example is illustrative. The pointer representation and its ownership rules are governed by TTH-004 and TTH-005, not by the invariant itself.

An object's invariant must hold:

- After successful construction.
- At public method entry and normal exit.
- Before releasing an exclusive mutable borrow.
- Before transferring ownership to another execution context.
- Before the object becomes accessible through a shared reference.
- At any other boundary where another component can observe the object.

An implementation may temporarily violate its own invariant while holding exclusive access to the object. That temporary state must not become externally observable.

A failed constructor must not publish a partially initialized object.

### **2.4 Loop invariants**

Loop invariants describe properties that must hold at the beginning of every loop iteration.

Illustrative syntax:

```
let mut index: usize = 0;

#[loop_invariant(index <= length)]
#[loop_invariant(all_processed_elements_are_valid)]
while index < length {
    process(index);
    index = index + 1;
}
```

The second predicate is schematic, not a proposed built-in identifier.

For a loop invariant \\(I\\), Tether's verifier must establish:

1. **Initialization:** \\(I\\) holds before the first iteration.
2. **Preservation:** If \\(I\\) holds before an iteration and the loop body executes, \\(I\\) holds before the next iteration.
3. **Exit:** \\(I\\), together with the loop exit condition, establishes the required properties after the loop.

Loop invariants are proof obligations. They do not become runtime checks unless runtime verification is explicitly enabled.

### **2.5 Modification footprints**

A function should be able to specify which parts of the program state it may modify.

Illustrative syntax:

```
#[modifies(self.len, self.storage)]
pub fn clear(&mut self) {
    // Implementation
}
```

The exact grammar for describing memory regions and indexed footprints needs a dedicated definition.

The semantics are important:

- A modification footprint is an upper bound on permitted modifications.
- It does not promise that every listed location will change.
- Actual modifications must also satisfy the function's declared effects.
- A function must not modify state outside its permitted footprint.
- The verifier must account for aliasing and ownership when determining whether two footprints overlap.

The effect system in TTH-007 and the modification footprint are related, but not interchangeable. Effects describe categories of operations. A modification footprint describes the particular logical state that a function may change.

## **3. Contract expression semantics**

Contract expressions must be safer and more restricted than arbitrary executable expressions.

Every contract expression must be:

- Pure: it cannot modify program state.
- Deterministic: equal inputs and state produce equal results.
- Side-effect-free: it cannot perform I/O, allocation, synchronization, or external calls.
- Memory-safe: evaluating it cannot introduce invalid memory access.
- Terminating: contract evaluation itself must not enter an unbounded computation.
- Typed: all expression types must be explicitly determined by Tether's type system.
- Semantically defined: overflow, conversion, comparison, and pointer behavior must have precise meanings.

A contract cannot invoke an arbitrary function just because that function happens to return a Boolean.

### **3.1 Contract helper functions**

Tether should support explicitly declared logical functions.

Illustrative syntax:

```
#[logic]
pub fn is_sorted(values: &[i32]) -> bool {
    // Pure logical definition
}
```

A logical function:

- Has no runtime side effects.
- Cannot access volatile or MMIO memory.
- Cannot allocate memory.
- Cannot access mutable global state.
- Must terminate.
- May be used in contracts and proof expressions.

Ordinary executable functions must not automatically become logical functions. Their effects and execution behavior may make them unsuitable for specification.

### **3.2 Quantifiers**

The contract system should support universal and existential quantification.

Mathematically:

\\[ \forall x \in S,\ P(x) \\]

\\[ \exists x \in S,\ P(x) \\]

Illustrative syntax:

```
#[ensures(forall(i: usize in 0..result.len(), result[i] >= 0))]
pub fn produce_values() -> Vec<i32> {
    // Implementation
}
```

There are two important execution cases:

- **Static verification:** Quantifiers may be reasoned about symbolically, subject to the selected proof logic and verifier capabilities.
- **Runtime checking:** Quantifiers must range over a finite, bounded domain with an explicit resource limit.

Runtime checking must never turn an apparently ordinary function call into an unbounded proof search.

### **3.3 Arithmetic semantics**

Contracts must distinguish machine arithmetic from mathematical arithmetic.

For example, `u64` values inhabit a finite bit-vector domain. Mathematical integers are unbounded.

The verifier must not silently treat machine arithmetic as unbounded arithmetic. Doing so can prove properties that are false for actual machine execution.

Tether should provide explicit mathematical integer values for specifications, while preserving the exact semantics of machine types.

Conversions between these domains must be explicit.

## **4. Verification profiles**

Formal verification is optional, so Tether needs explicit policies for what happens to contracts during compilation.

I propose four profiles.

| Profile     | Static proof      | Runtime checks                          | Unresolved contracts                                             |
| ----------- | ----------------- | --------------------------------------- | ---------------------------------------------------------------- |
| `spec_only` | No                | No                                      | Retained as specifications                                       |
| `runtime`   | No required proof | Yes, where supported                    | Runtime enforcement or compile error                             |
| `prove`     | Required          | Not required for proven properties      | Compilation fails                                                |
| `hybrid`    | Attempted         | Used for eligible unresolved properties | Otherwise compilation fails or artifact is explicitly unverified |

### **4.1&#x20;**`spec_only`

Contracts are parsed, type-checked, and retained in the program's specification metadata.

No claim of verification or runtime enforcement is made.

Crucially, the compiler cannot use an unverified contract as an optimization assumption.

### **4.2&#x20;**`runtime`

The compiler inserts contract checks at the appropriate boundaries.

For example:

- Preconditions are checked upon function entry.
- Postconditions are checked before normal return.
- Object invariants are checked at observable boundaries.
- Loop invariants are checked at configured iteration boundaries.

Runtime checking must obey Tether's normal memory safety and effect restrictions.

### **4.3&#x20;**`prove`

The compiler generates proof obligations and requires them to be discharged.

A successful build requires:

- Every mandatory contract obligation to be proven.
- Every required invariant to be preserved.
- Every declared modification footprint to be respected.
- Every termination claim to be established.
- Every external assumption to be explicitly accounted for.

An unresolved obligation is a compilation failure in this profile.

### **4.4&#x20;**`hybrid`

The verifier attempts static proof first.

Properties that cannot be established statically may be checked at runtime when their expressions are eligible for runtime evaluation.

The build must record which properties were:

- Statically proven.
- Runtime checked.
- Unchecked.
- Trusted assumptions.

A hybrid artifact must never be described simply as fully verified when some obligations remain unchecked.

**Important:** These profiles affect contract enforcement, not Tether's intrinsic safety requirements. Disabling formal verification must never disable ownership checks, bounds safety, initialization safety, or other mandatory language guarantees.

## **5. Proof obligations**

Tether's verifier should generate explicit proof obligations rather than treating a successful compilation as evidence of correctness.

A function with a precondition \\(P\\), implementation \\(C\\), and postcondition \\(Q\\) creates the core obligation:

\\[ \\{P\\}\ C\ \\{Q\\} \\]

This is a Hoare-style specification.

The verifier must establish that every permitted execution satisfying \\(P\\) produces a normal result satisfying \\(Q\\), subject to the function's declared effects and termination policy.

The proof system must support the following obligation classes.

| ID            | Obligation           | Required property                               |
| ------------- | -------------------- | ----------------------------------------------- |
| TTH-PROOF-001 | Preconditions        | Callers establish callee requirements           |
| TTH-PROOF-002 | Postconditions       | Implementations establish guarantees            |
| TTH-PROOF-003 | Type invariants      | Invariants hold at observable boundaries        |
| TTH-PROOF-004 | Loop invariants      | Loop properties initialize and remain preserved |
| TTH-PROOF-005 | Modification frames  | Writes remain within declared footprints        |
| TTH-PROOF-006 | Initialization       | Reads are preceded by valid initialization      |
| TTH-PROOF-007 | Ownership            | Access respects ownership and borrowing rules   |
| TTH-PROOF-008 | Arithmetic           | Arithmetic claims respect actual type semantics |
| TTH-PROOF-009 | Termination          | Declared termination properties are established |
| TTH-PROOF-010 | External assumptions | Trusted boundaries are explicitly identified    |

Some of these obligations overlap with mandatory language checks. That is intentional. Formal verification can establish stronger properties, but it must not replace the compiler's baseline safety enforcement.

### **5.1 Modular verification**

A caller should not need to re-prove the entire implementation of every function it invokes.

Instead, verification operates on function specifications.

For a function \\(f\\):

- The caller proves the requirements of \\(f\\).
- The caller may rely on the guarantees of \\(f\\).
- The implementation of \\(f\\) independently proves those guarantees.
- The function's modification footprint constrains its effects on surrounding state.

This permits independent verification of large codebases.

### **5.2 Generic functions and dynamic dispatch**

Contracts must remain valid across generic instantiations and indirect calls.

A generic function may only assume properties guaranteed by its declared constraints.

A dynamically dispatched implementation must satisfy the contract of its exposed interface. It may not introduce stronger caller preconditions than the interface permits.

For substitutable implementations:

- Preconditions may not become stronger.
- Postconditions may not become weaker.
- Modification permissions may not expand beyond the interface contract.

The verifier must preserve these relationships across monomorphization, function pointers, trait objects, and other indirect-call mechanisms.

## **6. Ghost state and proof-only code**

Tether should support ghost state.

Ghost state exists exclusively to support specifications and proofs. It is not part of the executable program state.

Illustrative syntax:

```
#[ghost]
let mut processed_count: usize = 0;
```

A ghost variable may track facts that are useful for proving correctness but are unnecessary during execution.

For example, an implementation might track:

- The number of elements processed.
- A mathematical abstraction of a data structure.
- A history of state transitions.
- A proof that a resource is never duplicated.
- A relationship between physical and logical memory state.

### **6.1 Ghost restrictions**

Ghost code must:

1. Never perform executable side effects.
2. Never mutate ordinary program state.
3. Never control executable behavior.
4. Never expose ghost-only values to runtime code.
5. Never authorize an otherwise prohibited memory operation.
6. Never introduce runtime allocation or execution cost.

Ghost code is erased before lowering to LLVM IR.

A ghost expression must not be used to calculate an ordinary runtime value. The compiler must reject attempts to cross that boundary.

### **6.2 Proof witnesses**

The verifier may use proof witnesses to establish quantified or inductive properties.

These witnesses may exist in the proof representation without existing in machine code.

Tether must distinguish a proof witness from runtime data. A proof witness cannot be treated as initialized memory, an owned object, or a value available to executable code.

## **7. Termination verification**

Not every operating-system function is intended to terminate.

A scheduler, event loop, or kernel idle routine may deliberately run indefinitely. Therefore, Tether should not require total termination proofs for all functions.

Instead:

- Ordinary verification establishes partial correctness unless otherwise specified.
- A function explicitly declaring termination must provide a valid termination argument.
- Loop termination can be established using a well-founded ranking function.
- Intentional nontermination must not be mistaken for an unproven terminating function.

Illustrative syntax:

```
#[terminates]
#[decreases(self.capacity - self.len)]
pub fn consume_remaining(&mut self) {
    // Implementation
}
```

For a termination proof, the ranking expression must:

1. Have a well-defined value at each relevant iteration.
2. Be bounded below by a well-founded lower bound.
3. Strictly decrease across iterations.
4. Avoid arithmetic overflow or invalid state transitions.

The exact set of supported well-founded relations belongs to the formal logic specification.

## **8. Runtime contract failures**

Contract violations must have defined behavior.

They must not silently become undefined behavior.

Tether should distinguish at least these failure classes:

| Failure                     | Meaning                                                           |
| --------------------------- | ----------------------------------------------------------------- |
| `PreconditionFailure`       | Caller violated a declared requirement                            |
| `PostconditionFailure`      | Function failed to establish its guarantee                        |
| `InvariantFailure`          | An object invariant was violated                                  |
| `LoopInvariantFailure`      | A runtime-checked loop invariant failed                           |
| `ContractEvaluationFailure` | A contract could not be evaluated under its defined runtime rules |

I propose that runtime contract failures use a non-returning failure path by default.

For OS development, that path must be:

- Deterministic.
- Bounded.
- Allocation-free.
- Independent of ordinary heap availability.
- Safe to invoke in the execution contexts for which runtime checking is supported.

TTH-009 will define the exact failure and termination machinery.

A contract failure handler must not simply return and allow execution to continue as though the contract had been satisfied.

## **9. Trusted assumptions and external code**

Formal verification cannot prove properties about an implementation it cannot inspect or model.

This matters particularly for C and Rust interoperability.

Tether must distinguish:

- **Proven properties:** Established by the verifier.
- **Checked properties:** Evaluated through runtime checks.
- **Trusted assumptions:** Accepted as axioms at a boundary.
- **Unverified properties:** Specified but not established.

A foreign function declaration might have a contract describing its behavior. Unless Tether can verify the foreign implementation, its contract is an assumption.

That assumption must be explicitly marked, auditable, and included in the build's trust manifest.

A foreign function must not silently become a proven function merely because someone wrote an `ensures` attribute above its declaration.

Trusted assumptions must not be permitted to weaken Tether's fundamental memory-safety guarantees. Safe interfaces to foreign code must validate their safety requirements or expose the appropriate unsafe boundary.

The full rules for this belong partly in TTH-010, TTH-011, and TTH-012.

## **10. Verification architecture**

Tether should separate proof generation, proof solving, and proof checking.

**Tether source**

Contracts, invariants, ghost code, ordinary implementation

**Tether frontend and semantic analysis**

Type checking, ownership, borrowing, effects, contract validation

**Verification condition generator**

Produces explicit proof obligations from the program and its contracts

**Proof solver**

Attempts to find proofs

**Proof checker**

Independently validates proof certificates

**Verified result**

Checked proof certificates and verification manifest

**Executable lowering**

Contracts and ghost code handled according to the selected profile

**LLVM IR → LLVM optimization → machine code**

LLVM retains responsibility for backend optimization and code generation

### **10.1 Verification condition generator**

The generator belongs to Tether's frontend and formal verification infrastructure.

It translates program semantics and contracts into logical obligations.

It is not an optimizer, and it must not be used as a competing LLVM optimization pipeline.

### **10.2 Proof solver**

The solver searches for proofs.

It may use SMT solving, theorem proving, rewriting, symbolic execution, or other sound proof-discovery techniques.

However, a solver reporting `SAT`, `UNSAT`, or `PROVED` is not sufficient evidence by itself.

The solver is not part of the trusted proof boundary merely because it is useful.

### **10.3 Independent proof checker**

A small, deterministic proof checker validates certificates.

The verifier may accept proofs discovered by complicated external tools, but the final certificate must be independently checked.

This gives Tether a much smaller trusted proof base than one in which the entire solver must be trusted.

### **10.4 Proof artifacts**

A verified build should retain a manifest containing at least:

- Source and dependency identities.
- Tether compiler version.
- Target architecture and target configuration.
- LLVM revision and relevant backend configuration.
- Verification logic version.
- Proof checker version.
- Checked proof certificate identities.
- Trusted assumptions.
- Unresolved obligations, if the selected profile permits them.
- Contract enforcement policy.

A build must be reproducible enough to establish which exact specifications and assumptions its verification result refers to.

## **11. LLVM integration**

Tether contracts must not be confused with LLVM optimization assumptions.

This is an important boundary.

An unverified precondition must never be translated directly into an LLVM assumption that allows LLVM to make invalid executions undefined.

For example, the compiler must not take:

```
#[requires(index < length)]
pub fn read_index(index: usize, length: usize) -> usize {
    // ...
}
```

and automatically emit an LLVM assumption equivalent to `index < length` simply because the attribute exists.

The contract may be:

- Statically proven at every relevant call site.
- Checked at runtime.
- Trusted through an explicitly declared boundary.
- Merely documented.

These cases are not interchangeable.

Only obligations established under the selected verification policy may be used as proven semantic facts. Where runtime enforcement is required, the generated checks must have correct control-flow dominance and must not be optimized away in a way that removes the enforcement.

LLVM remains responsible for optimizing the resulting LLVM IR. Tether remains responsible for ensuring that the IR correctly represents Tether's semantics and any proven properties.

## **12. Concurrency boundary**

TTH-006's basic contract semantics are sequential.

They do not, by themselves, establish that a concurrent program is correct.

In particular, a verified invariant does not automatically establish:

- Absence of data races.
- Correct atomic memory ordering.
- Correct lock acquisition and release.
- Correct synchronization between CPUs.
- Absence of deadlock.
- Fair scheduling.
- Safe reclamation of memory accessed by other threads.

Concurrent contracts will need to integrate with TTH-008.

The proof system should eventually support ownership and permission-based reasoning, so that a verifier can distinguish exclusive access, shared read access, atomic access, and synchronization-mediated access.

A simple statement such as `self.counter >= 0` is not a sufficient concurrency specification for a counter accessed by several CPUs.

## **13. Required conformance tests**

TTH-006 needs a substantial test suite. These are proposed test groups, not an exhaustive final inventory.

| Test group    | Required coverage                                |
| ------------- | ------------------------------------------------ |
| `TTH-CON-001` | Preconditions and caller obligations             |
| `TTH-CON-002` | Postconditions and `old` state                   |
| `TTH-CON-003` | Object invariant initialization and preservation |
| `TTH-CON-004` | Loop invariant initialization and preservation   |
| `TTH-CON-005` | Modification footprint enforcement               |
| `TTH-CON-006` | Quantifier semantics and runtime bounds          |
| `TTH-CON-007` | Arithmetic semantics and overflow                |
| `TTH-CON-008` | Ghost state erasure and isolation                |
| `TTH-CON-009` | Termination proof obligations                    |
| `TTH-CON-010` | Generic and dynamically dispatched contracts     |
| `TTH-CON-011` | Trusted external assumptions                     |
| `TTH-CON-012` | Runtime contract failure behavior                |
| `TTH-CON-013` | Proof certificate validation                     |
| `TTH-CON-014` | LLVM lowering and assumption safety              |
| `TTH-CON-015` | Concurrent contract boundaries                   |

Adversarial tests should include malformed certificates, incorrect solver results, stale proof artifacts, incorrect external summaries, forged ghost-state references, and contracts that attempt to access invalid memory.

A particularly important test is proving that a false precondition cannot cause memory unsafety when contract checks are disabled.

## **14. Formal invariants of TTH-006**

The following are foundational requirements for the specification itself.

**TTH-006-INV-001: Contract Safety Separation**

Contract failure or omission must not invalidate intrinsic Tether memory-safety guarantees.

**TTH-006-INV-002: Proof Soundness**

A property may be labeled statically proven only after its proof certificate has been independently validated.

**TTH-006-INV-003: Assumption Transparency**

Every trusted assumption must be identifiable in the verification manifest.

**TTH-006-INV-004: Ghost Erasure**

Ghost state and proof-only computations must not affect executable behavior or survive into machine code.

**TTH-006-INV-005: Runtime Boundedness**

Runtime contract evaluation must obey explicit resource and termination bounds.

**TTH-006-INV-006: Backend Separation**

Contracts must not be converted into unjustified LLVM optimization assumptions.

**TTH-006-INV-007: Modular Soundness**

A caller may rely only on guarantees established by the callee's verified implementation or explicitly trusted interface.

**TTH-006-INV-008: Verification Status Accuracy**

The compiler must distinguish verified, runtime-checked, trusted, and unresolved properties.



# **TTH-006: Resolving the ten open design questions**

## **First: the solver stack**

My recommendation is **cvc5 as Tether's primary automatic SMT solver, Z3 as a secondary solver, and Lean 4 as the interactive theorem-proving and proof-checking environment.**

Do not make Tether depend on one solver for every kind of proof. That would be a rather impressive way to turn one solver bug into a language-wide trust failure.

**cvc5**

Primary automatic solver

Arithmetic, bit-vectors, arrays, logical constraints, and verification conditions.

**Z3**

Secondary solver

Alternative solving strategies, counterexample discovery, differential checking, and solver diversity.

**Lean 4**

Interactive proof environment

Higher-order mathematics, inductive proofs, difficult invariants, and independently kernel-checked proof terms.

**Carcara**

SMT proof checker

Independently checks supported Alethe proof certificates produced by the SMT workflow.

### **Why this combination?**

**cvc5** is the automatic workhorse. Its current 1.4.2 documentation describes proof production and external proof formats, including Alethe. Its Alethe support has limitations in the theories it can certify, so Tether must not assume that every successful SMT query can automatically produce an acceptable certificate.&#x20;

**Carcara** is a particularly useful companion because it independently checks Alethe proofs. Its checker distinguishes valid, invalid, and *holey* proofs. Tether must accept only fully checked proofs, never certificates with unresolved holes.&#x20;

**Z3** is valuable as a second solver, but its proof objects have solver-specific characteristics and may contain relatively opaque steps. I would use it for independent solving and counterexample discovery, not treat its raw `unsat` response as a proof certificate.&#x20;

**Lean 4** handles the mathematical work that does not fit comfortably into SMT solving. Its dependent type theory supports expressive proofs, and its small kernel checks proof terms rather than trusting the automation that discovered them.&#x20;



The critical distinction:

- Solvers **search for proofs**.
- Proof checkers **validate proofs**.
- Tether's verifier **defines what must be proved**.

The solver is not the authority on whether a program is correct.

## **TTH-006-OQ-001: Core formal logic**

Decision: two-layer specification logic

Tether should use a **many-sorted first-order logic combined with a permission-based separation logic** as its native contract foundation.

The logic has two complementary parts.

**A. Predicate and expression logic**

The automatic verification fragment supports:

| Feature                   | Purpose                                    |
| ------------------------- | ------------------------------------------ |
| Propositional logic       | Boolean reasoning and implications         |
| First-order quantifiers   | Universal and existential properties       |
| Equality                  | Object and value relationships             |
| Algebraic datatypes       | Enums, tagged unions, recursive data types |
| Mathematical integers     | Unbounded integer reasoning                |
| Bit-vectors               | Exact machine-width arithmetic             |
| Arrays and maps           | Memory and collection reasoning            |
| Finite sets and sequences | Data structure specifications              |
| Uninterpreted functions   | Abstract functions and interface models    |
| Inductive predicates      | Recursive structural properties            |
| Floating-point theory     | IEEE floating-point reasoning              |

The distinction between mathematical integers and machine integers is mandatory.

For example, this mathematical statement:

\\[ x+1>x \\]

is not universally true for a wrapping unsigned machine integer. Tether must never prove it by accidentally replacing bit-vector arithmetic with unbounded integer arithmetic.

**B. Resource and memory logic**

Tether also needs a separation-logic layer for reasoning about ownership, memory permissions, aliasing, and disjoint state.

Its central connective is separating conjunction:

\\[ P \* Q \\]

This means that the resources described by \\(P\\) and \\(Q\\) exist in disjoint portions of the modeled memory state.

The permission model must support:

- Exclusive write permissions.
- Fractional read permissions.
- Ownership transfer.
- Allocation and deallocation.
- Initialization state.
- Borrowed references.
- Shared resources.
- Hardware-mediated ownership.

This combination matters because ordinary first-order logic can describe what a data structure contains, but it does not naturally describe who has the right to mutate a particular memory location.

Viper demonstrates a practical verification architecture built around permission-based reasoning, while Verus demonstrates how linear ghost resources can support proofs about Rust-style ownership, pointers, and concurrent programs. These are useful precedents, not dependencies Tether needs to inherit.&#x20;

**The decision:** Tether's native automatic proof logic is first-order plus resource logic. Higher-order mathematical reasoning belongs to its advanced proof layer.

## **TTH-006-OQ-002: Higher-order logic**

Decision: yes, with a restricted automatic fragment

Tether should support higher-order logic, but it should not require its automatic solver to handle unrestricted higher-order reasoning.

There are two levels:

**Native contract level**

Supports:

- Functions as values.
- Function contracts.
- Predicates over values.
- Higher-order APIs.
- Explicit logical function parameters.
- Restricted quantification over function-valued objects where the verifier can soundly model them.

**Advanced proof level**

Supports:

- Higher-order quantification.
- Function extensionality.
- Higher-order predicates.
- Dependent types.
- Inductive mathematical constructions.
- Proofs involving complex abstractions.

Lean 4 is the natural initial proof environment for this level. Its dependent type theory can express far richer mathematics than the automatic SMT fragment, while its kernel independently checks resulting proof terms.&#x20;

One restriction is important: a higher-order contract that the SMT solver cannot automatically discharge must become an explicit proof obligation. It must not be approximated or silently weakened.

**Why not use unrestricted higher-order logic as the only logic?**

Because automatic proof search becomes substantially harder, and SMT solvers are not general-purpose higher-order theorem provers. We would sacrifice predictable automation for little practical benefit in ordinary contracts.

The design should give programmers the expressive power without forcing every simple bounds check through a theorem prover.

## **TTH-006-OQ-003: Contract expression grammar**

Decision: Rust-style attributes and a restricted logical expression grammar

Keep the Rust-like attribute convention already established for Tether.

The initial canonical attributes should be:

| Attribute                    | Meaning                          |
| ---------------------------- | -------------------------------- |
| `#[requires(expr)]`          | Preconditions                    |
| `#[ensures(expr)]`           | Postconditions                   |
| `#[type_invariant(expr)]`    | Object/type invariants           |
| `#[loop_invariant(expr)]`    | Loop invariants                  |
| `#[modifies(...)]`           | Modification footprint           |
| `#[decreases(expr)]`         | Termination measure              |
| `#[terminates]`              | Requires a termination proof     |
| `#[logic]`                   | Declares a pure logical function |
| `#[ghost]`                   | Declares proof-only state        |
| `#[suspend_invariant(expr)]` | Async suspension invariant       |

A function can have multiple `requires` attributes. They are logically conjoined.

Illustrative syntax:

```
#[requires(self.len < self.capacity)]
#[ensures(self.len == old(self.len) + 1)]
#[modifies(self.len)]
pub fn increment_length(&mut self) {
    self.len = self.len + 1;
}
```

The logical expression grammar should include:

- `true`, `false`
- `&&`, `||`, `!`
- `==`, `!=`, `<`, `<=`, `>`, `>=`
- Explicit logical implication.
- `old(expression)`.
- `result`.
- Typed `forall` and `exists`.
- Logical function calls.
- Mathematical integer and bit-vector operations.
- Explicit set, sequence, and map operations.

For quantified expressions, use an explicit typed binder:

```
forall i: usize in 0..self.len {
    is_valid(self.storage[i])
}
```

And:

```
exists i: usize in 0..self.len {
    self.storage[i] == target
}
```

The grammar must distinguish specification expressions from ordinary executable expressions.

A contract cannot execute arbitrary code. It cannot allocate, mutate state, perform I/O, acquire locks, access MMIO, or call an ordinary function with side effects.

### `old`**&#x20;semantics**

`old(x)` refers to the logical value of `x` at function entry.

It must not imply that the compiler silently copies an arbitrarily large heap structure. Scalar values and supported logical snapshots can be handled directly. Larger snapshots require explicit specification machinery.

### **Type checking**

No type inference. Quantified variables, logical function parameters, and other declared values must have explicit types.

Unknown contract attributes and unsupported logical operators are compile errors.

## **TTH-006-OQ-004: Pointer provenance and ownership in logic**

Decision: capability-based logical memory model

This is one of the most important decisions for a systems language.

A pointer must not be modeled as merely an integer address.

For formal reasoning, a pointer has an abstract identity:

\\[ P = (A,\ I,\ G,\ O,\ B,\ T) \\]

Where:

| Field   | Meaning                           |
| ------- | --------------------------------- |
| \\(A\\) | Address space                     |
| \\(I\\) | Allocation/object identity        |
| \\(G\\) | Allocation generation             |
| \\(O\\) | Offset within the object          |
| \\(B\\) | Valid bounds                      |
| \\(T\\) | Object type/layout interpretation |

This is a logical model, not a requirement that the runtime pointer physically contain six fields.

Two pointers can have the same numerical address while possessing different allocation identities or provenance. Numerical address equality must not establish permission to access an object.

### **Permission model**

For a memory location, introduce a logical assertion:

\\[ \operatorname{points\\\_to}(p,v,q) \\]

Here, \\(p\\) identifies the location, \\(v\\) is its modeled value, and \\(q\\) is the access permission.

The initial permission rules should be:

| Permission                         | Allowed operations |
| ---------------------------------- | ------------------ |
| Full permission \\(q=1\\)          | Read and write     |
| Fractional permission \\(0\<q<1\\) | Read only          |
| No permission \\(q=0\\)            | No access          |

Read permissions can be split and recombined, provided their total does not exceed one. Exclusive write permission requires the full permission.

This gives the verifier a formal way to establish that two components cannot mutate the same ordinary memory location simultaneously.

### **Allocation generations**

An allocation identity must include a generation or equivalent lifetime identity.

This prevents a stale pointer from becoming logically valid just because a new object occupies the same address after deallocation.

### **Initialization**

Memory state must distinguish:

- Unallocated.
- Allocated but uninitialized.
- Partially initialized.
- Fully initialized.
- Destroyed.
- Reclaimed.

The verifier must establish initialization before any typed read.

### **Hardware memory**

MMIO, DMA, physical memory, and virtual mappings must have distinct logical resource types and permission rules. They cannot simply be treated as ordinary heap objects.

**Important:** The exact integer-to-pointer recovery policy remains part of TTH-005's provenance design. TTH-006 defines how the proof system reasons about provenance; it does not grant the ability to manufacture provenance.

## **TTH-006-OQ-005: Proof certificate format**

Decision: standard proof formats inside a Tether verification bundle

Do not invent a complete proof calculus and certificate format unless there is a concrete reason. That is a lot of machinery to maintain before the language even has an allocator.

Use two existing proof representations:

**1. Alethe for supported SMT proofs**

cvc5 produces Alethe proofs, and Carcara checks those proofs independently. Tether should require:

- The original verification condition.
- The exact assumptions used.
- The proof certificate.
- A successful independent proof check.
- Zero unsupported rules or proof holes.

The current cvc5 documentation explicitly identifies the supported Alethe theories, so Tether must track proof-format coverage rather than assume every theory has a certifiable proof path.&#x20;

[image](https://www.google.com/s2/favicons?domain=https://cvc5.github.io\&sz=32)

cvc5 documentation+1



**2. Lean proof terms for advanced proofs**

Interactive and higher-order proofs are represented as Lean proof terms and checked by the Lean kernel. The Lean ecosystem also documents independent kernel implementations, which can provide an additional cross-checking route.&#x20;

[image](https://www.google.com/s2/favicons?domain=https://lean-lang.org\&sz=32)

Lean Language+1



### **Tether verification bundle**

Create a unified artifact format, provisionally named `TTP` (Tether Theorem Package).

It is a container, not a new proof logic.

It contains:

```
TTP
├── source_identity
├── semantic_model
├── verification_conditions
├── assumptions
├── smt/
│   ├── problem.smt2
│   └── proof.alethe
├── lean/
│   └── proof_sources
├── proof_results
├── checker_versions
└── verification_manifest
```

Not every package needs every entry.

The bundle must identify every trusted assumption and every unresolved obligation. Its hashes must bind proof artifacts to the exact source semantics they establish.

### **Trust boundary**

There is a subtle but important caveat: Carcara being independent from cvc5 does not make Carcara itself infallible. Its checker implementation is part of the trust base when its result is accepted.

For a high-assurance profile, Tether should eventually have a small, separately audited proof-checking kernel for its supported core calculus. External solvers should remain proof producers, never authorities.

I would not make that kernel a prerequisite for the first prototype. First define the logic and proof obligations correctly.

## **TTH-006-OQ-006: Runtime-checkable properties**

Decision: runtime checks are a bounded subset of contracts

Not every mathematical statement can be evaluated at runtime.

A property is eligible for runtime checking only when its evaluation is:

1. Pure.
2. Deterministic.
3. Memory-safe.
4. Terminating.
5. Bounded by an explicit resource limit.
6. Evaluated over accessible, initialized program state.

### **Runtime-checkable categories**

| Property                                       | Runtime checking                   |
| ---------------------------------------------- | ---------------------------------- |
| Scalar preconditions                           | Yes                                |
| Scalar postconditions                          | Yes                                |
| Bounds and range constraints                   | Yes                                |
| Finite quantifiers                             | Yes, with bounded domains          |
| Small object invariants                        | Yes                                |
| Container invariants                           | Yes, with bounded traversal        |
| Mathematical assertions over unbounded domains | No, generally                      |
| Arbitrary termination proofs                   | No                                 |
| Higher-order mathematical proofs               | No                                 |
| Ghost-state properties                         | No                                 |
| Separation-logic resource claims               | Not directly                       |
| Temporal concurrency properties                | Not by ordinary runtime assertions |

A runtime check must never silently allocate memory or perform an unbounded traversal.

For instance, a postcondition quantifying over every element of a dynamically growing linked list might be valid as a mathematical specification but inappropriate for runtime checking in a kernel allocator.

### **Revised enforcement profiles**

I would keep the four proposed profiles, with a stricter interpretation:

- `spec_only`: specification is type-checked but not claimed proven or enforced.
- `runtime`: eligible contracts are enforced at runtime.
- `prove`: mandatory proof obligations must be discharged.
- `hybrid`: static proofs are attempted first; eligible unresolved properties receive runtime checks.

The compiler records the status of each contract separately.

A runtime-checked property is not a statically proven property. A trusted assumption is neither.

Intrinsic language safety remains mandatory in every profile.

## **TTH-006-OQ-007: Recursive functions and termination**

Decision: partial correctness by default; termination is explicit

Tether must distinguish two different correctness claims:

**Partial correctness:** If a function terminates normally, its postconditions hold.

**Total correctness:** The function terminates, and its postconditions hold.

Total correctness is stronger. Requiring it for every function would be inappropriate for operating-system development.

A scheduler, interrupt dispatcher, kernel event loop, or idle routine may intentionally execute indefinitely.

### **Termination declarations**

Use:

```
#[terminates]
#[decreases(self.remaining)]
pub fn process_remaining(&mut self) {
    // Implementation
}
```

The `decreases` expression is a ranking function.

It must map execution states into a well-founded ordering, and that value must strictly decrease on every relevant recursive call or loop iteration.

Tether should initially support:

| Measure                             | Support              |
| ----------------------------------- | -------------------- |
| Natural numbers                     | Required             |
| Nonnegative integers                | Required             |
| Lexicographic tuples                | Required             |
| Structural recursion                | Required             |
| Mutual recursion                    | Required             |
| User-defined well-founded relations | Advanced proof layer |
| Multiset orderings                  | Advanced proof layer |

For example, a lexicographic measure:

\\[ (a,b) >\_{\mathrm{lex}} (a',b') \\]

holds when either \\(a>a'\\), or \\(a=a'\\) and \\(b>b'\\).

This is useful when an algorithm has nested progress conditions rather than one simple counter.

### **Recursive function rules**

1. Recursive calls must obey the declared termination measure when total termination is claimed.
2. Mutually recursive functions require a shared well-founded argument.
3. Recursive logical functions must terminate.
4. Nonterminating executable functions are permitted.
5. An unproven termination claim cannot be labeled verified.

The verifier must also distinguish logical termination from stack safety. A mathematically terminating recursive function can still exhaust a finite kernel stack. Stack-resource bounds belong to the memory and execution models.

**Final decision:** Partial correctness is the default. `#[terminates]` explicitly requests a total-correctness obligation.

## **TTH-006-OQ-008: Contracts across modules and package boundaries**

Decision: modular proof through verified interface contracts

Tether should use **contract-based module verification**.

A module's public interface must expose enough semantic information for another module to reason about it without inspecting its implementation.

Each verified interface should contain:

| Interface information    | Purpose                                 |
| ------------------------ | --------------------------------------- |
| Public types and layouts | Type and representation compatibility   |
| Preconditions            | Caller obligations                      |
| Postconditions           | Callee guarantees                       |
| Type invariants          | Object correctness                      |
| Modification footprints  | Permitted state changes                 |
| Effect declarations      | Permitted operations                    |
| Ownership requirements   | Resource and lifetime obligations       |
| Generic constraints      | Assumptions on type parameters          |
| Trait contracts          | Requirements for implementations        |
| Trusted assumptions      | Explicit external trust boundary        |
| Verification status      | Proven, checked, trusted, or unresolved |

### **Compilation behavior**

Suppose module A calls a function in module B.

A should only need to establish B's preconditions and rely on B's documented guarantees.

B independently proves that its implementation satisfies those guarantees.

This creates a compositional chain:

\\[ \text{Caller proof} + \text{Callee guarantee} \Rightarrow \text{Composed correctness} \\]

The proof must refer to the exact interface identity used during compilation.

### **Contract compatibility**

Implementations must respect their published contracts.

For a function implementation:

- Its preconditions must not be stronger than the interface preconditions.
- Its postconditions must be at least as strong as the interface guarantees.
- Its modification footprint must not exceed the interface's permitted footprint.

A module cannot silently strengthen a caller's obligations or weaken guarantees already relied upon by dependent modules.

### **Artifact management**

Each verified module should produce:

- A compiled object or library.
- A semantic interface artifact.
- A verification manifest.
- Proof dependencies.
- Trusted assumptions.
- Source and dependency hashes.

When a public contract changes, dependent proof artifacts are invalidated or revalidated as appropriate.

An implementation-only change need not invalidate callers' proofs when the public contract remains unchanged and the new implementation independently satisfies it.

**Final decision:** Modules verify against contracts, not hidden implementation details. Public contracts are versioned semantic interfaces.

## **TTH-006-OQ-009: State invariants across asynchronous suspension**

Decision: suspension points are invariant boundaries

Async functions introduce a subtle problem: execution can pause while an object remains alive, and other code may observe or interact with its suspended state.

Tether should model an async function as a state machine whose states include its suspended execution state.

An invariant must hold whenever control leaves the async execution context in a way that makes its state externally observable.

This includes:

1. Returning `Pending`.
2. Yielding to a scheduler.
3. Suspending at an `await`.
4. Being resumed.
5. Cancellation.
6. Destruction of the suspended future.

### **Suspension invariant**

Use the proposed attribute:

```
#[suspend_invariant(self.request_is_consistent())]
pub async fn process_request(&mut self) {
    // Implementation
}
```

The invariant must hold whenever the function suspends and returns control to its executor.

The implementation may temporarily violate an internal invariant during an uninterrupted execution segment, provided it restores the invariant before exposing that state.

### **Ownership across suspension**

The ownership rules must prevent references from becoming invalid while suspended.

In particular:

- A borrowed object must outlive the suspended computation.
- A mutable borrow must not be accessed through another conflicting path.
- A future that contains self-referential data must have valid pinning and movement guarantees.
- A future moved between execution contexts must satisfy the relevant thread-safety and ownership requirements.
- The verifier must account for all initialized and uninitialized fields in each suspended state.

Pinning is especially important for self-referential futures. Tether must distinguish a stable address guarantee from ordinary ownership.

### **Cancellation semantics**

Cancellation is not an unusual edge case. It is part of async execution semantics.

A cancelled future must be safely destructible even when it is suspended halfway through a multi-step operation.

Tether must verify that:

- Already-acquired resources are released or transferred correctly.
- Partially initialized state is handled correctly.
- Locks and ownership permissions are not leaked.
- Destruction does not assume the operation completed.
- Persistent external effects are not treated as though they were automatically rolled back.

This last point matters for device I/O, DMA, filesystem operations, and network operations. Cancelling a task does not magically undo something that has already happened outside the program.

TTH-009 should define exact cancellation and destruction behavior; TTH-008 should define synchronization between tasks.

**Final decision:** Invariants must hold at suspension and cancellation boundaries, with explicit ownership and pinning rules for state retained across suspension.

## **TTH-006-OQ-010: Concurrent permissions and rely-guarantee reasoning**

Decision: separation logic plus rely-guarantee reasoning

Tether should combine its permission-based memory logic with rely-guarantee reasoning for concurrent execution.

These solve related but different problems.

- Separation logic describes which resources a component owns and may access.
- Rely-guarantee reasoning describes how the environment may interfere with a component while it executes.

Both are necessary for multicore operating systems.

### **10.1 Memory permissions**

The permission model from OQ-004 becomes the foundation:

- Exclusive ownership permits mutation.
- Fractional permissions permit shared reading.
- Ownership can be transferred through explicit synchronization.
- Disjoint memory can be reasoned about independently.

The language's mandatory ownership and data-race rules still apply even when formal verification is disabled.

### **10.2 Rely-guarantee model**

For each concurrent component \\(i\\), define:

\\[ R_i = \text{environment transitions permitted by component } i \\]

\\[ G_i = \text{transitions component } i \text{ promises to perform} \\]

A component proves its behavior assuming the environment respects \\(R_i\\), while proving that its own behavior respects \\(G_i\\).

For components \\(i\\) and \\(j\\), a basic compositional requirement is:

\\[ G_j \subseteq R_i \\]

The environment behavior permitted by every other participating component must be allowed by \\(i\\)'s rely relation.

This provides a way to prove concurrent components against explicit interference assumptions rather than pretending that other CPUs do not exist.

### **10.3 Synchronization invariants**

Tether should support logical resource transfer through synchronization primitives.

For a mutex:

1. The mutex protects an invariant.
2. Acquiring the mutex grants access to the protected resource.
3. The holder may temporarily open the invariant.
4. Releasing the mutex requires restoring the invariant.
5. Other participants cannot access the protected resource without the required permission.

For atomics, the model must include the exact memory-ordering rules specified by TTH-008.

The proof system must understand the difference between:

- Relaxed atomic access.
- Acquire operations.
- Release operations.
- Acquire-release operations.
- Sequentially consistent operations.

It must also support reasoning about linearization points in concurrent data structures.

### **10.4 Hardware concurrency**

The proof model must eventually cover:

- Multiple CPU cores.
- Interrupt handlers.
- DMA devices.
- Shared-memory communication.
- Lock-free algorithms.
- Atomic state transitions.
- Memory reclamation.
- Scheduler handoffs.
- Async task migration.

DMA deserves special care: a CPU ownership permission cannot authorize the CPU to modify memory while the device owns it.

### **10.5 What this does not prove automatically**

A permission system and rely-guarantee model do not automatically establish:

- Deadlock freedom.
- Starvation freedom.
- Scheduler fairness.
- Real-time deadline satisfaction.
- Progress under arbitrary hardware failures.

Those require additional temporal, liveness, and scheduling specifications. TTH-008 and TTH-007 must define how these obligations are expressed.


# **TTH-007: Effect System and Execution Semantics**

Proposed specification

Architecture

TTH-007 defines what a Tether operation is allowed to do, how those permissions are declared and checked, and what observable behavior the language guarantees during execution.

The central principle:

**Every externally observable effect must be explicit, statically checked, and compatible with the execution context in which it occurs.**

Tether must not allow a function to secretly allocate memory, perform I/O, block a CPU, modify global state, or interact with hardware when its declared interface promises none of those things.

This specification builds on TTH-004's ownership rules, TTH-005's memory model, and TTH-006's contract system.

## **1. Design objectives**

TTH-007 has ten objectives:

1. Define a closed, extensible taxonomy of effects.
2. Require explicit effect declarations at function and interface boundaries.
3. Check effects transitively across function calls.
4. Support effect polymorphism for generic and higher-order code.
5. Separate effects from ownership, capabilities, and safety permissions.
6. Define execution-context restrictions, particularly for kernel and interrupt code.
7. Give asynchronous operations precise creation, polling, suspension, and cancellation semantics.
8. Define deterministic execution ordering where the language promises it.
9. Make hidden effects, implicit blocking, and unexpected resource consumption detectable.
10. Preserve observable semantics when lowering to LLVM IR.

The effect system is a compile-time enforcement mechanism. It is not a runtime security boundary, and a declared effect does not grant authority to perform that effect.

## **2. Fundamental model**

Tether distinguishes four concepts that must never be conflated.

| Concept           | Question it answers                                   |
| ----------------- | ----------------------------------------------------- |
| Effect            | What observable operation may this code perform?      |
| Capability        | What authority does this code possess?                |
| Ownership         | Which resources may this code access or mutate?       |
| Execution context | Under what runtime conditions is this code executing? |

Consider a kernel function that writes to a device register.

It needs:

- An appropriate device-memory capability.
- Valid ownership or access permission for the device mapping.
- An execution context where that operation is permitted.
- A declared hardware I/O write effect.

Having only one of these does not establish the others.

### **2.1 Effect sets**

Let the effect set of a function \\(f\\) be:

\\[ E(f)=\\{e_1,e_2,\ldots,e_n\\} \\]

Every operation performed by the function must belong to its declared effect set, be covered by an explicitly declared effect parameter, or be a language-defined local operation with no externally observable effect.

For a function calling another function:

\\[ E(f) \supseteq E(g) \\]

where \\(g\\) is the callee, subject to explicit effect parameters and effect-set constraints.

The implementation may use fewer effects than its declaration permits, but it must never exceed the declared set.

This gives Tether a straightforward subeffecting rule:

\\[ E\_{\mathrm{implementation}} \subseteq E\_{\mathrm{declaration}} \\]

No implicit effect widening is allowed.

## **3. Effect taxonomy**

Effects are divided into families. An effect may have parameters identifying the affected resource, memory region, device, or execution domain.

The following taxonomy is the proposed core.

### **3.1 Memory and state effects**

| Effect                   | Meaning                                        |
| ------------------------ | ---------------------------------------------- |
| `memory_read(region)`    | Reads externally owned or shared mutable state |
| `memory_write(region)`   | Modifies externally owned or shared state      |
| `allocation(domain)`     | Requests storage from an allocation domain     |
| `deallocation(domain)`   | Releases storage to an allocation domain       |
| `mapping(domain)`        | Establishes a memory mapping                   |
| `unmapping(domain)`      | Removes a memory mapping                       |
| `memory_protect(domain)` | Changes memory permissions                     |
| `memory_reclaim(domain)` | Reclaims previously released storage           |

Ordinary local computations and accesses to exclusively owned local values do not automatically constitute externally observable effects. Reading an immutable argument does not make a function impure.

The effect parameters identify the relevant resource domain. For example, `allocation(KernelHeap)` is distinct from `allocation(UserHeap)`.

### **3.2 Hardware and device effects**

| Effect                          | Meaning                                      |
| ------------------------------- | -------------------------------------------- |
| `io_read(device)`               | Reads a device or MMIO resource              |
| `io_write(device)`              | Writes a device or MMIO resource             |
| `dma_submit(device)`            | Transfers work or ownership to a DMA device  |
| `dma_complete(device)`          | Processes device completion                  |
| `cache_maintenance(domain)`     | Performs required cache operations           |
| `device_control(device)`        | Performs a declared device-control operation |
| `privileged_instruction(class)` | Executes a privileged hardware instruction   |

These effects must be paired with appropriate capabilities and TTH-005 memory rules.

A declaration such as `io_write(NetworkDevice)` does not itself authorize writing to a device. The code must also possess the required device capability and valid access rights.

### **3.3 Concurrency and scheduling effects**

| Effect              | Meaning                                        |
| ------------------- | ---------------------------------------------- |
| `atomic_read`       | Performs an atomic read                        |
| `atomic_write`      | Performs an atomic write                       |
| `atomic_rmw`        | Performs an atomic read-modify-write           |
| `synchronize`       | Participates in synchronization                |
| `block`             | May block the current execution context        |
| `wake`              | Wakes another execution context                |
| `task_spawn`        | Creates or schedules a task                    |
| `task_join`         | Waits for task completion                      |
| `scheduler_yield`   | Voluntarily yields execution                   |
| `context_switch`    | Causes or requests an execution-context switch |
| `interrupt_control` | Changes interrupt enablement or masking state  |
| `suspend`           | Suspends an asynchronous execution             |

Atomic operations still require their memory-ordering semantics from TTH-008. The effect declaration does not substitute for an ordering specification.

### **3.4 External and nondeterministic effects**

| Effect                     | Meaning                                   |
| -------------------------- | ----------------------------------------- |
| `foreign_call(abi)`        | Crosses a foreign-function boundary       |
| `clock_read(source)`       | Reads an external clock                   |
| `entropy_read(source)`     | Obtains external entropy                  |
| `environment_read(source)` | Reads externally controlled state         |
| `external_io(channel)`     | Performs external input/output            |
| `process_control`          | Changes process or execution-domain state |

These effects matter because external inputs can make a function nondeterministic even when its implementation contains no obvious random-number generator.

A function reading a hardware timer, for example, is not referentially transparent.

### **3.5 Control-flow effects**

| Effect    | Meaning                                  |
| --------- | ---------------------------------------- |
| `panic`   | Enters the language panic mechanism      |
| `abort`   | Terminates the current execution domain  |
| `unwind`  | Performs stack unwinding where supported |
| `diverge` | May fail to return normally              |

These are control-flow properties rather than ordinary data mutations, but the effect system must track them because they affect which code can safely call a function.

Returning an ordinary `Result::Err` is not an effect. It is an ordinary return value. TTH-009 defines the full error and failure semantics.

### **3.6 Effect taxonomy rules**

The taxonomy is closed for each language version.

A library may introduce named effect aliases and group existing effects, but it cannot silently invent a new primitive effect that the compiler does not understand.

New primitive effects require a language or compiler extension with defined semantics, checking rules, and lowering behavior.

This avoids the problem of arbitrary user-defined effect labels that the compiler cannot actually enforce.

## **4. Effect declaration syntax**

Tether uses Rust-style attributes for function effect declarations.

The proposed syntax is:

```
#[effects(memory_read(input), memory_write(output))]
pub fn copy_data(
    input: &[u8],
    output: &mut [u8],
) -> Result<(), CopyError> {
    // Implementation
}
```

The effect list describes the maximum externally observable behavior of the function.

It does not describe every ordinary machine instruction. A local integer addition, local variable assignment, or read from an immutable input does not need its own effect declaration.

### **4.1 Empty effect sets**

A function that performs no externally observable effects must declare an empty set:

```
#[effects()]
pub fn calculate(left: u64, right: u64) -> u64 {
    return left + right;
}
```

There is no implicit effect declaration for an omitted attribute.

A missing effect declaration is a compile error for functions governed by TTH-007.

This is deliberately strict. Otherwise, the compiler would have to infer whether a function is safe to call from an interrupt handler, whether it allocates, or whether it blocks.

### **4.2 Parameterized effects**

Effect parameters refer to statically identifiable resources or resource classes.

```
#[effects(
    memory_read(packet),
    io_write(NetworkDevice)
)]
pub fn transmit(packet: &Packet) {
    // Implementation
}
```

The subjects of effects must resolve to valid names in the function's semantic scope or to declared resource types.

An effect cannot refer to an arbitrary runtime value and thereby create a new runtime permission.

### **4.3 Effect aliases**

Large subsystems should not need to repeat long effect lists everywhere.

Tether should support named effect sets.

Illustrative syntax:

```
#[effect_set]
pub type NetworkTransmitEffects = (
    memory_read,
    io_write,
    dma_submit,
);
```

A function can reference a named set:

```
#[effects(NetworkTransmitEffects)]
pub fn transmit_packet(packet: &Packet) {
    // Implementation
}
```

An alias expands to a known set of primitive effects. It does not create new primitive semantics.

Effect aliases must be immutable after compilation and resolved before verification.

### **4.4 Effect declarations on interfaces**

Function types and callable interfaces must carry effect information.

An indirect call through a function pointer must be checked against the pointer's declared effects, not merely the effects of the concrete implementation that happens to be called in one execution.

Illustrative syntax:

```
#[effects(io_write(NetworkDevice))]
pub type DeviceWriter = fn(&Packet) -> Result<(), IoError>;
```

Trait methods also require effect declarations. Every implementation must respect the effects of the interface it implements.

An implementation may use fewer effects than allowed, but may not introduce additional effects without changing the interface contract.

## **5. Transitive effect checking**

Every function body is checked against its declared effect set.

For a call graph, effects propagate from callees to callers.

Consider:

```
#[effects(memory_read)]
pub fn read_status() -> Status {
    // ...
}

#[effects(memory_read, memory_write)]
pub fn refresh_status() {
    let status: Status = read_status();
    update_cached_status(status);
}
```

The caller must declare all effects of the functions it invokes, after accounting for explicit effect parameters and any statically established specialization.

### **5.1 Direct calls**

For a direct call:

\\[ E(\text{callee}) \subseteq E(\text{caller}) \\]

If this relation does not hold, compilation fails.

### **5.2 Indirect calls**

Function pointers, closures, callbacks, and dynamically dispatched trait methods must preserve effect signatures.

A caller cannot assume that a callback is harmless merely because one known implementation currently has no effects.

The declared callable type determines the permitted effect set.

### **5.3 Generic functions and effect polymorphism**

Tether needs effect polymorphism. Without it, generic wrappers would have to either overdeclare effects or duplicate implementations.

An effect parameter represents an explicit variable effect set.

Illustrative syntax:

```
pub fn apply<T, effect E>(
    callback: fn(T) -> T #[effects(E)],
    value: T,
) -> T
#[effects(E)]
{
    return callback(value);
}
```

Here, `E` is an explicitly declared effect parameter, not an inferred type.

The exact surface grammar is a language-level extension, but these semantics are required:

- Effect parameters must be declared explicitly.
- They may be constrained by upper bounds.
- They may be forwarded to other generic functions.
- They may not expand beyond their declared bounds.
- A concrete instantiation must resolve to a concrete effect set before code generation.
- Effect parameters must not grant capabilities or ownership permissions.

For example, a wrapper can preserve the callback's effects without pretending that it knows what the callback does.

### **5.4 Higher-order functions**

A function accepting another function must specify the accepted callback effect set.

A callback with more effects than the accepted signature cannot be passed.

A callback with fewer effects may be passed because its behavior is a valid subset.

This rule applies to:

- Closures.
- Function pointers.
- Trait-object calls.
- Generic callback interfaces.
- Scheduler callbacks.
- Interrupt callbacks.

## **6. Effects, capabilities, and unsafe operations**

The effect system must not replace the capability system.

These are independent checks:

| Check              | Enforces                            |
| ------------------ | ----------------------------------- |
| Effect checker     | Declared operations                 |
| Capability checker | Authority to access a resource      |
| Ownership checker  | Legal resource access and mutation  |
| Safety checker     | Validity of the operation           |
| Context checker    | Whether the operation is legal here |

For example:

```
#[effects(io_write(DeviceA))]
pub fn write_device() {
    // ...
}
```

This declaration permits the function's interface to include a device write. It does not grant access to `DeviceA`.

The implementation must possess the relevant capability and satisfy the MMIO rules.

### **6.1 Unsafe is not an effect**

`unsafe` describes a safety boundary, not an external operation.

A function may be unsafe without performing I/O, and a completely safe function may perform I/O through a properly controlled capability.

Therefore:

- `unsafe` does not automatically grant every effect.
- An effect declaration does not make unsafe code safe.
- An unsafe block does not bypass effect checking.
- Unsafe operations still require declared effects and valid permissions.

TTH-010 defines the trusted and unsafe boundaries in greater detail.

### **6.2 Capability acquisition**

Capabilities must be obtained through explicit authority-bearing operations.

An effect declaration cannot manufacture a capability, and an effect alias cannot make an inaccessible resource accessible.

The compiler must also prevent a capability from escaping its declared lifetime or authority scope.

## **7. Pure functions and determinism**

Tether should define three distinct notions.

**Effect-free:** A function declares no externally observable effects.

**Pure:** A function has no externally observable effects and produces the same result for the same logical inputs and immutable state.

**Logical:** A function is eligible for use in TTH-006 specification expressions and proofs.

These are not interchangeable.

An effect-free function could still depend on an explicitly modeled nondeterministic input supplied as an argument. A pure function cannot secretly read a changing clock or mutable global state. A logical function has additional restrictions, including termination and the logical type rules.

### **7.1 Pure functions**

A pure function:

- Does not mutate external state.
- Does not perform I/O.
- Does not allocate observable resources.
- Does not access mutable global state.
- Does not read clocks or entropy sources.
- Does not synchronize with other execution contexts.
- Does not call functions with observable effects.

Reads from its immutable arguments and its own local state are permitted.

A pure function may still fail to terminate unless it also carries a termination guarantee under TTH-006.

### **7.2 Deterministic execution**

A function that does not use nondeterministic effects should behave deterministically for identical inputs and equivalent initial state, subject to the defined execution semantics.

Tether must explicitly classify externally influenced operations such as:

- Timer reads.
- Randomness and entropy.
- Device status reads.
- Network input.
- Concurrent state observations.
- Scheduler and execution-context observations.

They must not be disguised as pure computations.

## **8. Execution contexts**

The same operation can be valid in one execution context and catastrophically unsafe in another.

Allocating memory in ordinary kernel task context may be permitted. Performing the same allocation from a non-reentrant interrupt handler can deadlock or corrupt allocator state.

Tether therefore needs an execution-context system.

### **8.1 Core contexts**

| Context          | Description                                               |
| ---------------- | --------------------------------------------------------- |
| `task`           | Ordinary synchronous task execution                       |
| `interrupt`      | Hardware interrupt handler                                |
| `nmi`            | Non-maskable interrupt handler                            |
| `atomic_section` | Execution inside an atomic or interrupt-protected section |
| `async_poll`     | Polling an asynchronous computation                       |
| `panic`          | Failure-handling execution                                |
| `boot`           | Early system initialization                               |
| `shutdown`       | Controlled system teardown                                |
| `const_eval`     | Compile-time evaluation                                   |

These are semantic execution contexts, not necessarily runtime objects.

A function must declare the contexts in which it is valid.

Illustrative syntax:

```
#[contexts(task, async_poll)]
#[effects(memory_read, memory_write)]
pub fn update_state() {
    // ...
}
```

A function with no explicit context declaration is valid only in ordinary task context.

### **8.2 Context restrictions**

Each context defines an allowed effect policy.

| Effect                     | Task                 | Interrupt                | NMI        | Panic       |
| -------------------------- | -------------------- | ------------------------ | ---------- | ----------- |
| Ordinary memory read/write | Yes                  | Restricted               | Restricted | Restricted  |
| Heap allocation            | Capability-dependent | No by default            | No         | No          |
| Blocking                   | Yes                  | No                       | No         | No          |
| Async suspension           | Yes                  | No                       | No         | No          |
| Scheduler yield            | Yes                  | No                       | No         | No          |
| Device I/O                 | Capability-dependent | Restricted               | Restricted | Restricted  |
| Atomic operations          | Yes                  | Yes, subject to ordering | Restricted | Restricted  |
| Panic reporting            | Yes                  | Restricted               | Restricted | Specialized |

This table defines default policy, not permission to bypass device-specific or architecture-specific restrictions.

### **8.3 Context compatibility**

A function callable from an interrupt handler must be valid under interrupt restrictions.

The compiler checks the entire transitive call graph, not just the function's top-level attributes.

For example, an interrupt handler cannot call a function that indirectly acquires a sleeping mutex or allocates memory from an unrestricted heap.

A function that is safe in ordinary task context cannot become interrupt-safe simply because the programmer labels it that way.

### **8.4 Context transitions**

Certain operations change execution context:

- Interrupt entry and return.
- Scheduler transitions.
- Task creation and execution.
- Async suspension and resumption.
- Panic entry.
- Boot and shutdown phase transitions.

These transitions require explicit semantics and must be accounted for by the relevant runtime or privileged subsystem.

Tether should reject arbitrary user-defined context transitions in safe code.

### **8.5 Context propagation**

A function called within a restricted context inherits the restrictions of that context.

A context transition must be represented by an explicitly defined operation with the necessary capability.

There is no implicit transition from interrupt context to ordinary task context. Deferring work to a task requires an explicit scheduling or work-queue operation.

## **9. Async execution effects**

Async functions require special treatment because calling an async function does not execute its body immediately.

Tether must distinguish three phases:

1. Future construction.
2. Future polling and resumption.
3. Future cancellation and destruction.

These phases can have different effects.

### **9.1 Future construction**

An async function call constructs a future representing the suspended computation.

Construction must not silently allocate heap storage.

If the future is stored on the stack or embedded in another object, that storage is governed by the normal memory model.

If a runtime scheduler allocates task storage, the scheduler's allocation effect must be declared separately.

### **9.2 Poll effects**

The function's body executes when the future is polled.

Its memory operations, I/O, synchronization, and other effects belong to the poll phase.

Illustrative declaration:

```
#[async_effects(
    poll(
        memory_read(self),
        memory_write(self),
        io_read(NetworkDevice),
        suspend
    )
)]
pub async fn receive_packet() -> Result<Packet, NetworkError> {
    // ...
}
```

The syntax here is a proposed specialization of the effect attribute, not a separate runtime permission system.

### **9.3 Cancellation and destruction effects**

A future can be cancelled at a suspension point.

Its destruction may release resources, clean partially initialized state, or perform other permitted operations.

Those effects must be declared and checked independently.

Cancellation and destruction must not:

- Suspend again.
- Yield to the scheduler.
- Block indefinitely.
- Assume the asynchronous operation completed.
- Access resources whose ownership has already transferred elsewhere.

The exact destruction rules are shared with TTH-009.

### **9.4 Suspension boundaries**

Before returning control to an executor, a future must:

- Preserve all required suspension invariants.
- Preserve valid ownership of retained resources.
- Preserve the validity of references stored in its state.
- Respect pinning requirements.
- Avoid holding resources prohibited across suspension.

A future must not retain a reference whose lifetime ends before it can be resumed.

### **9.5 Async effects are not thread-safety guarantees**

An async function is not automatically safe to execute concurrently.

Tether must separately verify:

- Whether a future may move between threads.
- Whether it may be polled concurrently.
- Whether cancellation can race with execution.
- Whether its internal resources are synchronized.

These properties integrate with TTH-008.

## **10. Destruction and implicit effects**

Destruction is one of the most dangerous sources of hidden effects in a systems language.

An object can perform work when it leaves scope even though the programmer did not write an explicit function call at that location.

Tether must include destructor effects in the enclosing function's effect analysis.

### **10.1 Destructor declarations**

A destructor has an explicit effect set.

Illustrative syntax:

```
#[effects(memory_write(self), deallocation(KernelHeap))]
impl Drop for KernelBuffer {
    fn drop(&mut self) {
        // Release storage
    }
}
```

The destructor cannot exceed its declared effects.

Any function that may destroy a `KernelBuffer` must be permitted to perform those effects.

### **10.2 Destruction restrictions**

Implicit destructors must be:

- Non-suspending.
- Non-blocking.
- Bounded in execution.
- Non-panicking.
- Safe for the destruction context.
- Correct for partially initialized objects.

Operations such as closing a device, waiting for a DMA transfer, flushing a filesystem, or performing network I/O must not be hidden inside implicit destruction.

Those operations should be explicit methods with explicit effects.

This makes scope exit predictable, particularly in interrupt and panic contexts.

### **10.3 Destruction order**

Tether should define destruction order as follows:

- Local variables: reverse declaration order.
- Struct fields: declaration order.
- Array elements: increasing index order.
- Nested objects: recursively follow their containing object's destruction order.
- Partially initialized aggregates: destroy only successfully initialized components, in the corresponding reverse initialization order.

A return, early exit, or propagated error must perform the required destruction sequence before transferring control to its destination.

### **10.4 Conditional destruction**

The compiler must track initialization state for aggregates and locals.

It must never invoke a destructor on an uninitialized object or destroy the same object twice.

This obligation connects directly to TTH-005's initialization and object-lifetime model.

## **11. Execution semantics**

Effect declarations define which observable operations are permitted. TTH-007 must also define how execution orders those operations.

The goal is to eliminate unspecified behavior that would make systems code difficult to reason about.

### **11.1 Evaluation order**

Tether adopts deterministic, left-to-right evaluation.

The rules are:

| Construct           | Evaluation order                                |
| ------------------- | ----------------------------------------------- |
| Function call       | Callee, then arguments left to right            |
| Binary expression   | Left operand, then right operand                |
| Tuple               | Elements left to right                          |
| Array literal       | Elements left to right                          |
| Struct literal      | Fields in declaration order                     |
| Assignment          | Destination place, then right-hand side         |
| Compound assignment | Evaluate destination once, then right-hand side |
| Function arguments  | Left to right                                   |
| Match               | Scrutinee once, then arms in source order       |
| Logical `&&`        | Left first; right only if required              |
| Logical `\\|\\|`    | Left first; right only if required              |

There is no unsequenced evaluation of two expressions.

This avoids C-style cases where the result depends on an unspecified relationship between evaluations.

### **11.2 Single evaluation**

An expression with observable effects must execute exactly as many times as its language semantics specify.

The compiler must not duplicate an expression whose evaluation performs an observable operation.

For example, a hardware register read must not be duplicated merely because LLVM determines that two surrounding computations would produce equivalent results under ordinary memory assumptions.

### **11.3 Short-circuit evaluation**

Boolean operators `&&` and `||` use short-circuit semantics.

The second operand is evaluated only when the first operand does not determine the result.

This behavior is part of the language definition and must remain intact under optimization.

### **11.4 Assignment and mutation**

The destination of an assignment is evaluated once.

For compound assignment, the compiler must not evaluate an index or pointer expression twice.

For example:

```
array[next_index()] += calculate_value();
```

`next_index()` is evaluated exactly once.

This rule is particularly important when index calculations have externally observable effects.

### **11.5 Control-flow semantics**

The language must define the behavior of:

- Function returns.
- Early returns.
- Loop exits.
- Loop continuation.
- Pattern matching.
- Error propagation.
- Destruction on scope exit.
- Panic and abort transitions.

Error propagation returns through the ordinary function result mechanism, subject to TTH-009's rules. It does not bypass required destruction.

### **11.6 Integer and floating-point execution**

TTH-007 does not redefine arithmetic semantics.

Those belong to TTH-003.

However, it imposes an important backend requirement: LLVM lowering must preserve the exact arithmetic mode selected by the Tether type and operation.

The compiler must not introduce assumptions that contradict overflow, wrapping, saturating, checked, or floating-point semantics.

### **11.7 Observable execution trace**

For formal reasoning, execution can be modeled as:

\\[ \operatorname{Eval}(e,\sigma,c) = (v,\sigma',\tau) \\]

Where:

- \\(e\\) is the expression.
- \\(\sigma\\) is the initial program state.
- \\(c\\) is the execution context.
- \\(v\\) is the resulting value or control outcome.
- \\(\sigma'\\) is the resulting state.
- \\(\tau\\) is the ordered trace of observable effects.

The effect checker establishes that every event in \\(\tau\\) is permitted by the relevant function declaration and execution context.

TTH-008 extends this model to concurrent interleavings and memory ordering.

## **12. External nondeterminism**

Systems programs interact with the physical world. Tether must not pretend those interactions are deterministic.

A clock read, external device response, entropy source, or network packet introduces externally controlled information.

These operations must produce explicit effects.

A function reading a hardware clock might declare:

```
#[effects(clock_read(SystemClock))]
pub fn read_time() -> Timestamp {
    // ...
}
```

The compiler can still optimize computations around the operation, but it cannot replace the read with a stale cached value when the semantics require an actual observation.

### **12.1 Nondeterministic inputs**

The language should classify external inputs separately from ordinary deterministic computations.

This is important for:

- Reproducible tests.
- Deterministic simulation.
- Formal verification.
- Replay-based debugging.
- Security analysis.
- Fault injection.

### **12.2 Deterministic execution mode**

Tether should permit a restricted deterministic profile in which access to selected nondeterministic sources is rejected unless explicitly routed through a supplied input interface.

This is useful for reproducible tests and simulated hardware environments.

It must not imply that a concurrent program is automatically deterministic. Scheduling and synchronization remain separate sources of nondeterminism.

## **13. Allocation and resource effects**

Memory allocation is a particularly important effect for kernel development.

Tether must distinguish storage domains and must not hide allocation behind an ordinary operation.

### **13.1 Explicit allocation effects**

Allocation functions must declare the domains they may use.

For example:

```
#[effects(allocation(KernelHeap))]
pub fn allocate_buffer(size: usize) -> Result<Buffer, AllocError> {
    // ...
}
```

The function may allocate from the declared kernel heap, but this does not authorize it to allocate from another domain.

A function that can allocate from multiple domains must declare each one.

### **13.2 Allocation failure**

Allocation failure is represented through the function's ordinary return type.

It is not automatically a panic or an effect.

For example, returning `Err(AllocError::OutOfMemory)` is ordinary control flow. An implementation that panics on allocation failure must additionally declare the appropriate control-flow effect.

### **13.3 Hidden allocations**

The compiler must account for allocations that originate indirectly from:

- Container growth.
- Formatting.
- String conversion.
- Closure or callback storage.
- Task creation.
- Dynamic dispatch support.
- Runtime support routines.
- Library functions.
- Compiler-generated helper code.

A function cannot claim an empty allocation effect set merely because its source code contains no explicit allocation expression.

### **13.4 Allocation-free guarantees**

A function may explicitly declare that it must not allocate.

This is equivalent to excluding every allocation effect from its permitted effect set.

The guarantee must hold transitively, including destructor calls and compiler-generated operations.

This is essential for interrupt handlers, allocator internals, panic handling, and other sensitive operating-system code.

### **13.5 Blocking and allocation budgets**

Tether should support future resource-bound declarations such as maximum stack use, maximum allocation, or maximum execution steps.

However, these are not ordinary effect categories. They are quantitative resource contracts and should be specified separately, with proof obligations and runtime enforcement rules.

TTH-008 can establish how resource bounds interact with real-time scheduling.

## **14. Effect and context checking in separate compilation**

Effects are part of a function's semantic interface.

A caller must be able to verify effect compatibility using the imported interface without reading the implementation.

### **14.1 Interface requirements**

Every exported callable interface must contain:

- Its effect set.
- Its permitted execution contexts.
- Any effect parameters.
- Any destructor effects on exposed types.
- Its relevant capabilities and ownership requirements.
- Its failure and suspension properties.

### **14.2 Interface compatibility**

An implementation may reduce the effect set of an interface but cannot exceed it.

For example, an implementation requiring `io_write` cannot satisfy an interface that declares no I/O.

Changing a public effect declaration is a semantic interface change.

Dependent modules must revalidate compatibility.

### **14.3 Foreign functions**

Foreign function declarations must specify effects explicitly.

A foreign implementation cannot be treated as effect-free simply because the compiler cannot inspect its source code.

The declared effect set is a trusted interface assumption until independently verified.

The compiler must check that the foreign function's declared effects fit the call site's permitted effect set.

TTH-011 and TTH-012 define the specific C and Rust boundary rules.

### **14.4 Standard library and compiler-generated code**

Tether's standard library must be checked under the same effect rules as user code.

Compiler-generated operations must either:

- Be specified by the language as having known effects, or
- Be represented by an explicitly effectful compiler-generated operation.

There must be no privileged category of invisible standard-library or compiler effects that bypasses checking.

## **15. LLVM lowering and backend requirements**

TTH-007's effect analysis belongs to Tether's semantic frontend.

The effect system must not become a second optimization system.

Tether performs:

- Effect declaration validation.
- Transitive effect checking.
- Context compatibility checking.
- Capability and ownership validation.
- Semantic lowering into LLVM IR.

LLVM performs:

- Optimization.
- Instruction selection.
- Register allocation.
- Machine-code generation.

### **15.1 Effect preservation**

Tether must lower effectful operations into LLVM IR that preserves their defined observable semantics.

Examples include:

- Device and volatile accesses.
- Atomic operations and their ordering.
- Synchronization operations.
- External calls.
- Memory mapping operations.
- Allocation and deallocation calls.
- Explicit control-flow failure paths.

A hardware operation cannot be accidentally lowered as an ordinary memory access if its semantics require special treatment.

### **15.2 LLVM attributes**

Tether may attach LLVM function or instruction attributes where their semantics are fully justified by the Tether program.

It must not claim properties such as absence of memory access, absence of side effects, absence of unwinding, or guaranteed return unless the source semantics and verified implementation establish them.

An unverified contract cannot be used as an unjustified backend assumption.

### **15.3 Optimization independence**

All effect checking must be completed as a frontend correctness requirement.

The program must preserve its Tether-defined behavior at every supported LLVM optimization level.

A safety guarantee that only holds with optimizations disabled is not an acceptable safety guarantee.

### **15.4 Backend compatibility**

Each Tether release must pin its supported LLVM revision and validate that its effectful operations lower correctly against that revision.

The compiler must not depend on undocumented LLVM behavior for its memory, atomic, volatile, or external-call semantics.

## **16. Required conformance tests**

The effect system requires adversarial tests as well as ordinary positive tests.

| Test group    | Required coverage                                |
| ------------- | ------------------------------------------------ |
| `TTH-EFF-001` | Explicit declarations and missing-effect errors  |
| `TTH-EFF-002` | Direct-call transitive effects                   |
| `TTH-EFF-003` | Indirect calls and function-pointer effect types |
| `TTH-EFF-004` | Effect polymorphism and effect bounds            |
| `TTH-EFF-005` | Effect alias expansion                           |
| `TTH-EFF-006` | Capability/effect separation                     |
| `TTH-EFF-007` | Immutable reads and purity                       |
| `TTH-EFF-008` | Shared mutable state access                      |
| `TTH-EFF-009` | Hidden allocation detection                      |
| `TTH-EFF-010` | Destructor effect propagation                    |
| `TTH-EFF-011` | Function and trait-interface compatibility       |
| `TTH-EFF-012` | Foreign-function effect declarations             |
| `TTH-EFF-013` | Interrupt-context restrictions                   |
| `TTH-EFF-014` | NMI and panic-context restrictions               |
| `TTH-EFF-015` | Async construction, polling, and cancellation    |
| `TTH-EFF-016` | Suspension and resource retention                |
| `TTH-EFF-017` | Left-to-right evaluation                         |
| `TTH-EFF-018` | Exactly-once expression evaluation               |
| `TTH-EFF-019` | External nondeterminism tracking                 |
| `TTH-EFF-020` | Atomic and synchronization effect tracking       |
| `TTH-EFF-021` | LLVM effect-preservation validation              |
| `TTH-EFF-022` | Optimization-level semantic equivalence          |
| `TTH-EFF-023` | Compiler-generated effect accounting             |
| `TTH-EFF-024` | Effect alias and interface versioning            |

Particularly important adversarial cases include:

- A function declared allocation-free that allocates through a nested library call.
- An interrupt handler that calls a function which can indirectly block.
- A destructor that performs I/O despite its interface forbidding it.
- A callback with a larger effect set than the receiving function permits.
- A future that performs an allocation during cancellation.
- A supposedly pure function that reads a mutable global.
- A function that accesses device memory through an ordinary pointer rather than a valid device capability.
- An LLVM optimization that removes or duplicates an externally observable operation.

## **17. Formal invariants**

These are requirements of the language specification, not merely implementation recommendations.

**TTH-007-INV-001: Explicit Effects**

Every user-defined callable entity must have an explicit effect declaration. Missing declarations are compilation errors.

**TTH-007-INV-002: Effect Containment**

An implementation must never perform an effect outside its declared effect set.

**TTH-007-INV-003: Transitive Effect Closure**

The effect checker must account for direct calls, indirect calls, callbacks, destructors, library functions, and compiler-generated operations.

**TTH-007-INV-004: Capability Independence**

An effect declaration must never grant resource access or authority.

**TTH-007-INV-005: Ownership Independence**

Effect compliance must not substitute for ownership, borrowing, lifetime, initialization, or provenance checks.

**TTH-007-INV-006: Context Safety**

A function may execute only in contexts for which its implementation and complete call graph are valid.

**TTH-007-INV-007: Destruction Accounting**

All implicit destruction operations must be included in effect and context analysis.

**TTH-007-INV-008: Async Phase Separation**

Future construction, polling, suspension, and cancellation must have independently defined effect behavior.

**TTH-007-INV-009: Deterministic Evaluation**

Observable expression evaluations must follow the language-defined evaluation order.

**TTH-007-INV-010: No Hidden Allocation**

Every allocation must be represented by an allocation effect, including allocations introduced through libraries or generated code.

**TTH-007-INV-011: Backend Semantic Preservation**

LLVM lowering and optimization must preserve every observable behavior required by Tether semantics.

**TTH-007-INV-012: Optimization Independence**

Effect and safety correctness must not depend on a particular optimization level.

**TTH-007-INV-013: External Effect Transparency**

Hardware, clock, entropy, foreign-function, and other external interactions must be represented by declared effects.

**TTH-007-INV-014: No Implicit Effect Widening**

Generic instantiation, dynamic dispatch, callbacks, or interface substitution must not silently expand permitted effects.

## **18. Resolved design decisions**

| Area                | Decision                                                    |
| ------------------- | ----------------------------------------------------------- |
| Effect model        | Explicit, statically checked effect sets                    |
| Effect inference    | None; declarations required                                 |
| Effect polymorphism | Supported through explicit effect parameters                |
| Effect taxonomy     | Closed set of compiler-understood primitive effects         |
| Effect aliases      | Supported                                                   |
| Subeffecting        | Implementations may use subsets of declared effects         |
| Capabilities        | Independent of effects                                      |
| Ownership           | Independent of effects                                      |
| Unsafe              | Separate safety boundary                                    |
| Contexts            | Statically declared and checked                             |
| Async               | Construction, polling, and cancellation separated           |
| Destructors         | Effectful, bounded, nonblocking, nonsuspending              |
| Evaluation          | Deterministic left-to-right sequencing                      |
| Nondeterminism      | Explicitly represented                                      |
| Resource budgets    | Separate quantitative contracts                             |
| Backend             | Tether checks and lowers; LLVM optimizes and generates code |

One clarification to the earlier examples: `memory_read(region)` is intended for reads of externally observable or mutable state, not ordinary reads of immutable arguments or local owned values. Therefore, a minimal `copy_data` implementation with an immutable input slice only needs to declare `memory_write(output)`. It does not need a read effect merely because it loads bytes from that slice.

## **19. Remaining design questions**

TTH-007 has a proposed architecture, but four details deserve separate formal treatment before declaring it complete.

| ID               | Open question                                                        | Why it matters                                |
| ---------------- | -------------------------------------------------------------------- | --------------------------------------------- |
| `TTH-007-OQ-001` | Exact syntax and type-system representation of effect parameters     | Generic functions and higher-order interfaces |
| `TTH-007-OQ-002` | Exact effect rules for volatile and architecture-specific operations | Hardware correctness                          |
| `TTH-007-OQ-003` | Quantitative resource budgets and bounded-effect analysis            | Real-time and interrupt safety                |
| `TTH-007-OQ-004` | Exact async effect and cancellation state machine                    | Safe asynchronous kernel execution            |

