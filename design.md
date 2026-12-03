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


# **TTH-008: Concurrency and Atomic Memory Model**

Proposed specification

Core architecture

TTH-008 defines how Tether programs execute across multiple threads, CPU cores, interrupt contexts, and asynchronous tasks.

This is one of the most consequential specifications in the language. An incorrect concurrency model can make an otherwise memory-safe language unreliable at its foundation. We need precise rules for data races, atomic operations, memory ordering, synchronization, task execution, and memory reclamation.

The central principle:

**Safe Tether code must not permit data races, invalid synchronization, or unsound cross-thread memory access. Concurrency must be explicit, ownership-aware, and formally modelable.**

Tether should not invent a new memory model merely to be different. It should build on established concurrency semantics, while defining stronger static guarantees where practical.

## **1. Design objectives**

TTH-008 has twelve objectives:

1. Define a precise language-level memory model.
2. Make data-race freedom mandatory in safe code.
3. Define atomic types and operations with exact ordering semantics.
4. Support lock-based and lock-free concurrency.
5. Integrate ownership and permission transfer with synchronization.
6. Support multicore execution and explicit CPU affinity.
7. Define interrupt-safe synchronization.
8. Specify task spawning, joining, cancellation, and migration.
9. Define safe memory reclamation.
10. Support formal verification of concurrent algorithms.
11. Preserve concurrency semantics through LLVM lowering.
12. Avoid imposing runtime costs on code that does not use concurrency.

The model must support ordinary application code, kernel schedulers, interrupt handlers, device drivers, lock-free queues, memory allocators, and multicore synchronization primitives.

## **2. Concurrency model**

Tether should use a **shared-memory concurrency model with ownership-based safety, atomic synchronization, and explicit execution contexts**.

The language distinguishes:

| Concept                | Meaning                                                           |
| ---------------------- | ----------------------------------------------------------------- |
| Thread                 | An independently scheduled execution stream                       |
| Task                   | A schedulable unit of work                                        |
| CPU                    | A hardware execution resource                                     |
| Core                   | A physical or logical processing unit                             |
| Interrupt handler      | An execution context entered through hardware or runtime delivery |
| Async task             | A suspended computation resumed by an executor                    |
| Synchronization object | A resource coordinating access between execution contexts         |

Threads and tasks are not interchangeable.

A task may migrate between threads or CPUs. A thread may execute multiple tasks over time. An interrupt handler may interrupt a thread without being an ordinary task.

The language must model these distinctions instead of pretending every concurrent operation is simply another function call.

### **2.1 Concurrency guarantees**

Tether establishes these mandatory properties for safe code:

- No unsynchronized conflicting non-atomic accesses.
- No use-after-free caused by concurrent access.
- No concurrent mutation without appropriate permissions.
- No access through an invalid or expired borrow.
- No invalid atomic ordering.
- No destruction while another execution context retains a valid access permission.
- No data race introduced by compiler transformations.

These guarantees apply regardless of whether formal verification is enabled.

Formal verification can establish stronger algorithmic properties, but basic data-race freedom is a language guarantee.

## **3. Memory model**

Recommendation: C++20-style ordering concepts, with stronger safe-language restrictions

Tether should define its own language-level memory model, informed by the established C++ memory model and LLVM atomic semantics.

The model must distinguish:

- Program order.
- Sequenced-before.
- Synchronizes-with.
- Happens-before.
- Modification order.
- Read-from relationships.
- Atomic coherence.
- Dependency and dataflow relationships where relevant.

These concepts describe how memory operations from different execution contexts relate.

### **3.1 Data races**

A data race occurs when two potentially concurrent operations access the same memory location, at least one operation modifies it, and the accesses are not properly synchronized.

In safe Tether:

**A data race is forbidden.**

Ordinary shared mutable memory requires an appropriate synchronization mechanism or exclusive ownership.

For example, this is not permitted:

```
static mut COUNTER: u64 = 0;
```

followed by unsynchronized writes from multiple threads.

The compiler must reject the unsafe access pattern unless it is placed behind an appropriate unsafe boundary and the programmer supplies a valid synchronization argument.

An unsafe declaration does not make the race correct. It merely transfers responsibility for the violated safety guarantee.

### **3.2 Happens-before**

Tether should define happens-before as the transitive relationship formed from sequencing and synchronization.

If operation \\(A\\) happens-before operation \\(B\\), the language guarantees the required visibility and ordering relationship between them.

\\[ A \rightarrow\_{\mathrm{hb}} B \\]

The verifier must be able to reason about this relation for synchronization primitives and atomic operations.

### **3.3 Per-location coherence**

For each atomic location, modifications must have a coherent total modification order.

Atomic reads must observe values permitted by that modification order and their synchronization constraints.

The language must not allow an implementation to invent arbitrary values or violate atomic coherence.

### **3.4 Undefined behavior boundary**

A data race in unsafe code may violate the language's concurrency guarantees.

However, Tether should avoid making every concurrency mistake equivalent to unrestricted program-wide undefined behavior.

Where possible, violations should be isolated to the unsafe operation or explicitly invalid execution boundary. The exact behavior must be documented.

Safe code must never rely on racing behavior.

## **4. Atomic types and operations**

Tether should provide explicit atomic types.

The core set:

| Type                           | Purpose                                               |
| ------------------------------ | ----------------------------------------------------- |
| `AtomicBool`                   | Atomic Boolean                                        |
| `AtomicI8` through `AtomicI64` | Atomic signed integers                                |
| `AtomicU8` through `AtomicU64` | Atomic unsigned integers                              |
| `AtomicUsize`                  | Atomic machine-sized unsigned integer                 |
| `AtomicPtr<T>`                 | Atomic pointer operations with provenance constraints |
| `AtomicFlag`                   | Minimal atomic flag                                   |

Support for 128-bit atomics and wider atomic values depends on the target architecture and must be exposed through target capability information.

Atomic types must not be assumed lock-free merely because they are atomic.

### **4.1 Atomic operations**

The fundamental operations are:

- `load`
- `store`
- `swap`
- `compare_exchange`
- `compare_exchange_weak`
- `fetch_add`
- `fetch_sub`
- `fetch_and`
- `fetch_or`
- `fetch_xor`

Additional operations may be provided for particular atomic types.

All atomic operations require explicit memory ordering.

Illustrative syntax:

```
let previous: u64 =
    counter.fetch_add(1, Ordering::Relaxed);
```

There is no default ordering.

An omitted ordering argument is a compilation error.

### **4.2 Memory-ordering modes**

Tether should support the standard five ordering categories:

| Ordering  | Guarantee                                                          |
| --------- | ------------------------------------------------------------------ |
| `Relaxed` | Atomicity and modification-order coherence only                    |
| `Acquire` | Prevents later relevant operations from moving before the acquire  |
| `Release` | Prevents earlier relevant operations from moving after the release |
| `AcqRel`  | Combines acquire and release behavior                              |
| `SeqCst`  | Adds a single total order over sequentially consistent operations  |

These semantics must be specified precisely in the language specification, not left to intuition.

For a compare-exchange operation, success and failure orderings are separate. Failure ordering cannot be `Release` or `AcqRel`.

### **4.3 Ordering validation**

The compiler must reject invalid ordering combinations.

Examples:

- `Acquire` on a store.
- `Release` on a load.
- `AcqRel` on a load or store.
- A compare-exchange failure ordering stronger than permitted by its success ordering.
- Unsupported atomic operations for the target.

No implicit strengthening or weakening of user-specified memory ordering is permitted unless the language defines an explicit transformation that preserves observable semantics.

### **4.4 Atomic initialization**

Atomic objects must be initialized before they become visible to other execution contexts.

Publishing an atomic pointer or reference does not automatically initialize the object it points to.

The publication protocol must establish the required ordering and ownership transfer.

### **4.5 Atomic pointers and provenance**

`AtomicPtr<T>` must preserve TTH-005's pointer provenance rules.

An atomic pointer load does not grant ownership of the pointed-to object.

It also does not guarantee that the object remains alive after the load.

Safe dereferencing requires a separate lifetime and reclamation guarantee.

This is essential for lock-free algorithms.

## **5. Ownership and synchronization**

Tether's ownership model should be the primary mechanism for preventing ordinary data races.

Synchronization operations must be able to transfer or temporarily grant permissions.

### **5.1 Exclusive ownership transfer**

A thread may transfer an owned resource to another execution context.

After a successful transfer, the original owner loses the relevant access permission.

Illustrative syntax:

```
let buffer: Buffer = allocate_buffer()?;

let handle: TaskHandle =
    spawn(move || {
        process(buffer);
    });
```

The move transfers ownership into the spawned task.

The original scope cannot continue accessing the transferred buffer.

### **5.2 Shared immutable access**

Multiple threads may share immutable references when their lifetimes and underlying permissions permit it.

The compiler must establish that no conflicting mutation can occur while those references remain valid.

### **5.3 Shared mutable access**

Shared mutable access requires explicit synchronization.

Tether should provide synchronized wrappers such as:

- `Mutex<T>`
- `RwLock<T>`
- `SpinLock<T>`
- `Atomic<T>`
- `OnceCell<T>`
- `OnceLock<T>`

These are library abstractions with compiler-understood synchronization semantics where necessary.

The compiler must not assume that an arbitrary user-defined lock implementation establishes synchronization merely because it has methods named `lock` and `unlock`.

### **5.4 Lock guards**

Lock acquisition should produce an ownership-bearing guard.

```
let guard: MutexGuard<'_, State> = state.lock();

guard.update();
```

The guard owns the right to access the protected state.

When the guard is destroyed, the lock is released according to its defined semantics.

The destructor must be non-suspending and must obey the relevant execution-context restrictions.

### **5.5 Lock ordering**

Tether should support optional lock-order contracts to detect or prove deadlock risks.

For example, a project may declare a global ordering:

\\[ L_1 < L_2 < L_3 \\]

Code acquiring multiple locks must follow that order.

The basic language does not promise deadlock freedom automatically. Formal verification and static analysis can establish stronger guarantees.

## **6. Synchronization primitives**

Tether's standard library should provide the following primitive families.

[Mutexes and Locks in C++. Multithreading offers immense power to… | by Amresh Kumar | Medium](https://images.openai.com/static-rsc-4/1LRd0tKPaQ_csiBIKzn9rY6v_kn8gPXz9xZV7HPIRb0uPQ0Ih3W3mx-R3bh_UeXyC_b9EMFKkCy4IndSVqhC-9jvPUWyXHQDX97-j70jnfHn9OasGfP_n9CYwZ2-GID3wyGayAItfTz-8gFETBuxZJcovasfeTuPAf5x_o8aHew?purpose=inline)

**Mutexes**

Exclusive access to protected state. Support blocking and nonblocking variants.

[Lock-Based Protocol in DBMS | Scaler Topics](https://images.openai.com/static-rsc-4/ODg2KsyLBR_I8ynKlEVG3WD2yFkwF2i4qeltLNXKZfepVccUNlgVUAKZMgRVKvZ9Rj6WrDEAyXUQpRmtUuYk0qtayIQzkQAN000Y3OxaoxeFPIdrlhnh1ABanv3rcqJ8VEK1nF9Ea5GfWvmD6RcWyC_pRbO-JQOk-Jcd9pl5Fv0?purpose=inline)

**Reader-writer locks**

Multiple concurrent readers or one exclusive writer.

[Kernel Locking —Deep Dive into Spinlocks — Part 1 | by Paulo Almeida | Medium](https://images.openai.com/static-rsc-4/RclaF671zWrr5kua4Mj-6IwMNd3sPblEItZWYSr0FsK4CQTT14hLp-IWYcrqWC1ibaEtDjmOZy8shSolG7Dz0Rdli931UWJmuW_6fotjeYo-jknynt8T_Ng3bBRqMXKY5zaw-JDyd-aAMdQKKZygg3RQ_fBnWffuudySCKBqe50?purpose=inline)

**Spinlocks**

Busy-wait synchronization for short critical sections and suitable execution contexts.

[Counting Semaphore](https://images.openai.com/static-rsc-4/68aEh0tKUqqX6rmuBnhtwPwO2Fs4f9tcCvtiW9o0JpA8SEJvtZRW1zG0VQUo0L2pkMnorPr80iwP9MbMYqdke3Z96YP5azpqGze8Y4lMEZQUqaPPmn1Xo_Rzwqjas5fpz_KugzVqgwbwFhidK3vK-OjAIZhAEgtM83JS4DcKl6Q?purpose=inline)

**Semaphores**

Counting-based resource availability and signaling.

[I created a comprehensive resource to master Concurrency Interviews](https://images.openai.com/static-rsc-4/BJGjtwCLKVrNfCqaJstBVvf9UGOhaGhB1VkfF4_-hU3Af-ed89ThweiUxQlnELYFRd3ezicTmnRT3j9whJFcvsA0kKzZnxQknop7mGYyXfxz2SWm6X4Ey8tP61u3uS506uio40oU2wCgxuUcgB93cIsZcp1yVcqo8RmHZfTauMk?purpose=inline)

**Barriers**

Coordinate progress across participating execution contexts.

[2015-06 Doug Lea: The Design and Engineering of Concurrency Libraries (91p) - Speaker Deck](https://images.openai.com/static-rsc-4/9MukizaVIdUKwDgD7R-iMQd8TB8IMvFnV3btoR28jYQ_jaacm2_H6lVSX6GuePYZLFfkOZR0tz7oNsx2WMDHw0FFhUVW5V1GRfFn8UmE92kveKzdGfMVu9iiUaIWiDTopyez_Is7NFDxkaz2IaJQZ-ffzgMalojSK4xrZTN8pgA?purpose=inline)

**Lock-free structures**

Queues, stacks, counters, and other nonblocking data structures.

### **6.1 Mutex semantics**

A mutex must establish:

- Exclusive ownership of its protected resource.
- Release synchronization when unlocking.
- Acquire synchronization when successfully locking.
- Defined behavior for recursive acquisition.
- Defined behavior for destruction while locked.
- Defined poisoning or failure semantics, if supported.

I recommend that ordinary mutexes be non-recursive by default.

Recursive mutexes should be a separate explicitly named type.

### **6.2 Reader-writer locks**

Reader-writer locks need a documented fairness policy.

Possible policies include:

- Reader preference.
- Writer preference.
- FIFO fairness.
- Unspecified scheduling fairness.

The language should not promise fairness unless the implementation can actually guarantee it.

### **6.3 Spinlocks**

Spinlocks must be restricted by execution context and critical-section requirements.

A spinlock holder must not:

- Block.
- Suspend.
- Perform an operation that can yield.
- Enter a potentially deadlocking lock dependency.
- Hold the lock across an unbounded operation.

For interrupt safety, the API must distinguish ordinary spinlocks from interrupt-safe variants that mask or otherwise coordinate with local interrupts.

### **6.4 Condition variables and futex-like primitives**

Tether should support condition variables and lower-level wait/wake mechanisms.

A condition-variable wait must atomically release the associated lock and enter the wait protocol, then reacquire the lock before returning.

Spurious wakeups must be permitted unless a primitive explicitly promises otherwise.

The condition itself must always be checked in a loop.

## **7. Task and thread execution**

Tether should distinguish the language-level task model from the operating system's scheduler implementation.

The language provides abstractions for spawning, joining, synchronization, and ownership transfer.

The runtime or operating system determines how tasks map to execution resources.

### **7.1 Task creation**

Task creation must specify:

- Ownership transfer.
- Callable effect set.
- Execution-context compatibility.
- Stack or execution-resource requirements.
- Cancellation policy.
- Scheduling policy where relevant.

Task creation may allocate, so its effect must be declared.

### **7.2 Task joining**

Joining a task establishes that its execution has completed before the join operation returns successfully.

The join operation must also define how the task's result and failure state are transferred to the joining context.

### **7.3 Thread affinity**

Tether should support explicit CPU-affinity constraints.

A task may declare that it:

- Can run on any eligible CPU.
- Must remain on one CPU after starting.
- Must execute on a specified CPU set.
- Requires a specific hardware capability.

Affinity is a scheduling constraint, not an ownership permission.

### **7.4 Thread safety traits**

Tether should provide compiler-understood properties analogous to Rust's `Send` and `Sync`.

Proposed names:

- `Send`: a value may be transferred to another execution context.
- `Sync`: shared references may be used concurrently under the type's guarantees.

These are semantic properties, not merely marker traits.

Unsafe implementations must be permitted only through an explicit unsafe boundary and must be subject to verification where possible.

### **7.5 Cancellation**

Task cancellation must be cooperative unless a specific execution model provides stronger safe cancellation guarantees.

The runtime must not arbitrarily terminate a task while it holds locks, owns resources, or is midway through an invariant-breaking operation.

Cancellation points must respect TTH-006 invariants and TTH-009 destruction semantics.

## **8. Interrupt concurrency**

Interrupt handlers are concurrent execution contexts even when they execute on the same CPU as the interrupted code.

They require dedicated synchronization rules.

### **8.1 Interrupt-safe operations**

Interrupt handlers may use only operations valid in interrupt context.

In particular:

- No blocking locks.
- No ordinary heap allocation by default.
- No async suspension.
- No scheduler yield.
- No unbounded waiting.
- No non-reentrant service calls.

### **8.2 Interrupt masking**

Tether should provide explicit interrupt masking primitives.

Masking local interrupts can prevent certain same-CPU reentrancy problems, but it does not synchronize with other CPUs.

The compiler must never treat local interrupt masking as a global memory barrier or global lock.

### **8.3 NMI**

Non-maskable interrupts require an even stricter subset of synchronization operations.

An NMI handler must not acquire a lock that could already be held by the interrupted context.

NMI-safe algorithms must use carefully constrained atomic operations or dedicated per-CPU structures.

### **8.4 Per-CPU state**

Tether should support per-CPU storage as a first-class execution resource.

Access rules must distinguish:

- CPU-local ownership.
- Migration-disabled access.
- Interrupt-reentrant access.
- NMI-reentrant access.

A per-CPU variable is not automatically safe merely because it belongs to one CPU. Interrupt nesting and task migration can still create concurrent or reentrant access.

## **9. Lock-free and wait-free algorithms**

Tether must support lock-free programming without pretending that every atomic algorithm is automatically correct.

The standard library should provide atomic primitives, while the formal verification system handles stronger algorithmic proofs.

### **9.1 Progress guarantees**

Define the following:

| Guarantee        | Meaning                                                               |
| ---------------- | --------------------------------------------------------------------- |
| Obstruction-free | An operation completes if it eventually executes without interference |
| Lock-free        | System-wide progress occurs; some operation completes                 |
| Wait-free        | Every operation completes in a bounded number of its own steps        |
| Blocking         | Progress may depend on another execution context releasing a resource |

These are distinct properties.

A function using atomics is not automatically lock-free.

### **9.2 Progress contracts**

Tether should support explicit progress declarations in the future.

Illustrative syntax:

```
#[progress(lock_free)]
pub fn enqueue(value: T) {
    // ...
}
```

The verifier must establish the property under the specified scheduler and memory-model assumptions.

A wait-free claim requires a meaningful bound or ranking argument, not simply a loop that appears short.

### **9.3 Compare-and-exchange loops**

CAS loops must use explicit memory ordering.

The compiler must not silently strengthen a weak compare-exchange operation into one with different progress or ordering behavior.

### **9.4 ABA problem**

Atomic pointer algorithms must account for the ABA problem.

Tether should support:

- Tagged pointers.
- Generation counters.
- Hazard pointers.
- Epoch-based reclamation.
- Read-copy-update-style reclamation.

The exact safety rules for each belong to the memory reclamation model below.

## **10. Memory reclamation**

Memory reclamation is one of the most difficult parts of concurrent systems programming.

Deallocating an object while another CPU may still hold a pointer to it is invalid, even if the pointer was obtained through an atomic load.

Tether must make reclamation protocols explicit.

### **10.1 Reclamation strategies**

The standard library should provide or eventually support:

| Strategy                    | Characteristics                                                 |
| --------------------------- | --------------------------------------------------------------- |
| Reference counting          | Simple ownership accounting, possible cycles and contention     |
| Hazard pointers             | Explicitly publishes protected references                       |
| Epoch-based reclamation     | Defers reclamation until old readers exit                       |
| RCU                         | Read-optimized access with deferred reclamation                 |
| Quiescent-state reclamation | Reclaims after all relevant participants reach quiescent states |

Each strategy needs a formally defined protocol.

### **10.2 Reclamation invariant**

For any object \\(x\\):

\\[ \operatorname{reclaimable}(x) \Rightarrow \operatorname{no\\\_valid\\\_access}(x) \\]

This includes CPU references, active borrows, published hazard pointers, device ownership, and any other supported access mechanism.

### **10.3 Reclamation and destruction**

Object destruction and storage reclamation are separate events.

Destruction ends the object's logical lifetime.

Reclamation releases its storage for reuse.

The language must prevent either operation from occurring while another valid access permission remains.

### **10.4 Reclamation failure**

If a reclamation protocol cannot establish safety, the implementation must defer reclamation rather than reclaim prematurely.

Memory leaks are preferable to use-after-free. This is one of the rare cases where being wasteful is the correct behavior.

## **11. Formal verification of concurrent code**

TTH-006 provides separation logic and rely-guarantee reasoning. TTH-008 defines the concurrency semantics those proofs must use.

The verifier should support:

- Happens-before reasoning.
- Atomic modification-order reasoning.
- Acquire/release synchronization.
- Linearizability.
- Invariant preservation.
- Ownership transfer.
- Lock-order analysis.
- Deadlock and progress proofs.
- Memory reclamation proofs.

### **11.1 Linearizability**

A concurrent operation is linearizable if it appears to take effect at one instant between invocation and completion, consistent with the sequential specification.

This is a useful correctness criterion for:

- Concurrent queues.
- Concurrent stacks.
- Atomic maps.
- Synchronization primitives.
- Memory allocators.

### **11.2 Model checking**

Tether should support bounded concurrency model checking as a verification technique.

The model checker explores possible interleavings and checks whether specified invariants can be violated.

It must clearly distinguish:

- Exhaustive exploration within a finite bound.
- Partial exploration.
- Symbolic proofs over unbounded executions.

A bounded model-checking success must never be labeled an unbounded correctness proof.

### **11.3 Adversarial scheduling**

Concurrency tests must include:

- Preemption at every permitted scheduling boundary.
- Interrupt arrival at every permitted interrupt point.
- Concurrent atomic modification.
- Task cancellation.
- CPU migration.
- Memory reclamation races.
- Repeated initialization and destruction.
- Weak-memory execution scenarios.

## **12. CPU and architecture integration**

Tether must define portable concurrency semantics independently of any particular CPU architecture.

The backend maps those semantics to the target architecture.

Architectures may have different memory-ordering behavior.

For example, x86-64 generally provides stronger ordering than ARM64 in several respects, but Tether must not rely on that accidentally.

The compiler must emit whatever instructions and barriers are necessary to preserve the language-level memory model.

### **12.1 Atomic capabilities**

The target description must expose:

- Supported atomic widths.
- Lock-free atomic widths.
- Required alignment.
- Atomic operation support.
- Native compare-exchange support.
- Relevant cache-coherence assumptions.
- Architecture-specific barrier requirements.

### **12.2 Lock-free guarantees**

Tether should distinguish:

- Atomicity guaranteed by the language.
- Lock-free implementation guaranteed by the target.
- Wait-free algorithmic behavior proven by the program.

These are three different guarantees.

An atomic operation may use a hidden runtime lock on a target lacking native support. If the caller requires lock-free behavior, that target must be rejected or an explicitly permitted alternative selected.

### **12.3 LLVM lowering**

Tether lowers atomic operations into LLVM atomic instructions and synchronization primitives.

LLVM performs optimization and machine-code generation.

Tether must validate that its memory-model semantics are correctly represented by the LLVM IR semantics of the pinned LLVM release.

It must not assume LLVM's memory model is identical to Tether's merely because both expose acquire and release orderings.

## **13. Memory ordering and weak-memory semantics**

Tether must define its concurrency semantics independently of the hardware's native memory model.

A program must behave according to Tether's abstract memory model, whether compiled for x86-64, ARM64, RISC-V, or another supported architecture.

The compiler is responsible for inserting the necessary instructions and barriers.

### **13.1 Ordering relationships**

The following relationships form the foundation:

| Relationship        | Meaning                                                                          |
| ------------------- | -------------------------------------------------------------------------------- |
| Sequenced-before    | One operation precedes another in the same execution thread                      |
| Synchronizes-with   | A synchronization operation establishes communication between execution contexts |
| Happens-before      | Transitive ordering derived from sequencing and synchronization                  |
| Modification order  | Total modification order for an individual atomic object                         |
| Read-from           | Identifies the modification observed by an atomic read                           |
| Dependency ordering | Ordering arising from defined dependency relationships, where supported          |

Tether should not initially expose a separate `Consume` memory ordering. Its semantics have historically been difficult to implement consistently, and acquire ordering is a more practical default for dependency-based synchronization.

### **13.2 Release-acquire synchronization**

Consider a producer publishing initialized data:

```
struct Message {
    value: u64,
}

static MESSAGE: AtomicPtr<Message>;
static READY: AtomicBool;

pub fn publish(message: Owned<Message>) {
    let pointer: *mut Message = message.into_raw();

    MESSAGE.store(pointer, Ordering::Relaxed);
    READY.store(true, Ordering::Release);
}

pub fn receive() -> Option<MessageRef> {
    if READY.load(Ordering::Acquire) {
        let pointer: *mut Message = MESSAGE.load(Ordering::Relaxed);
        return Some(unsafe { MessageRef::from_published(pointer) });
    }

    return None;
}
```

This is an illustrative ordering example, not a complete safe ownership-transfer implementation. The pointer's lifetime, ownership transfer, and reclamation protocol still need to be established.

The release operation publishes preceding operations to an acquire operation that reads from the release or an appropriate release sequence.

The key property is:

\\[ W\_{\mathrm{data}} \rightarrow\_{\mathrm{sb}} W\_{\mathrm{release}} \rightarrow\_{\mathrm{sw}} R\_{\mathrm{acquire}} \rightarrow\_{\mathrm{sb}} R\_{\mathrm{data}} \\]

Therefore, the consumer can observe the initialization that was published through the synchronization relationship.

An atomic flag alone does not establish safe pointer lifetime.

### **13.3 Sequential consistency**

Sequentially consistent operations participate in one total order consistent with their required program-order relationships.

Tether must define exactly which atomic operations participate in this order.

`SeqCst` must not be treated as a universal hardware barrier for unrelated device operations. MMIO ordering and device synchronization remain separate concerns.

### **13.4 Fences**

Tether should provide explicit atomic fences:

```
atomic_fence(Ordering::Acquire);
atomic_fence(Ordering::Release);
atomic_fence(Ordering::SeqCst);
```

A fence does not independently make an ordinary data race safe.

Its effect depends on the surrounding atomic operations and the formal synchronization rules.

The compiler must reject fence usage that is invalid under the specified memory model.

### **13.5 Weak-memory execution**

The memory model must permit hardware behaviors that are valid under the selected ordering, even when those behaviors would be impossible under a stronger architecture.

For example, two threads performing relaxed atomic operations must not assume a globally consistent observation order across unrelated atomic variables.

The formal model must account for allowed read-from and modification-order relationships rather than assuming sequential execution across all CPUs.

## **14. Interrupts, devices, and memory ordering**

CPU-to-CPU synchronization is not identical to CPU-to-device synchronization.

Tether must distinguish ordinary atomic ordering from device-visible ordering.

### **14.1 Volatile operations**

Volatile accesses are intended to represent externally observable memory operations, particularly MMIO.

They must not be treated as ordinary atomic operations.

A volatile read or write:

- Must perform the required observable access.
- Must not be silently removed as an unused ordinary load or store.
- Must not be duplicated or merged in ways that violate its semantics.
- Does not establish inter-thread synchronization.
- Does not provide atomicity.
- Does not guarantee ordering of unrelated memory operations.

The `volatile` concept belongs to TTH-005's MMIO model. TTH-008 defines how it interacts with concurrency.

### **14.2 Device memory barriers**

Device operations may require architecture-specific barriers.

For example, publishing a DMA descriptor may require:

1. Writing descriptor contents.
2. Performing the appropriate cache maintenance.
3. Issuing the required device-visible ordering operation.
4. Updating a device doorbell register.

The compiler must preserve this sequence according to the device and architecture contract.

An ordinary release store is not automatically a substitute for every device barrier.

### **14.3 Interrupt synchronization**

Interrupt masking is a local execution-control mechanism.

It may prevent a particular interrupt handler from running on the current CPU, but it does not prevent another CPU from accessing shared memory.

Therefore:

\\[ \text{Local interrupt masking} \not\Rightarrow \text{Global mutual exclusion} \\]

A synchronization primitive used between a task and an interrupt handler must account for both local reentrancy and cross-CPU concurrency.

### **14.4 DMA synchronization**

DMA ownership transfers must integrate with the memory reclamation and permission models.

While a device owns a DMA buffer:

- CPU writes must be prohibited unless the protocol explicitly permits them.
- CPU reads must obey the DMA coherence protocol.
- Device completion must be established before ownership is returned.
- Cancellation must not imply device completion.
- Reclamation must wait until the device can no longer access the buffer.

This is a hardware ownership protocol, not merely an atomic flag.

## **15. Task scheduling and execution semantics**

Tether defines the safety and observable semantics of concurrent tasks. It does not dictate one universal scheduler.

The runtime or operating system may implement different scheduling policies.

### **15.1 Scheduling independence**

A program must not assume a particular scheduling order unless that order is established by explicit synchronization or a declared scheduling guarantee.

For example, spawning two tasks does not imply that the first task executes before the second.

### **15.2 Task lifecycle**

A task follows a defined lifecycle:

**Created**

**Runnable**

**Running**

**Suspended**

**Runnable**

**Completed**

Cancellation and failure are additional transitions with explicitly defined cleanup behavior.

The task state machine must define which transitions are permitted and which resources remain owned during each state.

### **15.3 Migration**

A task may migrate between CPUs only when its execution state and owned resources permit migration.

Migration must not invalidate:

- References.
- Pinning guarantees.
- CPU-local pointers.
- Per-CPU resource access.
- Architecture-specific execution state.
- Synchronization ownership.

A task holding a CPU-local resource must either be prevented from migrating or release that resource before migration.

### **15.4 CPU affinity**

Affinity constraints must be enforceable by the scheduler interface.

Tether distinguishes:

- Preferred CPU.
- Required CPU set.
- Fixed CPU.
- Migration prohibition.
- Required processor features.

A preferred CPU is a scheduling hint, not a correctness guarantee.

A required CPU set is a correctness constraint and must be enforced.

### **15.5 Priority and real-time behavior**

TTH-008 does not establish a universal scheduling policy.

Priority, deadline scheduling, fairness, and real-time guarantees belong to the execution and scheduling model, with their detailed treatment in the relevant concurrency and runtime specifications.

A task's priority must not silently grant additional memory permissions or synchronization authority.

## **16. Per-CPU and cache-coherence model**

Operating systems frequently maintain data local to individual CPUs.

Tether should provide a per-CPU storage abstraction with explicit access restrictions.

Illustrative syntax:

```
#[per_cpu]
static mut CPU_LOCAL_COUNTER: u64 = 0;
```

This is illustrative. Safe access must occur through a compiler-recognized per-CPU API or capability.

### **16.1 Per-CPU access**

A per-CPU value may be accessed safely when the compiler can establish:

- The current CPU identity is stable during the access.
- Migration cannot invalidate the reference.
- Interrupt reentrancy is handled.
- Nested execution contexts cannot conflict.
- Cross-CPU access uses a separately synchronized mechanism.

A per-CPU declaration does not automatically establish exclusive access.

### **16.2 Cache coherence**

Tether may rely on the target architecture's documented cache-coherence guarantees for ordinary coherent memory.

However, it must not assume that all memory domains are coherent.

The model must distinguish:

- Cache-coherent normal memory.
- Non-coherent DMA memory.
- Device memory.
- Persistent memory.
- Explicitly uncached mappings.

Cache maintenance is an explicit operation with TTH-007 effects.

### **16.3 False sharing**

False sharing is a performance problem rather than a memory-safety violation.

Tether should provide alignment and layout controls that allow developers to isolate frequently modified state.

For example:

```
#[repr(align(64))]
struct PerCpuCounter {
    value: AtomicU64,
}
```

The alignment is an explicit layout request. It does not guarantee that every target has a 64-byte cache line.

The target configuration must expose relevant cache-line information.

### **16.4 Cache-line ownership**

The compiler may expose cache-line alignment and isolation information for optimization and performance diagnostics.

It must not assume that cache-line isolation itself establishes synchronization or data-race freedom.

## **17. Memory reclamation protocols**

Tether needs formal rules for each supported reclamation strategy.

The initial language should support the ownership primitives necessary to implement these algorithms, while providing verified standard-library implementations as they mature.

### **17.1 Reference counting**

Reference counting tracks the number of outstanding strong ownership references.

Reclamation occurs only when the count reaches zero and the protocol guarantees that no new strong reference can be created.

Tether must address:

- Atomic count updates.
- Overflow.
- Cyclic references.
- Weak references.
- Concurrent destruction.
- Memory ordering of final release and acquisition.

Reference counting is not automatically safe merely because the counter is atomic.

### **17.2 Hazard pointers**

A hazard pointer publishes that an execution context may access a particular object.

A remover must not reclaim the object until it establishes that no relevant hazard pointer protects it.

The protocol must define publication ordering, scanning, pointer validation, and reclamation.

### **17.3 Epoch-based reclamation**

Epoch-based reclamation defers reclamation until all relevant participants have passed through a safe quiescent state.

Tether must define:

- Participant registration.
- Epoch advancement.
- Quiescent-state reporting.
- Participant exit.
- Stalled participants.
- Resource retention bounds.

A stalled participant may delay reclamation indefinitely. That is a progress and resource-consumption concern, not permission to reclaim unsafely.

### **17.4 Read-copy-update**

RCU-style structures permit readers to access published immutable versions while writers publish replacements.

The old version is reclaimed only after all relevant readers have passed through the required quiescent-state boundary.

Tether should support RCU as a library and verification abstraction rather than make it a special primitive of the core language.

### **17.5 Reclamation guarantees**

The compiler must distinguish:

- Memory safety.
- Reclamation completion.
- Bounded reclamation latency.
- Bounded retained memory.

An algorithm can be memory-safe while retaining unreclaimed memory for an unbounded period.

Those properties require separate proofs and resource contracts.

## **18. Formal verification requirements**

TTH-008 must integrate directly with the logic established in TTH-006.

The verifier should reason about concurrent executions using a formal event model.

A concurrent execution can be represented as:

\\[ C=(E,\ \operatorname{po},\ \operatorname{rf},\ \operatorname{mo},\ \operatorname{sw},\ \operatorname{hb}) \\]

Where:

- \\(E\\) is the set of memory and synchronization events.
- \\(\operatorname{po}\\) is program order.
- \\(\operatorname{rf}\\) is read-from.
- \\(\operatorname{mo}\\) is modification order.
- \\(\operatorname{sw}\\) is synchronizes-with.
- \\(\operatorname{hb}\\) is happens-before.

The verifier must determine whether an execution is permitted under Tether's memory model.

### **18.1 Required proof properties**

| Property                    | Requirement                                        |
| --------------------------- | -------------------------------------------------- |
| Data-race freedom           | Mandatory for safe programs                        |
| Atomic coherence            | Mandatory                                          |
| Ownership transfer          | Must be established                                |
| Synchronization validity    | Must be established                                |
| Lock invariant preservation | Must be established for verified lock abstractions |
| Linearizability             | Optional explicit proof obligation                 |
| Deadlock freedom            | Optional explicit proof obligation                 |
| Lock-freedom                | Optional explicit proof obligation                 |
| Wait-freedom                | Optional explicit proof obligation                 |
| Reclamation safety          | Mandatory for safe reclamation abstractions        |
| Bounded resource retention  | Optional explicit proof obligation                 |
| Scheduler fairness          | Requires explicit scheduling assumptions           |

### **18.2 Model checking**

Tether should support bounded model checking of concurrent executions.

The checker should explore permitted interleavings and weak-memory outcomes.

It must report:

- The explored execution bounds.
- The number of execution states examined.
- Any fairness assumptions.
- Any scheduler restrictions.
- Whether the search was exhaustive within those bounds.
- Any unresolved state-space regions.

A successful bounded check must not be presented as a proof of correctness for all possible executions.

### **18.3 Solver integration**

The solver stack selected in TTH-006 remains appropriate:

- cvc5 for suitable automatic proof obligations.
- Z3 as an independent secondary solver.
- Lean 4 for higher-order and inductive proofs.
- Independently checked proof certificates.

However, concurrent memory-model reasoning needs dedicated operational semantics and potentially specialized model-checking algorithms. SMT solving alone is not a substitute for exploring concurrent execution behaviors.

### **18.4 Verification assumptions**

Concurrent proofs must explicitly state their environmental assumptions.

Examples include:

- Number of participating CPUs.
- Maximum number of concurrent tasks.
- Scheduler fairness assumptions.
- Interrupt delivery assumptions.
- Atomic width support.
- Device completion guarantees.
- Memory-coherence properties.

A proof that assumes fair scheduling cannot establish progress under an unfair scheduler.

## **19. Required conformance tests**

The test suite must include both language-level compile tests and runtime concurrency stress tests.

| Test group     | Required coverage                         |
| -------------- | ----------------------------------------- |
| `TTH-CONC-001` | Safe shared-memory data-race rejection    |
| `TTH-CONC-002` | Exclusive ownership transfer              |
| `TTH-CONC-003` | Shared immutable access                   |
| `TTH-CONC-004` | Atomic initialization and publication     |
| `TTH-CONC-005` | Atomic load/store ordering validation     |
| `TTH-CONC-006` | Compare-exchange success/failure ordering |
| `TTH-CONC-007` | Release-acquire synchronization           |
| `TTH-CONC-008` | Sequential consistency                    |
| `TTH-CONC-009` | Atomic modification-order coherence       |
| `TTH-CONC-010` | Fence semantics                           |
| `TTH-CONC-011` | Invalid atomic width and alignment        |
| `TTH-CONC-012` | Atomic pointer provenance                 |
| `TTH-CONC-013` | Lock guard ownership                      |
| `TTH-CONC-014` | Mutex exclusion                           |
| `TTH-CONC-015` | Reader-writer lock behavior               |
| `TTH-CONC-016` | Spinlock context restrictions             |
| `TTH-CONC-017` | Condition-variable lost-wakeup resistance |
| `TTH-CONC-018` | Barrier participation                     |
| `TTH-CONC-019` | Task ownership transfer                   |
| `TTH-CONC-020` | Task joining and result visibility        |
| `TTH-CONC-021` | Task migration restrictions               |
| `TTH-CONC-022` | Interrupt/task synchronization            |
| `TTH-CONC-023` | NMI-safe operation restrictions           |
| `TTH-CONC-024` | Per-CPU reentrancy                        |
| `TTH-CONC-025` | Hazard-pointer reclamation                |
| `TTH-CONC-026` | Epoch-based reclamation                   |
| `TTH-CONC-027` | RCU reader/writer behavior                |
| `TTH-CONC-028` | Reference-count overflow and destruction  |
| `TTH-CONC-029` | ABA-resistant algorithm behavior          |
| `TTH-CONC-030` | Lock-free progress claims                 |
| `TTH-CONC-031` | Wait-free bound verification              |
| `TTH-CONC-032` | Linearizability checking                  |
| `TTH-CONC-033` | Cancellation during synchronization       |
| `TTH-CONC-034` | DMA ownership and completion              |
| `TTH-CONC-035` | Device barrier preservation               |
| `TTH-CONC-036` | LLVM atomic lowering                      |
| `TTH-CONC-037` | Cross-architecture weak-memory behavior   |
| `TTH-CONC-038` | Optimization-level semantic preservation  |
| `TTH-CONC-039` | Concurrent object destruction             |
| `TTH-CONC-040` | Reclamation under stalled participants    |

Testing must include architectures with meaningfully different memory-ordering behavior. Testing only on x86-64 would leave major parts of the model insufficiently exercised.

## **20. Formal invariants**

**TTH-008-INV-001: Data-Race Freedom**

Safe Tether programs must not perform conflicting unsynchronized non-atomic accesses.

**TTH-008-INV-002: Atomic Coherence**

Atomic operations must obey the defined per-object modification-order and read-from constraints.

**TTH-008-INV-003: Ownership Preservation**

Concurrent access must respect the ownership and permission rules established by TTH-004 and TTH-005.

**TTH-008-INV-004: Synchronization Soundness**

Every synchronization operation must establish only the ordering and visibility guarantees explicitly defined for it.

**TTH-008-INV-005: No Implicit Ordering**

Ordinary operations must not accidentally acquire stronger synchronization semantics than the language specifies.

**TTH-008-INV-006: Reclamation Safety**

Storage must not be reclaimed while any valid CPU, task, interrupt, or device access can remain active.

**TTH-008-INV-007: Context Compatibility**

Synchronization operations must be valid in their execution contexts.

**TTH-008-INV-008: Task Ownership**

Task creation, migration, completion, and cancellation must preserve ownership and lifetime guarantees.

**TTH-008-INV-009: Interrupt Safety**

Interrupt masking must not be treated as global synchronization.

**TTH-008-INV-010: Device Synchronization Separation**

CPU atomic ordering must not be confused with device-memory ordering or DMA ownership transfer.

**TTH-008-INV-011: Progress Claim Accuracy**

Lock-free and wait-free claims must be supported by their respective formal definitions and evidence.

**TTH-008-INV-012: Backend Preservation**

LLVM lowering and optimization must preserve Tether's observable concurrency semantics.

**TTH-008-INV-013: Architecture Independence**

A valid Tether program must retain its defined memory behavior on every supported target architecture.

**TTH-008-INV-014: No Hidden Synchronization**

Compiler-generated synchronization must be explicitly accounted for by the language semantics and effect system.

## **21. Open design questions**

These are the remaining architectural decisions that should be settled before TTH-008 is finalized.

| ID               | Question                                                                                                  | Why it matters                                                |
| ---------------- | --------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------- |
| `TTH-008-OQ-001` | Should the memory model use a C++20-style axiomatic model, a Rust-style model, or a custom formal model?  | Determines the exact rules for weak-memory executions         |
| `TTH-008-OQ-002` | Should `SeqCst` be the strongest ordering, or should stronger architecture-specific orderings be exposed? | Controls portability and hardware-specific optimization       |
| `TTH-008-OQ-003` | Which atomic widths must every supported target implement natively?                                       | Determines portability and lock-free guarantees               |
| `TTH-008-OQ-004` | Should safe code support atomic pointers directly, or only through ownership-aware abstractions?          | Affects lock-free data structures and provenance              |
| `TTH-008-OQ-005` | What is the exact synchronization contract for mutexes, spinlocks, and reader-writer locks?               | Determines sound ownership transfer                           |
| `TTH-008-OQ-006` | Which reclamation strategies are part of the initial standard library?                                    | Determines how lock-free structures can be implemented safely |
| `TTH-008-OQ-007` | What guarantees must task spawning, joining, and cancellation provide?                                    | Defines task lifecycle and resource ownership                 |
| `TTH-008-OQ-008` | How should CPU affinity and migration restrictions interact with per-CPU resources?                       | Essential for kernel correctness                              |
| `TTH-008-OQ-009` | Which synchronization operations are legal in interrupt and NMI contexts?                                 | Determines interrupt safety                                   |
| `TTH-008-OQ-010` | What formal concurrency model checker should Tether use?                                                  | Determines how concurrency properties are validated           |
| `TTH-008-OQ-011` | Should fairness and progress guarantees be part of the core language or a separate verification profile?  | Prevents misleading liveness claims                           |
| `TTH-008-OQ-012` | How should atomic operations interact with MMIO, DMA, and non-coherent memory?                            | Prevents CPU/device ordering errors                           |


# **TTH-009: Error Handling and Failure Semantics**



Proposed specification

Language semantics



**Specification ID:** `TTH-009`\
**Title:** Error Handling and Failure Semantics\
**Status:** Proposed\
**Dependencies:** TTH-001, TTH-003, TTH-004, TTH-005, TTH-006, TTH-007, TTH-008\
**Primary concern:** Define how Tether represents, propagates, handles, recovers from, and terminates on failure.

## **1. Design objectives**

Tether's error model must provide predictable failure behavior without hiding control flow, resource management, or execution costs.

The language MUST:

1. Make recoverable failure explicit in function signatures.
2. Distinguish recoverable errors from unrecoverable failures.
3. Guarantee deterministic cleanup when control flow exits through an error.
4. Prevent exceptions from silently crossing ABI boundaries.
5. Preserve ownership and memory safety during failure propagation.
6. Support allocation-free error handling.
7. Support bounded and predictable failure handling in interrupt and real-time contexts.
8. Make panic, abort, and termination semantics explicit.
9. Integrate failure effects with TTH-007.
10. Permit formal verification of error paths and recovery guarantees.

The language MUST NOT require exceptions, hidden heap allocation, implicit error conversion, or implicit process termination.

**Core principle:** Failure is an ordinary part of program semantics. It must not be treated as an exceptional situation that bypasses the language's safety model.

## **2. Failure taxonomy**

Tether defines five primary failure categories.

| Category           | Meaning                                                           | Required handling                                                        |
| ------------------ | ----------------------------------------------------------------- | ------------------------------------------------------------------------ |
| Recoverable error  | An operation failed, but execution may continue                   | Explicit propagation or handling                                         |
| Contract violation | A declared precondition, postcondition, or invariant was violated | Verification failure or runtime contract policy                          |
| Panic              | Execution reached an invalid or unrecoverable program state       | Explicit panic policy                                                    |
| Abort              | Immediate termination without ordinary cleanup guarantees         | Explicitly permitted operation                                           |
| External failure   | Failure originating outside the current program's control         | Converted into an explicit error or handled by a defined platform policy |

These categories MUST NOT be conflated.

For example, an allocation failure is not automatically a panic. It is normally a recoverable error unless the operation is explicitly declared infallible under a verified resource guarantee.

A failed assertion is not automatically a recoverable error. It may indicate a violated invariant and therefore trigger a panic or contract-failure policy.

## **3. Recoverable errors**

### **3.1 Result type**

Tether uses an explicit `Result<T, E>` type.

```
enum Result<T, E> {
    Ok(T),
    Err(E),
}
```

A function that may fail recoverably MUST declare that possibility in its return type.

```
fn open_file(path: &Path) -> Result<File, FileError>;
```

A function returning `T` MUST NOT silently produce an `E` through an implicit exception mechanism.

The compiler MUST verify that every `Result` value is either:

- explicitly inspected,
- explicitly propagated,
- explicitly transformed,
- or deliberately discarded through an approved operation.

Ignoring a `Result` MUST produce a compile-time diagnostic. The language may permit an explicit discard operation, but the programmer must acknowledge the decision.

```
let result = write_file(path, data);

match result {
    Ok(()) => {},
    Err(error) => handle_error(error),
}
```

### **3.2 Error propagation**

Tether supports explicit propagation through the Rust-style `?` operator.

```
fn load_config(path: &Path) -> Result<Config, ConfigError> {
    let file = open_file(path)?;
    let data = read_file(&file)?;
    parse_config(&data)
}
```

The operator MUST:

1. Evaluate its operand exactly once.
2. Return the successful value when the operand is `Ok`.
3. Return the error through the enclosing function when the operand is `Err`.
4. Perform all required destruction before propagation completes.
5. Preserve the original error unless an explicit conversion is declared.
6. Introduce no hidden allocation or other undeclared effects.

The enclosing function's error type MUST accept the propagated error through an explicitly defined conversion.

```
impl From<FileError> for ConfigError {
    fn from(error: FileError) -> Self {
        ConfigError::File(error)
    }
}
```

No arbitrary implicit error conversion is permitted.

### **3.3 Error conversion**

Error conversion MUST be explicit and type-safe.

The language MUST NOT:

- silently discard error information,
- convert unrelated error types through implicit stringification,
- allocate a formatted error message without declaring allocation effects,
- assume that two errors are equivalent because they share a textual description.

Conversions may preserve the original error as a nested value.

```
enum ConfigError {
    File(FileError),
    Parse(ParseError),
    InvalidConfiguration,
}
```

Error conversion is a semantic operation, not merely a formatting operation.

## **4. Error types and representation**

### **4.1 Error types**

Any type may serve as an error type if it satisfies the relevant type and ownership rules.

The standard library SHOULD provide a common error trait or interface:

```
trait Error {
    fn kind(&self) -> ErrorKind;
}
```

This interface is illustrative. It MUST NOT require dynamic dispatch, heap allocation, or textual formatting.

Error types SHOULD favor compact, structured representations.

```
enum MemoryError {
    OutOfMemory,
    InvalidAlignment,
    CapacityExceeded,
    PermissionDenied,
}
```

### **4.2 Error payload ownership**

An error may own data.

```
enum ParseError {
    InvalidToken {
        position: usize,
        token: TokenKind,
    },
    UnexpectedEnd {
        position: usize,
    },
}
```

Error propagation MUST preserve ownership correctly.

The compiler MUST ensure that:

- moved values are not accessed after transfer,
- borrowed data does not outlive its source,
- error payloads are destroyed exactly once,
- error construction does not create invalid aliases,
- error conversion respects the ownership model.

### **4.3 Error representation guarantees**

The language MUST NOT guarantee that every error type has a stable binary representation.

Stable representation is opt-in through explicit representation attributes.

```
#[repr(C)]
enum DriverError {
    InvalidDevice = 1,
    Timeout = 2,
    HardwareFault = 3,
}
```

This is important for FFI, kernel interfaces, hardware protocols, and persistent error records.

## **5. Error handling and control flow**

### **5.1 Explicit matching**

The primary mechanism for inspecting recoverable errors is exhaustive pattern matching.

```
match initialize_device(device) {
    Ok(handle) => start_device(handle),
    Err(DeviceError::Unavailable) => disable_device(),
    Err(DeviceError::Timeout) => retry_initialization(),
    Err(DeviceError::HardwareFault) => report_hardware_failure(),
}
```

The compiler MUST verify exhaustiveness unless the programmer explicitly uses a non-exhaustive matching construct.

A non-exhaustive match MUST have a defined fallback branch.

### **5.2 Early returns**

Early returns are permitted.

```
fn initialize() -> Result<(), InitError> {
    let memory = allocate_memory()?;

    if !hardware_available() {
        return Err(InitError::HardwareUnavailable);
    }

    configure_memory(memory)?;

    Ok(())
}
```

Every early return MUST follow the same destruction and ownership rules as normal function exit.

### **5.3 Error aggregation**

Tether SHOULD support structured aggregation of multiple errors where useful.

Examples include:

- configuration validation,
- batch operations,
- independent subsystem initialization,
- diagnostics collection.

Aggregation MUST be explicit.

The language MUST NOT silently replace the first error with a later error or discard additional failures.

For example:

```
struct ValidationReport {
    errors: FixedVec<ValidationError, 32>,
    truncated: bool,
}
```

A fixed-capacity report can provide deterministic memory usage. If capacity is exceeded, the representation must indicate truncation or return an explicit capacity error.

## **6. Destruction and cleanup during failure**

This is one of the most important parts of TTH-009.

Error propagation must not create a second, less safe destruction mechanism.

### **6.1 Deterministic destruction**

When a function exits through recoverable error propagation:

- initialized local values MUST be destroyed,
- owned resources MUST be released according to their ownership contracts,
- partially initialized values MUST be cleaned up correctly,
- borrowed values MUST NOT be destroyed by the borrower,
- destruction order MUST follow the language's defined rules.

Tether adopts the destruction order established by TTH-007:

| Object category                 | Destruction order            |
| ------------------------------- | ---------------------------- |
| Local variables                 | Reverse declaration order    |
| Struct fields                   | Declaration order            |
| Array elements                  | Increasing index order       |
| Partially initialized aggregate | Reverse initialization order |

This order applies regardless of whether the function exits normally or through recoverable error propagation.

### **6.2 Cleanup failure**

A destructor MUST NOT silently replace an error already being propagated.

The default destructor contract remains:

- non-panicking,
- non-suspending,
- non-blocking,
- context-compatible,
- bounded according to its declared execution constraints.

If cleanup itself can fail, it MUST use an explicit operation separate from ordinary destruction.

For example:

```
fn close(self) -> Result<(), CloseError>;
```

The programmer must handle that result.

A destructor that cannot complete cleanup safely must follow its explicitly defined failure policy. It MUST NOT pretend that a resource was successfully released.

### **6.3 Cleanup guarantees**

The language guarantees cleanup only for control-flow paths covered by ordinary language execution.

It does not guarantee ordinary destruction after:

- process termination by the operating system,
- hardware reset,
- power loss,
- CPU failure,
- explicit abort,
- certain unrecoverable hardware faults.

This distinction must be visible in the specification and must not be hidden behind claims of universal RAII cleanup.

## **7. Panic semantics**

### **7.1 Definition**

A panic represents an unrecoverable execution condition detected by the language or runtime.

Examples:

- violated internal invariant,
- invalid indexing where the operation is defined to panic,
- impossible state transition,
- explicit panic invocation,
- failed runtime contract assertion.

Recoverable operational failures SHOULD use `Result`, not panic.

### **7.2 Explicit panic operation**

```
panic!("unrecoverable invariant violation");
```

The panic operation has the `panic` effect defined by TTH-007.

A function that may panic MUST declare that effect unless its panic behavior is explicitly covered by an applicable interface or language rule.

### **7.3 Panic policy**

Tether defines three panic policies:

| Policy   | Behavior                                                                          |
| -------- | --------------------------------------------------------------------------------- |
| `unwind` | Unwind the current execution stack and run eligible destructors                   |
| `abort`  | Terminate the current process or execution environment without ordinary unwinding |
| `halt`   | Stop the current processor or system according to platform policy                 |

The exact meaning of `halt` is target- and privilege-dependent.

These policies MUST be selected explicitly for the relevant compilation unit or execution environment.

For OS and kernel development, `abort` or `halt` will often be preferable to unwinding through critical kernel state.

### **7.4 Unwinding restrictions**

Unwinding MUST NOT cross:

- `extern "C"` boundaries,
- interrupt handler boundaries,
- NMI boundaries,
- hardware exception boundaries,
- foreign runtime boundaries,
- ABI boundaries that do not explicitly support unwinding.

The compiler MUST reject a configuration that would permit an unsupported unwind across such a boundary.

### **7.5 Panic during panic handling**

A second panic while handling an existing panic MUST NOT initiate uncontrolled recursive unwinding.

The default policy is immediate abort.

A platform may provide a bounded emergency handler, but it MUST NOT depend on ordinary allocation, blocking synchronization, or potentially panicking operations.

## **8. Abort and termination**

### **8.1 Abort**

Abort terminates execution without guaranteeing normal cleanup.

```
abort();
```

Abort is distinct from panic.

It MUST be represented by the `abort` effect.

Abort may be used when continuing execution would be unsafe or when the environment cannot support recovery.

Examples:

- corrupted allocator metadata,
- unrecoverable kernel invariant failure,
- corrupted runtime state,
- security-critical integrity failure.

### **8.2 Termination**

Tether distinguishes several termination scopes:

| Scope               | Meaning                                    |
| ------------------- | ------------------------------------------ |
| Task termination    | End one task                               |
| Thread termination  | End one execution thread                   |
| Process termination | End the process                            |
| Kernel panic        | Enter the platform's kernel failure policy |
| Machine halt        | Stop system execution                      |

These operations are not interchangeable.

A task failure MUST NOT implicitly terminate unrelated tasks unless an explicit supervision or process policy requires it.

### **8.3 Termination effects**

Termination operations MUST declare their effects and execution-context requirements.

A termination operation MUST NOT be disguised as an ordinary function returning successfully.

## **9. Allocation failure**

Allocation failure is a recoverable error by default.

```
fn allocate(size: usize) -> Result<Buffer, AllocError>;
```

The allocator MUST define:

- capacity limits,
- alignment requirements,
- allocation domain,
- failure conditions,
- ownership of successfully allocated storage,
- behavior on deallocation,
- whether allocation can block,
- whether allocation can trigger reclamation or compaction.

The allocation API MUST NOT silently fall back to a different memory domain.

For example, a physical-frame allocation failure MUST NOT silently become a heap allocation.

### **9.1 Infallible allocation**

An infallible allocation API may exist only when its contract is justified.

```
fn allocate_infallible(size: usize) -> Buffer;
```

Such an API MUST have a defined failure policy, such as panic or abort, and MUST declare the corresponding effect.

The name `infallible` means that the API does not return an allocation error. It does not imply that physical memory is mathematically unlimited.

### **9.2 Allocation-free failure paths**

The standard library SHOULD provide error-handling primitives that do not allocate.

This includes:

- fixed-size error payloads,
- static error identifiers,
- bounded diagnostic buffers,
- fixed-capacity collections,
- preallocated panic records,
- emergency logging interfaces.

An allocation failure MUST NOT require allocating memory to describe the allocation failure.

That would be an impressive way to fail twice.

## **10. Failure behavior in concurrent execution**

TTH-009 must integrate with TTH-008 rather than inventing a separate concurrency failure model.

### **10.1 Task failure**

A task may complete successfully or fail.

```
enum JoinResult<T, E> {
    Completed(T),
    Failed(E),
    Panicked(PanicInfo),
    Cancelled,
}
```

This is a conceptual result representation. The actual standard-library type may differ.

A task failure MUST be observable by the joining context unless an explicit supervision policy handles it.

### **10.2 Cancellation**

Cancellation is not equivalent to failure.

Tether distinguishes:

- successful completion,
- recoverable failure,
- panic,
- cooperative cancellation,
- forced termination by the environment.

Cancellation MUST follow the TTH-008 cancellation contract.

In particular:

- cancellation MUST NOT invalidate outstanding borrows,
- owned resources MUST remain correctly accounted for,
- destructors MUST execute where the cancellation mechanism guarantees ordinary cleanup,
- cancellation MUST NOT silently bypass lock or ownership rules.

### **10.3 Failure while holding synchronization primitives**

The behavior of a lock after its owner panics MUST be explicit.

Tether's standard mutex SHOULD support a poisoned state.

A poisoned mutex indicates that the protected invariant may have been left inconsistent.

```
match mutex.lock() {
    Ok(guard) => use_state(guard),
    Err(poisoned) => {
        let guard = poisoned.into_inner();
        validate_or_repair(guard)
    }
}
```

Poisoning is a diagnostic and recovery mechanism, not a memory-safety mechanism.

The type system and ownership rules MUST remain valid even if poisoning is disabled.

### **10.4 Failure isolation**

A failure in one task MUST NOT corrupt the memory or ownership state of unrelated tasks.

The runtime MAY implement supervision policies such as:

- restart task,
- terminate task,
- propagate failure to parent,
- transition subsystem into degraded mode,
- terminate process.

These policies must be explicit.

## **11. Failure behavior in interrupt and real-time contexts**

Failure handling in constrained contexts must not depend on facilities unavailable in those contexts.

### **11.1 Interrupt contexts**

Interrupt handlers MUST NOT rely on:

- unwinding,
- blocking error reporting,
- unbounded formatting,
- heap allocation unless explicitly permitted,
- blocking locks,
- task suspension.

Recoverable interrupt errors SHOULD be represented using compact values, preallocated records, or deferred work.

### **11.2 NMI contexts**

NMI failure handling is stricter.

An NMI handler MUST NOT assume that ordinary locks, allocator state, or interrupted subsystem invariants are available.

NMI diagnostics SHOULD use bounded, preallocated storage with explicit concurrency semantics.

### **11.3 Real-time failure handling**

Real-time functions may declare quantitative failure-handling constraints.

For example:

```
#[effects(memory_write(error_log))]
#[context(task)]
#[budget(wcet = 2000, allocation = 0)]
fn report_sensor_failure(error: SensorError);
```

The exact budget attribute syntax remains subject to the resource-budget design.

The compiler and verification system SHOULD be able to verify:

- bounded error-path execution,
- bounded cleanup,
- no allocation,
- no blocking,
- bounded diagnostic output.

A function's error path is part of its worst-case execution time. It cannot be ignored merely because the normal path is faster.

## **12. Foreign-function interface failure semantics**

Tether MUST define explicit failure conversion at ABI boundaries.

### **12.1 C ABI**

Recoverable Tether errors MUST NOT cross a C ABI boundary as hidden language-level exceptions.

A C-compatible interface may use:

- integer error codes,
- explicit status values,
- output parameters,
- tagged C-compatible structures.

Example:

```
#[repr(C)]
enum CStatus {
    Success = 0,
    InvalidArgument = 1,
    OutOfMemory = 2,
}

#[no_mangle]
pub extern "C" fn initialize_device() -> CStatus {
    match initialize() {
        Ok(()) => CStatus::Success,
        Err(InitError::InvalidArgument) => CStatus::InvalidArgument,
        Err(InitError::OutOfMemory) => CStatus::OutOfMemory,
    }
}
```

### **12.2 Foreign errors entering Tether**

Foreign return codes MUST be converted into explicit Tether error values.

The conversion MUST define behavior for unknown or undocumented codes.

Unknown values MUST NOT cause undefined behavior merely because the foreign implementation returned an unexpected value.

### **12.3 Panic across FFI**

A Tether panic MUST NOT cross an ABI boundary unless the ABI explicitly supports the exact unwinding mechanism and both sides agree to it.

The default FFI panic policy is abort or a boundary-local failure handler.

## **13. Error diagnostics and observability**

Error representation and error reporting are separate concerns.

A recoverable error MUST be representable without requiring a formatted message.

The standard library SHOULD support:

- stable error codes,
- structured error categories,
- optional source locations,
- optional causal chains,
- bounded diagnostic records,
- explicit formatting,
- platform-specific diagnostic sinks.

### **13.1 Source locations**

The compiler MAY attach source-location metadata to errors.

```
struct ErrorLocation {
    file_id: u32,
    line: u32,
    column: u32,
}
```

Source locations MUST NOT be required for runtime correctness.

### **13.2 Error chains**

Nested errors may preserve causal information.

```
enum StorageError {
    Allocation(AllocError),
    Device(DeviceError),
    Corruption(CorruptionError),
}
```

The chain MUST have bounded behavior where used in constrained contexts.

Recursive or dynamically allocated error chains MUST NOT be assumed allocation-free.

### **13.3 Logging**

Logging an error is itself an effect.

A function returning an error MUST NOT implicitly log it unless logging is part of its declared behavior.

Error reporting may involve:

- external I/O,
- synchronization,
- allocation,
- device access,
- blocking,
- formatting.

Those effects must be declared under TTH-007.

## **14. Contract violations and verification failures**

TTH-006 distinguishes proven contracts from runtime-checked contracts.

TTH-009 defines their failure behavior.

### **14.1 Statically proven contracts**

If a contract is statically proven under the declared assumptions, the compiler may eliminate its runtime check.

The proof must remain valid under the language's optimization and lowering rules.

### **14.2 Runtime contracts**

A runtime contract check that fails MUST follow its declared failure policy.

Possible policies:

- return an explicit error,
- panic,
- abort,
- invoke a platform-defined handler.

The policy MUST be explicit.

### **14.3 Contract failure classification**

A failed precondition is not automatically a recoverable error.

For example:

- Invalid user input may be a recoverable error.
- An internal ownership invariant violation is a panic-level condition.
- A security invariant violation may require abort or system-level containment.

The contract's semantics determine the classification.

## **15. Standard-library requirements**

The initial standard library SHOULD provide:

| Component                   | Purpose                                     |
| --------------------------- | ------------------------------------------- |
| `Result<T, E>`              | Recoverable success/failure                 |
| `Option<T>`                 | Explicit absence                            |
| `Error`                     | Structured error interface                  |
| `ErrorKind`                 | Stable broad error categories               |
| `PanicInfo`                 | Panic diagnostics                           |
| `AllocError`                | Allocation failure                          |
| `JoinError`                 | Task/thread completion failure              |
| `ControlFlow<B, C>`         | Explicit non-error control-flow termination |
| Fixed-capacity error buffer | Allocation-free diagnostic storage          |
| Panic handler interface     | Platform-defined panic policy               |
| Error conversion traits     | Explicit error transformation               |

`Option<T>` MUST remain distinct from `Result<T, E>`.

Absence is not necessarily an error.

`ControlFlow` MUST remain distinct from both. It represents intentional early control-flow termination, not necessarily failure.

## **16. LLVM lowering requirements**

Tether's error model is implemented in the frontend and lowered into LLVM IR.

LLVM MUST NOT define the language's error semantics.

### **16.1 Result lowering**

`Result<T, E>` may be lowered into:

- tagged aggregates,
- optimized scalar representations,
- direct return values,
- indirect return storage,
- target-specific ABI-compatible representations.

The representation may vary as long as Tether's observable semantics remain unchanged.

### **16.2 Propagation lowering**

The `?` operator MUST lower into explicit control flow and ownership cleanup.

The compiler MUST ensure that optimization cannot:

- skip required destructors,
- duplicate destruction,
- access moved values,
- change observable error behavior,
- remove required error checks,
- introduce hidden allocation.

### **16.3 Panic lowering**

Panic behavior may lower into runtime calls, platform handlers, or target-specific termination sequences.

Unwinding support, where enabled, must be compatible with the selected target ABI and runtime.

### **16.4 Backend boundary**

LLVM optimization MUST preserve all Tether-defined error and cleanup semantics.

Tether remains responsible for verifying the source-level guarantees before lowering.

## **17. Formal semantics**

Let a function execution state be:

\\[ S = (V, O, L, E, C, X) \\]

Where:

- \\(V\\): current values,
- \\(O\\): ownership state,
- \\(L\\): active lifetimes,
- \\(E\\): declared effects,
- \\(C\\): execution context,
- \\(X\\): control-flow state.

Define the possible execution outcomes:

\\[ Outcome(T,E) = \begin{cases} Success(T)\\\ RecoverableError(E)\\\ Panic(P)\\\ Abort(A)\\\ Divergence \end{cases} \\]

The execution semantics MUST preserve ownership and lifetime validity across every permitted transition.

### **17.1 Error propagation invariant**

For a recoverable error transition:

\\[ S \xrightarrow{Err(e)} S' \\]

Every initialized owned value whose lifetime ends during propagation MUST be destroyed exactly once, subject to the defined destruction rules.

### **17.2 No hidden error transition**

A function declared to return `T` MUST NOT silently transition into `RecoverableError(E)`.

Panic and abort remain possible only when permitted by the function's declared failure semantics and effects.

### **17.3 Cleanup invariant**

For every ordinary function exit:

\\[ \forall x \in Owned(S),\quad LifetimeEnded(x) \Rightarrow DestroyedExactlyOnce(x) \\]

This invariant does not apply to termination modes that explicitly do not guarantee cleanup, such as abort.

### **17.4 Error preservation**

If an error is propagated without explicit conversion:

\\[ Propagate(e) = e \\]

The error's identity and payload MUST be preserved.

### **17.5 Context compatibility**

A failure-handling operation MUST be legal in the current execution context.

For example, an interrupt handler cannot propagate into an error handler that blocks or suspends.

## **18. Formal invariants**

| ID                | Invariant                       | Requirement                                                                |
| ----------------- | ------------------------------- | -------------------------------------------------------------------------- |
| `TTH-ERR-INV-001` | Explicit Recoverable Failure    | Recoverable failure is represented in the type system                      |
| `TTH-ERR-INV-002` | Error Preservation              | Propagation preserves error information                                    |
| `TTH-ERR-INV-003` | Ownership Preservation          | Error paths preserve ownership validity                                    |
| `TTH-ERR-INV-004` | Exactly-Once Destruction        | Values are destroyed exactly once                                          |
| `TTH-ERR-INV-005` | Cleanup Ordering                | Destruction follows defined ordering                                       |
| `TTH-ERR-INV-006` | No Hidden Allocation            | Error handling introduces no undeclared allocation                         |
| `TTH-ERR-INV-007` | Panic Separation                | Panic remains distinct from recoverable failure                            |
| `TTH-ERR-INV-008` | Abort Semantics                 | Abort does not promise ordinary cleanup                                    |
| `TTH-ERR-INV-009` | ABI Containment                 | Unsupported unwinding cannot cross ABI boundaries                          |
| `TTH-ERR-INV-010` | Context Compatibility           | Failure handling respects execution-context restrictions                   |
| `TTH-ERR-INV-011` | Concurrent Failure Isolation    | One task's failure cannot invalidate unrelated ownership                   |
| `TTH-ERR-INV-012` | Allocation Failure Safety       | Allocation failure does not require successful allocation to report itself |
| `TTH-ERR-INV-013` | Contract Failure Classification | Contract violations follow their declared policies                         |
| `TTH-ERR-INV-014` | Backend Preservation            | LLVM lowering preserves failure semantics                                  |
| `TTH-ERR-INV-015` | Explicit Termination            | Termination scope and behavior are explicit                                |
| `TTH-ERR-INV-016` | No Silent Error Discard         | Recoverable errors cannot be silently ignored                              |

## **19. Required testing**

The compiler and standard library MUST include tests covering:

| Test ID       | Test area                                               |
| ------------- | ------------------------------------------------------- |
| `TTH-ERR-001` | Basic `Result` construction and matching                |
| `TTH-ERR-002` | Exhaustive error matching                               |
| `TTH-ERR-003` | Explicit error propagation                              |
| `TTH-ERR-004` | Error conversion                                        |
| `TTH-ERR-005` | Error payload ownership                                 |
| `TTH-ERR-006` | Error propagation through nested calls                  |
| `TTH-ERR-007` | Error propagation with borrowed values                  |
| `TTH-ERR-008` | Error propagation with partially initialized aggregates |
| `TTH-ERR-009` | Destruction order during propagation                    |
| `TTH-ERR-010` | Exactly-once destruction                                |
| `TTH-ERR-011` | Destructor failure policy                               |
| `TTH-ERR-012` | Explicit error discard                                  |
| `TTH-ERR-013` | Panic effect enforcement                                |
| `TTH-ERR-014` | Panic unwinding                                         |
| `TTH-ERR-015` | Panic during panic handling                             |
| `TTH-ERR-016` | Abort semantics                                         |
| `TTH-ERR-017` | Allocation failure                                      |
| `TTH-ERR-018` | Allocation-free error reporting                         |
| `TTH-ERR-019` | Error handling under fixed-capacity constraints         |
| `TTH-ERR-020` | Task failure propagation                                |
| `TTH-ERR-021` | Task cancellation cleanup                               |
| `TTH-ERR-022` | Panic while holding a mutex                             |
| `TTH-ERR-023` | Poisoned mutex recovery                                 |
| `TTH-ERR-024` | Interrupt-context failure handling                      |
| `TTH-ERR-025` | NMI failure handling                                    |
| `TTH-ERR-026` | Real-time error-path budget                             |
| `TTH-ERR-027` | FFI error conversion                                    |
| `TTH-ERR-028` | Panic containment at ABI boundaries                     |
| `TTH-ERR-029` | Runtime contract failure                                |
| `TTH-ERR-030` | Statically proven contract elimination                  |
| `TTH-ERR-031` | Error logging effect enforcement                        |
| `TTH-ERR-032` | LLVM cleanup preservation                               |
| `TTH-ERR-033` | Optimization-level equivalence                          |
| `TTH-ERR-034` | Error behavior across architectures                     |
| `TTH-ERR-035` | Error handling under concurrent destruction             |

Property-based testing SHOULD generate combinations of:

- nested ownership,
- partial initialization,
- multiple error propagation points,
- destructor dependencies,
- concurrent cancellation,
- allocation failures,
- panic paths.

Formal verification SHOULD establish the ownership, destruction, and control-flow invariants independently of ordinary test coverage.

## **20. Open design questions**

The following decisions remain unresolved.

| ID               | Question                                                                                                          | Why it matters                                                            |
| ---------------- | ----------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------- |
| `TTH-009-OQ-001` | Should Tether support stack unwinding at all, or make abort the default?                                          | Determines runtime complexity, cleanup guarantees, and kernel suitability |
| `TTH-009-OQ-002` | Should destructors be forbidden from failing, or should a separate fallible-destruction protocol be standardized? | Affects resource cleanup and error propagation                            |
| `TTH-009-OQ-003` | Should ignoring `Result` be a hard compile error or a configurable diagnostic?                                    | Determines how strictly the compiler enforces error handling              |
| `TTH-009-OQ-004` | Should panic be permitted in safe code?                                                                           | Determines how panic effects interact with safety guarantees              |
| `TTH-009-OQ-005` | Should error types require a common trait, or remain structurally unrestricted?                                   | Affects interoperability and generic error handling                       |
| `TTH-009-OQ-006` | Should error conversion use only explicit `From` implementations, or also support explicit conversion operators?  | Determines conversion ergonomics and ambiguity                            |
| `TTH-009-OQ-007` | Should the standard library include error chaining and dynamic error objects?                                     | Affects diagnostics, allocation, and binary size                          |
| `TTH-009-OQ-008` | What should happen when a task panics?                                                                            | Determines default task isolation and supervision behavior                |
| `TTH-009-OQ-009` | Should mutex poisoning be part of the standard synchronization contract?                                          | Determines consistency recovery semantics                                 |
| `TTH-009-OQ-010` | Should panic diagnostics use a standardized fixed-size record?                                                    | Important for kernels and allocation-free crash handling                  |
| `TTH-009-OQ-011` | Should contract violations share panic semantics or have a separate failure channel?                              | Affects formal verification and runtime enforcement                       |
| `TTH-009-OQ-012` | Should recoverable errors support multiple simultaneous causes?                                                   | Affects batch operations and error aggregation                            |

## **21. Initial recommendations**

My recommended baseline is:

| OQ           | Recommendation                                                                                      |
| ------------ | --------------------------------------------------------------------------------------------------- |
| `009-OQ-001` | Support optional unwinding, but default to abort for kernel and low-level profiles                  |
| `009-OQ-002` | Ordinary destructors MUST NOT fail; provide explicit fallible close/release operations              |
| `009-OQ-003` | Ignored `Result` is a hard compile error unless explicitly discarded                                |
| `009-OQ-004` | Permit panic in safe code, but require explicit panic effects and policies                          |
| `009-OQ-005` | Keep error types structurally unrestricted; provide an optional standard `Error` trait              |
| `009-OQ-006` | Use explicit `From` conversions and prohibit implicit conversion                                    |
| `009-OQ-007` | Support static error chains initially; defer dynamic error objects to an optional library layer     |
| `009-OQ-008` | Task panic becomes a join-visible failure; supervision policy controls broader consequences         |
| `009-OQ-009` | Standard mutex supports poisoning, but poisoning is not required for memory safety                  |
| `009-OQ-010` | Standardize a fixed-size panic record for constrained and kernel environments                       |
| `009-OQ-011` | Give contract violations a distinct classification, with explicit mapping to error, panic, or abort |
| `009-OQ-012` | Support explicit bounded error aggregation; no implicit multi-error collection                      |

**One important architectural decision:** Tether should not use exceptions as its primary error-handling mechanism. `Result` should remain the ordinary recoverable-failure mechanism. Unwinding, if implemented, should be a separate runtime capability used for panic cleanup, not an alternative way to return routine errors.

That keeps error propagation inspectable by the compiler, compatible with allocation-free execution, and straightforward to reason about formally. It also avoids making every kernel subsystem carry the runtime complexity of a general-purpose exception system.

# **TTH-010: Unsafe Operations and Trusted Computing Base**



Proposed specification

Language semantics



**Specification ID:** `TTH-010`\
**Title:** Unsafe Operations and Trusted Computing Base\
**Status:** Proposed, awaiting design-question resolution\
**Dependencies:** TTH-001 through TTH-009\
**Primary concern:** Define the boundaries of unsafe operations, the obligations imposed on programmers using them, and the components that must be trusted to preserve Tether's safety guarantees.

## **1. Design objectives**

Tether is intended for systems programming, where direct hardware access, memory manipulation, foreign interfaces, and low-level concurrency are unavoidable.

The language must provide these capabilities without allowing unsafe operations to silently undermine the guarantees of safe code.

Tether MUST:

1. Explicitly identify operations that require unsafe authority.
2. Define the obligations associated with every unsafe operation.
3. Prevent unsafe code from automatically making its callers unsafe.
4. Preserve safe abstractions around internally unsafe implementations.
5. Make unsafe boundaries visible to static analysis and formal verification.
6. Minimize the trusted computing base (TCB).
7. Support independent verification of unsafe abstractions.
8. Prevent undefined behavior from being treated as an ordinary recoverable failure.
9. Define how unsafe operations interact with ownership, lifetimes, provenance, concurrency, and hardware access.
10. Permit controlled extensions for OS development, drivers, allocators, runtimes, and architecture-specific code.

**Fundamental principle:** Unsafe code may assume additional responsibilities, but it does not receive permission to violate the language's fundamental semantic rules without consequences.

## **2. Definition of unsafe**

An operation is unsafe when its correctness depends on conditions that cannot be established entirely by the language's ordinary static guarantees.

Examples include:

- dereferencing raw pointers,
- constructing references from raw memory,
- manipulating pointer provenance,
- accessing memory-mapped hardware,
- performing architecture-specific instructions,
- implementing custom allocators,
- implementing synchronization primitives,
- manually managing object initialization,
- calling foreign functions with externally defined contracts,
- manipulating page tables or physical memory,
- implementing low-level memory reclamation,
- accessing hardware resources with externally controlled lifetimes.

Unsafe does not mean that an operation is inherently incorrect.

It means that the compiler cannot establish all required safety conditions from ordinary language rules alone.

### **2.1 Unsafe is not a runtime mode**

Entering an unsafe block does not disable runtime safety mechanisms globally.

It does not:

- disable ownership checking,
- disable type checking,
- disable effect checking,
- permit arbitrary aliasing,
- remove lifetime rules,
- authorize undeclared effects,
- disable bounds checks automatically,
- authorize arbitrary memory access.

Unsafe grants permission to perform specifically designated operations.

## **3. Unsafe syntax**

Tether uses Rust-style syntax.

### **3.1 Unsafe blocks**

```
unsafe {
    perform_raw_operation();
}
```

Unsafe operations MUST occur inside an explicitly declared unsafe context.

The compiler MUST reject unsafe operations outside such a context unless a narrowly defined language construct explicitly authorizes them.

### **3.2 Unsafe functions**

```
pub unsafe fn read_hardware_register(
    address: *const u32,
) -> u32 {
    unsafe {
        address.read_volatile()
    }
}
```

An unsafe function declares that its caller must satisfy documented preconditions.

Calling it requires an unsafe context.

Its implementation must independently satisfy all applicable obligations.

An unsafe function does not automatically make every operation in its body valid. The compiler continues enforcing all safety rules that remain statically applicable.

### **3.3 Unsafe trait implementations**

```
unsafe impl Send for DeviceHandle {}
```

An unsafe trait implementation means the implementer is responsible for establishing the trait's safety contract.

The compiler MUST verify the structural requirements it can establish, but the programmer is responsible for the remaining semantic obligations.

### **3.4 Unsafe trait declarations**

```
unsafe trait DeviceAccess {
    unsafe fn read_register(&self, offset: usize) -> u32;
}
```

An unsafe trait communicates that implementing or using the abstraction involves additional safety obligations.

The exact distinction between unsafe trait implementation and unsafe trait method invocation must be explicit in the trait's contract.

## **4. Unsafe operation categories**

Tether defines the following categories.

| Category                   | Examples                                | Principal obligation                                 |
| -------------------------- | --------------------------------------- | ---------------------------------------------------- |
| Raw memory access          | Pointer dereference, pointer arithmetic | Valid address, provenance, alignment, initialization |
| Object construction        | Constructing `T` from raw storage       | Valid representation and initialization              |
| Lifetime manipulation      | Extending or shortening lifetimes       | No reference outliving its referent                  |
| Aliasing manipulation      | Creating mutable references             | Exclusive access and aliasing validity               |
| Allocation internals       | Custom allocator implementation         | Correct storage, alignment, and reclamation          |
| Concurrency internals      | Lock-free primitives                    | Correct synchronization and memory ordering          |
| Hardware access            | MMIO, DMA, privileged instructions      | Correct device and architectural contracts           |
| Foreign interoperability   | FFI calls                               | ABI, layout, ownership, and lifetime correctness     |
| Architecture-specific code | Inline assembly, CPU state manipulation | Correct instruction and machine-state behavior       |
| Runtime internals          | Panic handlers, task switching          | Runtime invariants and execution-context correctness |

Each category SHOULD have a corresponding safety contract in the language reference.

## **5. Unsafe operation contracts**

Every unsafe operation MUST have a defined safety contract.

The contract must identify:

- preconditions,
- postconditions,
- memory requirements,
- ownership requirements,
- lifetime requirements,
- concurrency requirements,
- permitted execution contexts,
- relevant effects,
- failure behavior.

### **5.1 Example: raw pointer dereference**

Conceptual signature:

```
unsafe fn read<T>(pointer: *const T) -> T;
```

Safety requirements include:

1. The pointer must be valid for the required access.
2. The pointer must have valid provenance for the referenced allocation.
3. The address must satisfy `T`'s alignment requirements.
4. The referenced object must be initialized.
5. The object's lifetime must remain active throughout the read.
6. The memory must be readable under its current permissions.
7. The access must not violate aliasing rules.
8. The operation must be valid for the memory domain.
9. Any concurrent access must obey TTH-008.
10. The operation must not interpret MMIO or device memory as ordinary memory unless explicitly permitted.

A pointer's non-null value does not establish any of these conditions by itself.

### **5.2 Safety documentation**

Unsafe functions, traits, and abstractions MUST document their safety requirements.

The documentation SHOULD use a standardized structure:

```
/// Reads an initialized object through a raw pointer.
///
/// # Safety
///
/// - `pointer` must have valid provenance.
/// - `pointer` must be properly aligned.
/// - The referenced object must be initialized and alive.
/// - The memory must be readable.
/// - The access must satisfy the aliasing and concurrency rules.
pub unsafe fn read_object<T>(pointer: *const T) -> T {
    // Implementation
}
```

The compiler SHOULD provide a diagnostic when a public unsafe API lacks a safety contract.

Documentation is not itself proof of correctness. It defines the obligations that verification and review must assess.

## **6. Unsafe boundaries and safe abstractions**

Unsafe code SHOULD be encapsulated behind safe interfaces whenever possible.

Example:

```
pub struct Buffer {
    pointer: NonNull<u8>,
    length: usize,
    capacity: usize,
}

impl Buffer {
    pub fn as_slice(&self) -> &[u8] {
        unsafe {
            core::slice::from_raw_parts(
                self.pointer.as_ptr(),
                self.length,
            )
        }
    }
}
```

This abstraction is sound only if its implementation guarantees:

- the pointer remains valid,
- the allocation remains alive,
- the length does not exceed the allocation,
- all elements are initialized,
- alignment requirements are met,
- no conflicting mutable access exists.

The safe public method must establish all conditions required by the unsafe operation.

### **6.1 Abstraction soundness**

A safe abstraction is sound if every execution permitted by its public interface preserves the language's safety invariants.

Formally:

\\[ SafeInterface \Rightarrow SafetyInvariants \\]

This implication must hold for every valid caller, not merely for the implementation's expected usage.

### **6.2 Unsafe encapsulation**

The compiler SHOULD support analysis that identifies unsafe operations and their enclosing abstractions.

A public safe function MUST NOT expose an obligation that callers cannot discover or satisfy through its declared interface.

### **6.3 Unsafe propagation**

Unsafe implementation details do not automatically propagate to callers.

For example, a safe allocator API may internally use raw pointers and unsafe operations while maintaining a sound ownership contract.

However, if a function's preconditions require callers to uphold conditions that cannot be checked by its safe interface, the function MUST be unsafe.

## **7. Raw pointers and provenance**

TTH-005 defines the memory model. TTH-010 defines the unsafe operations that interact with it.

### **7.1 Raw pointer operations**

Raw pointers may represent addresses that are not currently valid references.

They may be:

- null,
- dangling,
- uninitialized,
- out of bounds,
- associated with inactive storage,
- associated with device memory,
- associated with physical memory mappings.

A raw pointer MUST NOT automatically be treated as a valid reference.

### **7.2 Pointer arithmetic**

Unsafe pointer arithmetic MUST preserve the language's provenance rules.

The compiler MUST distinguish:

- address calculation,
- pointer derivation,
- allocation-relative offset calculation,
- pointer-to-integer conversion,
- integer-to-pointer reconstruction.

Integer arithmetic MUST NOT silently manufacture valid pointer provenance.

### **7.3 Exposed addresses**

Converting a pointer into an integer may expose its numerical address.

This does not transfer ownership or grant permission to dereference the resulting integer.

Reconstruction of pointers from exposed addresses MUST follow a separately specified provenance-recovery operation.

### **7.4 Reference construction**

Constructing a reference from a raw pointer requires proof of:

- non-nullness,
- alignment,
- validity,
- initialization,
- lifetime,
- aliasing correctness,
- memory permissions,
- concurrency compatibility.

A mutable reference additionally requires exclusive access for its entire lifetime.

## **8. Manual object initialization and destruction**

Unsafe code may construct objects in uninitialized storage.

Tether provides explicit initialization-state tracking.

Conceptual example:

```
let mut storage: Uninit<DeviceState> = Uninit::new();

unsafe {
    storage.write(DeviceState::new());
}

let state: DeviceState = unsafe {
    storage.assume_init()
};
```

The compiler MUST enforce the applicable initialization-state transitions.

### **8.1 Initialization obligations**

An unsafe initialization operation MUST establish:

- every required field is initialized,
- every field has a valid representation,
- alignment is correct,
- no field is initialized twice without a valid replacement operation,
- the resulting object satisfies its type invariants.

### **8.2 Destruction obligations**

Manual destruction MUST ensure:

- the object is initialized,
- the object is destroyed exactly once,
- no valid references remain,
- no concurrent access remains,
- the storage is not reclaimed prematurely.

Destruction and storage reclamation remain distinct operations under TTH-005.

## **9. Unsafe concurrency**

Concurrency primitives frequently require unsafe implementation details.

Examples include:

- mutexes,
- spinlocks,
- atomic wrappers,
- lock-free queues,
- reference counters,
- hazard pointers,
- epoch-based reclamation,
- RCU implementations,
- per-CPU data structures.

Unsafe concurrency implementations MUST satisfy TTH-008's memory model.

### **9.1 Atomic ordering**

Unsafe code MUST NOT treat atomic operations as ordinary memory accesses.

It must respect the specified memory orderings and target guarantees.

### **9.2 Data-race freedom**

Unsafe code may violate safe-code data-race guarantees only if the operation is explicitly outside the safe concurrency contract.

However, a public safe abstraction MUST remain data-race-free under every valid use.

### **9.3 Reclamation**

Unsafe reclamation code MUST establish that no outstanding access can reference reclaimed storage.

A successful pointer comparison or reference count reaching zero is not automatically sufficient without the relevant synchronization and ownership protocol.

### **9.4 Thread-safety implementations**

Unsafe `Send` and `Sync` implementations MUST document their safety arguments.

The compiler SHOULD expose these implementations to static analysis and formal verification.

## **10. Hardware and privileged operations**

Tether must support low-level hardware programming without confusing hardware authority with ordinary memory safety.

### **10.1 MMIO**

MMIO operations require explicit device-memory access abstractions.

```
unsafe {
    device.registers.status.read()
}
```

The operation must satisfy:

- valid mapping,
- correct access width,
- device-specific alignment,
- permitted access type,
- correct volatility,
- correct architecture-specific ordering.

Volatile access MUST NOT be interpreted as synchronization.

### **10.2 DMA**

DMA operations require explicit CPU/device ownership transitions.

Unsafe DMA code MUST establish:

- valid DMA mapping,
- correct device ownership,
- cache maintenance where required,
- descriptor ordering,
- completion handling,
- safe cancellation,
- no premature reclamation.

### **10.3 Privileged instructions**

Privileged instructions MUST be represented through architecture-specific interfaces.

The compiler MUST verify that the target architecture supports the required instruction or produce a compilation error.

Runtime privilege checks may still be required.

### **10.4 Inline assembly**

Tether supports inline assembly through an explicitly unsafe interface.

Illustrative syntax:

```
unsafe {
    asm!(
        "cli",
        options(nomem, nostack)
    );
}
```

The compiler MUST validate:

- operand constraints,
- register constraints,
- clobbers,
- memory effects,
- stack effects,
- control-flow behavior,
- target architecture compatibility.

Incorrectly declaring `nomem`, `nostack`, or other assembly properties can invalidate compiler assumptions. Such declarations are part of the unsafe contract.

## **11. Foreign-function interfaces**

Calling foreign code is not automatically unsafe in every case, but foreign boundaries must be governed by explicit contracts.

### **11.1 Unsafe foreign calls**

A foreign call MUST be unsafe when correctness depends on caller obligations that Tether cannot establish.

Examples:

- pointer validity,
- buffer length,
- ownership transfer,
- external object lifetime,
- callback lifetime,
- thread-safety assumptions.

### **11.2 Safe foreign wrappers**

A foreign function may be wrapped in a safe Tether interface if the wrapper establishes every required safety condition.

```
pub fn parse_external_data(
    input: &[u8],
) -> Result<ParsedData, ParseError> {
    // Validate inputs and manage foreign resources.
}
```

The wrapper must account for foreign failure behavior, allocation, ownership, and ABI constraints.

### **11.3 ABI trust**

The compiler may verify that declared ABI layouts match Tether's representation rules.

It cannot automatically establish that a foreign implementation obeys its documented contract.

That obligation remains part of the external trust boundary.

## **12. Unsafe attributes and declarations**

Tether uses Rust-style attributes to mark specialized behavior.

Illustrative attributes:

```
#[unsafe_operation(raw_memory_access)]
#[unsafe_contract("MEMORY-READ-001")]
```

These are proposed metadata conventions, not finalized syntax.

The language SHOULD support machine-readable safety contracts that connect unsafe operations to:

- TTH-005 memory invariants,
- TTH-008 concurrency invariants,
- TTH-009 failure semantics,
- TTH-006 formal verification obligations.

The compiler SHOULD be able to report which public interfaces depend on which unsafe operations.

## **13. Undefined behavior**

Undefined behavior (UB) occurs when a program violates a fundamental language requirement for which the specification provides no defined execution semantics.

Examples include:

- invalid reference construction,
- invalid aliasing,
- use-after-free,
- double destruction,
- reading uninitialized values,
- invalid enum discriminants,
- invalid object representation,
- data races where forbidden,
- violating required atomic semantics,
- violating provenance requirements.

### **13.1 UB is not a recoverable error**

Undefined behavior MUST NOT be modeled as an ordinary `Result` error.

Once a program executes an operation that violates a UB precondition, the language does not promise ordinary execution semantics for the affected execution.

### **13.2 Compiler assumptions**

The compiler may optimize under the language's defined semantic rules.

It MUST NOT assume additional safety properties that Tether does not actually guarantee.

### **13.3 UB containment**

The language SHOULD minimize the scope of unsafe assumptions and make invalid operations detectable through:

- compile-time checks,
- runtime checks,
- sanitizers,
- formal verification,
- debugging instrumentation.

Runtime detection does not make UB recoverable or retroactively define the invalid operation.

## **14. Trusted computing base**

The trusted computing base consists of components whose correctness is necessary to establish the language's claimed guarantees.

Tether must minimize this set.

### **14.1 Proposed TCB components**

| Component                   | Trust requirement                                                      |
| --------------------------- | ---------------------------------------------------------------------- |
| Tether frontend             | Correct parsing, typing, ownership, and safety enforcement             |
| Tether-to-LLVM lowering     | Preservation of source semantics                                       |
| LLVM backend                | Correct implementation of LLVM IR semantics and target code generation |
| Target architecture         | Correct execution of specified machine instructions                    |
| Runtime                     | Correct implementation of required runtime guarantees                  |
| Core standard library       | Soundness of safe abstractions                                         |
| Boot/runtime initialization | Correct establishment of initial machine state                         |
| Unsafe application code     | Correctness of programmer-supplied unsafe contracts                    |
| Foreign libraries           | Correctness of relied-upon external contracts                          |

Not every component must necessarily be trusted for every property.

The TCB should be defined per guarantee.

For example, memory safety may depend on the frontend, lowering, backend, runtime, and relevant hardware behavior, while a pure arithmetic proof may depend on a smaller subset.

### **14.2 TCB minimization**

Tether SHOULD:

1. Keep unsafe operations small and explicit.
2. Separate trusted checking from untrusted solving.
3. Verify compiler intermediate representations.
4. Use independently checkable proof certificates.
5. Minimize runtime dependencies.
6. Prefer simple, auditable runtime components.
7. Avoid unnecessary compiler plugins in trusted compilation paths.
8. Make foreign trust assumptions explicit.
9. Separate optional tooling from mandatory safety enforcement.

### **14.3 Solver trust**

SMT solvers and automated theorem provers SHOULD NOT automatically enter the TCB.

A solver may produce a proof or certificate that an independent checker validates.

The checker, not the unverified solver result, is the trusted component.

The proof checker itself must be small enough to audit and must have a defined semantic relationship to the property being verified.

## **15. Verification architecture**

TTH-010 integrates with TTH-006's formal verification system.

Unsafe code should receive a stronger verification path than ordinary safe code.

### **15.1 Verification levels**

| Level | Verification method      | Guarantee                                                |
| ----- | ------------------------ | -------------------------------------------------------- |
| U0    | Explicit unsafe boundary | Operation is visibly marked                              |
| U1    | Static structural checks | Statically detectable obligations checked                |
| U2    | Runtime instrumentation  | Selected violations detected during execution            |
| U3    | Contract verification    | Preconditions and postconditions verified                |
| U4    | Formal proof             | Relevant safety properties mathematically established    |
| U5    | Independent validation   | Proof artifacts or implementations independently checked |

These levels describe verification evidence, not a universal ranking of program quality.

A component may have different verification levels for different properties.

### **15.2 Verification obligations**

Each unsafe abstraction SHOULD have a verification record containing:

- unsafe operations used,
- safety contracts,
- preconditions,
- postconditions,
- ownership invariants,
- memory invariants,
- concurrency invariants,
- assumptions about hardware and foreign code,
- test evidence,
- proof evidence,
- known limitations.

### **15.3 Proof assumptions**

A proof is valid only under its declared assumptions.

For example, a DMA safety proof may assume:

- a specified device behavior,
- a specific cache-coherence model,
- correct completion notification,
- a specific IOMMU configuration.

Those assumptions must not be presented as properties proven by the Tether compiler.

## **16. Compiler enforcement**

The Tether compiler MUST:

1. Reject unsafe operations outside authorized contexts.
2. Verify all statically checkable preconditions.
3. Track unsafe operation locations.
4. Track unsafe dependencies across abstractions.
5. Preserve ownership and lifetime analysis within unsafe code where applicable.
6. Enforce declared effects.
7. Reject invalid unsafe trait implementations where violations are statically detectable.
8. Prevent unsafe operations from silently changing safe interface contracts.
9. Preserve source-level safety assumptions during LLVM lowering.
10. Produce diagnostics identifying the violated contract or missing obligation.

### **16.1 Unsafe audit information**

The compiler SHOULD be able to produce an unsafe-operation report containing:

- source location,
- enclosing function or abstraction,
- operation category,
- required safety contract,
- related memory regions,
- related execution contexts,
- declared effects,
- verification status.

### **16.2 Whole-program analysis**

Whole-program analysis SHOULD identify:

- public safe interfaces backed by unsafe implementations,
- unsafe dependencies reachable from critical entry points,
- unsafe operations in interrupt handlers,
- unsafe operations in allocators,
- unsafe operations in synchronization primitives,
- unsafe operations in boot and shutdown paths.

This makes the unsafe surface measurable instead of leaving it scattered throughout a large codebase.

## **17. Runtime and debugging support**

The standard runtime SHOULD support optional instrumentation.

Possible facilities:

- bounds checking,
- pointer validity checking,
- initialization tracking,
- allocation tracking,
- use-after-free detection,
- data-race detection,
- lock-order diagnostics,
- stack protection,
- integer overflow checks,
- invalid representation checks.

Instrumentation MUST be distinguishable from the language's mandatory semantics.

Disabling a sanitizer MUST NOT disable mandatory safety guarantees.

The runtime SHOULD support a minimal configuration suitable for kernel and embedded environments, where dynamic instrumentation may be unavailable.

## **18. Formal invariants**

| ID                | Invariant                    | Requirement                                                  |
| ----------------- | ---------------------------- | ------------------------------------------------------------ |
| `TTH-UNS-INV-001` | Explicit Unsafe Boundary     | Unsafe operations require explicit authorization             |
| `TTH-UNS-INV-002` | Safety Contract              | Unsafe operations have defined obligations                   |
| `TTH-UNS-INV-003` | Safe Abstraction Soundness   | Safe interfaces preserve mandatory safety guarantees         |
| `TTH-UNS-INV-004` | Ownership Preservation       | Unsafe operations do not silently invalidate ownership rules |
| `TTH-UNS-INV-005` | Lifetime Preservation        | Reference lifetimes remain valid                             |
| `TTH-UNS-INV-006` | Provenance Preservation      | Pointer operations obey provenance semantics                 |
| `TTH-UNS-INV-007` | Initialization Validity      | Constructed objects have valid representations               |
| `TTH-UNS-INV-008` | Exactly-Once Destruction     | Objects are destroyed according to their lifecycle           |
| `TTH-UNS-INV-009` | Concurrency Soundness        | Unsafe concurrency abstractions satisfy TTH-008              |
| `TTH-UNS-INV-010` | Hardware Contract Compliance | Hardware operations obey platform contracts                  |
| `TTH-UNS-INV-011` | ABI Contract Compliance      | Foreign interfaces obey declared ABI requirements            |
| `TTH-UNS-INV-012` | TCB Accountability           | Trusted components and assumptions are identifiable          |
| `TTH-UNS-INV-013` | Verification Integrity       | Verification claims match actual proof evidence              |
| `TTH-UNS-INV-014` | Backend Preservation         | LLVM lowering preserves language semantics                   |
| `TTH-UNS-INV-015` | UB Classification            | Undefined behavior is not treated as recoverable failure     |
| `TTH-UNS-INV-016` | Unsafe Auditability          | Unsafe operations can be enumerated and inspected            |
| `TTH-UNS-INV-017` | No Implicit Trust Expansion  | Unsafe code does not silently enlarge caller obligations     |

## **19. Required testing**

The compiler, runtime, and standard library MUST include tests covering:

| Test ID       | Test area                             |
| ------------- | ------------------------------------- |
| `TTH-UNS-001` | Unsafe block enforcement              |
| `TTH-UNS-002` | Unsafe function invocation            |
| `TTH-UNS-003` | Unsafe trait implementation           |
| `TTH-UNS-004` | Missing safety documentation          |
| `TTH-UNS-005` | Raw pointer validity                  |
| `TTH-UNS-006` | Pointer alignment                     |
| `TTH-UNS-007` | Pointer provenance                    |
| `TTH-UNS-008` | Pointer arithmetic bounds             |
| `TTH-UNS-009` | Invalid reference construction        |
| `TTH-UNS-010` | Mutable aliasing violations           |
| `TTH-UNS-011` | Uninitialized object access           |
| `TTH-UNS-012` | Invalid object representation         |
| `TTH-UNS-013` | Partial initialization                |
| `TTH-UNS-014` | Manual destruction                    |
| `TTH-UNS-015` | Double destruction                    |
| `TTH-UNS-016` | Use-after-free                        |
| `TTH-UNS-017` | Custom allocator soundness            |
| `TTH-UNS-018` | Unsafe Send implementation            |
| `TTH-UNS-019` | Unsafe Sync implementation            |
| `TTH-UNS-020` | Lock-free algorithm correctness       |
| `TTH-UNS-021` | Memory reclamation correctness        |
| `TTH-UNS-022` | MMIO access constraints               |
| `TTH-UNS-023` | DMA ownership transitions             |
| `TTH-UNS-024` | Privileged instruction validation     |
| `TTH-UNS-025` | Inline assembly constraints           |
| `TTH-UNS-026` | Foreign ABI compatibility             |
| `TTH-UNS-027` | Foreign ownership violations          |
| `TTH-UNS-028` | Safe wrapper soundness                |
| `TTH-UNS-029` | Unsafe dependency reporting           |
| `TTH-UNS-030` | TCB report generation                 |
| `TTH-UNS-031` | Proof certificate validation          |
| `TTH-UNS-032` | LLVM lowering preservation            |
| `TTH-UNS-033` | Sanitizer detection                   |
| `TTH-UNS-034` | Optimization-level consistency        |
| `TTH-UNS-035` | Architecture-specific unsafe behavior |

Negative tests MUST confirm that invalid programs are rejected where the violation is statically detectable.

Dynamic tests and formal proofs MUST cover the remaining obligations where appropriate.

## **20. Security considerations**

Unsafe code is a major potential source of security vulnerabilities.

Tether SHOULD explicitly connect unsafe verification with security properties.

Relevant concerns include:

- arbitrary memory access,
- privilege escalation,
- use-after-free exploitation,
- race conditions,
- integer overflow leading to invalid memory operations,
- DMA attacks,
- malicious or compromised foreign libraries,
- incorrect page-table permissions,
- speculative execution behavior,
- side-channel exposure,
- incorrect cryptographic memory handling.

The language's unsafe model MUST NOT claim to eliminate vulnerabilities caused by malicious hardware, compromised firmware, incorrect external assumptions, or unverified foreign implementations.

Instead, these must be represented in the system's threat model and trust assumptions.

## **21. Open design questions**

These are intentionally unresolved. The recommendations are not binding, since the language's safety boundary is one of the decisions that deserves deliberate control.

| ID               | Question                                                                                                                                        | Why it matters                                          |
| ---------------- | ----------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------- |
| `TTH-010-OQ-001` | Should unsafe operations be permitted only inside `unsafe` blocks, or should certain categories require more specialized contexts?              | Determines the granularity of unsafe authority          |
| `TTH-010-OQ-002` | Should unsafe functions require mandatory machine-readable safety contracts?                                                                    | Determines how much the compiler can analyze            |
| `TTH-010-OQ-003` | Should safe code be allowed to call unsafe functions through verified wrappers only, or should additional compiler-recognized exceptions exist? | Defines safe/unsafe abstraction boundaries              |
| `TTH-010-OQ-004` | Should unsafe trait implementations require formal proof, or should documented contracts and static checks suffice by default?                  | Determines the verification burden                      |
| `TTH-010-OQ-005` | Should pointer provenance be enforced entirely by the language, or should an explicit exposed-address recovery mechanism exist?                 | Affects hardware and allocator programming              |
| `TTH-010-OQ-006` | Should inline assembly be permitted in ordinary unsafe code, or require a separate architecture-specific module or capability?                  | Affects portability and compiler trust                  |
| `TTH-010-OQ-007` | Should the compiler support a formal unsafe-operation dependency graph?                                                                         | Enables TCB analysis and auditing                       |
| `TTH-010-OQ-008` | Which components belong in the mandatory TCB, and which guarantees can be independently verified?                                               | Defines the actual trusted boundary                     |
| `TTH-010-OQ-009` | Should verified unsafe abstractions carry machine-checkable proof certificates?                                                                 | Enables independent verification and reuse              |
| `TTH-010-OQ-010` | Should unsafe code be allowed to violate memory safety locally if it guarantees that no violation escapes the abstraction?                      | Defines the permissible scope of unsafe implementations |
| `TTH-010-OQ-011` | Should runtime instrumentation be standardized by the language or left to compiler tooling?                                                     | Affects portability and implementation complexity       |
| `TTH-010-OQ-012` | Should unsafe code have separate effect declarations for hardware, memory, and privilege operations?                                            | Integrates unsafe authority with TTH-007                |
| `TTH-010-OQ-013` | Should the language define an explicit trusted module or trusted crate mechanism?                                                               | Allows deliberate trust boundaries                      |
| `TTH-010-OQ-014` | Should unsafe code be subject to stronger restrictions in kernel, interrupt, and real-time profiles?                                            | Prevents context-incompatible operations                |
| `TTH-010-OQ-015` | Should the compiler support whole-program unsafe surface minimization and quantitative TCB metrics?                                             | Makes safety exposure measurable                        |
# **TTH-011: C Interoperability**



Proposed specification

Language interoperability



**Specification ID:** `TTH-011`\
**Title:** C Interoperability\
**Status:** Proposed, awaiting design-question resolution\
**Dependencies:** TTH-001 through TTH-010\
**Primary concern:** Define a safe, predictable, and ABI-compatible interface between Tether and C programs, libraries, operating-system components, firmware, and hardware-facing code.

## **1. Design objectives**

C interoperability is essential for Tether's intended systems-programming domain.

Existing operating systems, firmware interfaces, device drivers, bootloaders, runtimes, and low-level libraries expose extensive C interfaces. Tether must be able to consume and provide these interfaces without compromising its internal guarantees.

Tether MUST:

1. Support the C ABI on every target that advertises C interoperability.
2. Support importing and exporting C-compatible functions.
3. Support C-compatible data layouts.
4. Define explicit ownership and lifetime rules at FFI boundaries.
5. Define how C pointers, arrays, strings, and structures are represented.
6. Handle C variadic functions through an explicit interoperability mechanism.
7. Define how C callbacks interact with Tether execution and ownership.
8. Prevent unsupported exceptions, panics, and unwinding from crossing ABI boundaries.
9. Support interoperability with C atomics and platform synchronization primitives under explicit rules.
10. Provide a reliable C header-generation mechanism.
11. Support separate compilation and linking with existing C toolchains.
12. Preserve Tether safety guarantees outside explicitly unsafe interoperability boundaries.

**Core principle:** C interoperability must reproduce the platform's actual C ABI, not invent a superficially similar interface.

## **2. C ABI model**

Tether defines an explicit foreign calling convention:

```
extern "C"
```

Example:

```
extern "C" {
    fn puts(message: *const c_char) -> c_int;
}
```

Exporting a Tether function:

```
#[no_mangle]
pub extern "C" fn tether_initialize() -> c_int {
    0
}
```

The `extern "C"` declaration specifies the calling convention and ABI contract.

It does not automatically guarantee that all types in the function signature are C-compatible.

### **2.1 ABI properties**

The target's C ABI determines:

- argument passing,
- return-value passing,
- register usage,
- stack layout,
- stack alignment,
- aggregate classification,
- structure return conventions,
- variadic argument conventions,
- symbol naming,
- calling convention preservation,
- unwind compatibility.

Tether MUST use the target-specific C ABI implementation rather than assuming a universal ABI.

### **2.2 ABI selection**

The compilation target MUST identify the relevant C ABI.

Examples include:

- System V AMD64 ABI,
- Microsoft x64 ABI,
- AAPCS64,
- platform-specific embedded C ABIs.

The compiler MUST reject an unsupported ABI instead of silently substituting a different calling convention.

### **2.3 ABI compatibility**

Two declarations are ABI-compatible only if their lowered machine-level interfaces agree.

Matching source-level types alone is insufficient.

The compiler SHOULD provide ABI compatibility diagnostics for imported and exported declarations.

## **3. C-compatible types**

Tether distinguishes native Tether types from C-compatible types.

A native Tether type MUST NOT automatically be assumed compatible with a C type of apparently similar shape.

### **3.1 Primitive types**

The standard interoperability module SHOULD provide target-correct C primitive types:

| Tether type   | C equivalent                 |
| ------------- | ---------------------------- |
| `c_char`      | `char`                       |
| `c_schar`     | `signed char`                |
| `c_uchar`     | `unsigned char`              |
| `c_short`     | `short`                      |
| `c_ushort`    | `unsigned short`             |
| `c_int`       | `int`                        |
| `c_uint`      | `unsigned int`               |
| `c_long`      | `long`                       |
| `c_ulong`     | `unsigned long`              |
| `c_longlong`  | `long long`                  |
| `c_ulonglong` | `unsigned long long`         |
| `c_float`     | `float`                      |
| `c_double`    | `double`                     |
| `c_void`      | `void` in foreign signatures |

These aliases MUST reflect the target's actual C implementation.

For example, `c_long` is not universally 64-bit.

### **3.2 Fixed-width integers**

Tether SHOULD expose fixed-width integer aliases corresponding to C's `<stdint.h>` types:

```
type int8_t = i8;
type uint8_t = u8;

type int16_t = i16;
type uint16_t = u16;

type int32_t = i32;
type uint32_t = u32;

type int64_t = i64;
type uint64_t = u64;
```

These aliases are useful for interfaces that explicitly specify bit widths.

They MUST NOT replace the target-dependent C primitive aliases.

### **3.3 Pointer-sized types**

The interoperability module MUST provide:

- `size_t`,
- `ptrdiff_t`,
- `intptr_t`,
- `uintptr_t`.

Their widths and representations MUST match the target C implementation.

### **3.4 Boolean representation**

C `_Bool` and Tether `bool` MUST NOT be assumed ABI-compatible without an explicit target ABI guarantee.

Tether SHOULD expose a dedicated C-compatible boolean representation.

For example:

```
type c_bool = u8;
```

This is illustrative. The actual representation MUST follow the target's C ABI.

The compiler MUST NOT assume that arbitrary nonzero byte values can be safely interpreted as a valid Tether `bool`.

### **3.5 Enumerations**

C enumerations have implementation-dependent representation characteristics.

Tether MUST distinguish:

- native Tether enums,
- C-compatible enums,
- integer constants representing C enum values.

Example:

```
#[repr(C)]
enum DeviceStatus {
    Ready = 0,
    Busy = 1,
    Failed = 2,
}
```

The compiler MUST establish whether the representation is valid for the target C ABI.

Unknown foreign discriminants MUST NOT automatically be interpreted as valid Tether enum values.

For forward-compatible interfaces, integer representations or explicitly validated conversion functions SHOULD be preferred.

## **4. Structure and union layout**

C structure layout is one of the most important ABI requirements.

### **4.1 C representation**

Tether uses:

```
#[repr(C)]
struct DeviceInfo {
    id: u32,
    flags: u32,
    address: usize,
}
```

The compiler MUST reproduce the target C ABI's rules for:

- field ordering,
- field alignment,
- padding,
- aggregate alignment,
- field offsets,
- aggregate size.

### **4.2 Layout guarantees**

For a `#[repr(C)]` structure, the compiler MUST provide a layout compatible with the equivalent C structure under the selected target ABI.

It MUST NOT apply field reordering or layout transformations that violate this guarantee.

### **4.3 Packed structures**

Tether SHOULD support:

```
#[repr(C, packed)]
struct NetworkHeader {
    kind: u8,
    length: u16,
}
```

Packed fields may be unaligned.

The compiler MUST prevent safe code from creating ordinary references to fields whose alignment requirements are not satisfied.

Field access may require explicit unaligned operations.

### **4.4 Explicit alignment**

Tether SHOULD support:

```
#[repr(C, align(16))]
struct AlignedDescriptor {
    data: [u8; 16],
}
```

The requested alignment MUST be valid for the target and compatible with the C-facing layout contract.

### **4.5 Unions**

Tether MUST support C-compatible unions.

```
#[repr(C)]
union RegisterValue {
    integer: u32,
    floating: f32,
}
```

Reading a union field is unsafe unless the active representation is established.

The compiler MUST NOT infer which field is active merely from the most recently written source-level field when foreign code may modify the memory.

### **4.6 Flexible array members**

C flexible array members require special handling.

Example C declaration:

```
struct Packet {
    uint32_t length;
    uint8_t data[];
};
```

Tether SHOULD support an equivalent dynamically sized representation through a header structure and explicitly bounded trailing storage.

It MUST NOT model the flexible array as an ordinary zero-length or fixed-length array without defining the ABI and allocation semantics.

## **5. Function interoperability**

### **5.1 Importing C functions**

Imported functions are declared with an explicit foreign block.

```
unsafe extern "C" {
    fn malloc(size: size_t) -> *mut c_void;
    fn free(pointer: *mut c_void);
}
```

Calling an imported function MUST be unsafe when its contract requires caller-side obligations that Tether cannot verify.

The compiler MAY recognize specific platform APIs as having verified safe wrappers, but their underlying foreign calls remain governed by the external contract.

### **5.2 Exporting Tether functions**

Tether functions may be exported to C.

```
#[no_mangle]
pub extern "C" fn tether_add(
    left: c_int,
    right: c_int,
) -> c_int {
    left + right
}
```

Exported functions MUST use C-compatible argument and return types.

The compiler MUST reject unsupported source-level types.

### **5.3 Symbol naming**

Tether SHOULD support explicit symbol naming:

```
#[export_name = "device_initialize"]
pub extern "C" fn initialize_device() -> c_int {
    0
}
```

Symbol naming MUST be deterministic and compatible with the selected object format and linker.

The compiler MUST diagnose symbol collisions.

### **5.4 Function pointers**

C function pointers MUST be represented using an explicit C calling convention.

```
type Callback = extern "C" fn(c_int) -> c_int;
```

A function pointer with a different calling convention MUST NOT be substituted.

Null function pointers require an explicit nullable representation rather than an invalid ordinary function pointer value.

## **6. Pointer interoperability**

### **6.1 C pointers**

C pointers are represented using Tether raw pointers.

```
*const T
*mut T
```

Their use is governed by TTH-005 and TTH-010.

A foreign pointer does not automatically establish:

- ownership,
- lifetime,
- alignment,
- initialization,
- provenance,
- thread-safety,
- memory permissions.

### **6.2 Ownership transfer**

Every FFI API that transfers ownership MUST document the transfer direction.

Possible ownership models:

| Model            | Meaning                                                           |
| ---------------- | ----------------------------------------------------------------- |
| Borrowed         | Receiver may use the object only during the permitted lifetime    |
| Owned transfer   | Receiver becomes responsible for destruction                      |
| Shared ownership | Multiple parties may retain access under an explicit protocol     |
| Static           | Object remains valid for the program or platform-defined lifetime |
| Callback-scoped  | Pointer remains valid only during callback execution              |

Ownership MUST NOT be inferred from pointer mutability.

A `*mut T` does not necessarily imply ownership.

### **6.3 Nullability**

C APIs frequently use null pointers to represent absence or failure.

Tether SHOULD support explicit nullable pointer types or standardized conversion into `Option<NonNull<T>>`.

Example:

```
fn convert_pointer(
    pointer: *mut Device,
) -> Option<NonNull<Device>> {
    NonNull::new(pointer)
}
```

The conversion establishes non-nullness, not validity or ownership.

### **6.4 Pointer lifetime**

Foreign pointers MUST be assigned an explicit lifetime model when used by safe Tether abstractions.

A safe wrapper MUST NOT allow a foreign pointer to outlive the storage it references.

### **6.5 Pointer-to-integer conversion**

C APIs sometimes encode values in pointer-sized integers or use opaque handles.

Tether MUST distinguish:

- actual pointers,
- opaque handles,
- integer identifiers,
- pointer-shaped tokens.

An opaque handle MUST NOT automatically be dereferenceable.

## **7. C strings and byte buffers**

### **7.1 C strings**

C strings are null-terminated byte sequences.

Tether SHOULD provide:

- `CStr`,
- `CString`,
- borrowed C-string views,
- owned C-string storage.

Example:

```
unsafe extern "C" {
    fn puts(message: *const c_char) -> c_int;
}

fn print_message(message: &CStr) -> c_int {
    unsafe {
        puts(message.as_ptr())
    }
}
```

### **7.2 String validity**

Tether strings are not automatically C strings.

Conversion MUST account for:

- null termination,
- embedded null bytes,
- encoding,
- lifetime,
- allocation ownership.

The compiler MUST NOT silently append a terminator to an arbitrary string argument unless the operation explicitly requests conversion.

### **7.3 Encoding**

C's `char *` does not inherently imply UTF-8.

Tether MUST treat foreign C strings as byte sequences until an encoding is explicitly established.

The standard library SHOULD provide validated UTF-8 conversion.

### **7.4 Buffer interfaces**

C APIs commonly represent buffers using pointer-length pairs.

```
extern "C" fn process_buffer(
    data: *const u8,
    length: size_t,
) -> c_int;
```

A safe wrapper MUST validate:

- pointer validity when length is nonzero,
- accessible range,
- required alignment,
- lifetime,
- initialization,
- mutability requirements.

The special case of a zero-length buffer MUST have explicitly defined pointer requirements.

## **8. C variadic functions**

C supports variadic functions through `...`.

Tether SHOULD support calling C variadic functions, but variadic definitions SHOULD initially be restricted to foreign declarations.

Example:

```
unsafe extern "C" {
    fn printf(format: *const c_char, ...) -> c_int;
}
```

### **8.1 Argument promotions**

The compiler MUST implement the target C ABI's default argument promotions.

This includes applicable integer promotions and floating-point promotions.

### **8.2 Type restrictions**

The compiler SHOULD restrict variadic arguments to types permitted by the C ABI.

Tether-specific types MUST NOT be passed without an explicit ABI-compatible conversion.

### **8.3 Variadic definitions**

Exporting Tether variadic functions to C SHOULD be deferred unless a compelling ABI requirement exists.

Supporting variadic calls is substantially simpler than defining and safely implementing variadic functions.

### **8.4 Type safety**

The compiler cannot generally prove that variadic arguments match a format string or the foreign function's expectations.

Such calls MUST remain unsafe unless a specialized verified wrapper establishes the required contract.

## **9. Callbacks and foreign function pointers**

Tether MUST support C callbacks.

Example:

```
extern "C" fn device_callback(
    event: c_int,
    context: *mut c_void,
) {
    // Handle event.
}
```

### **9.1 Callback lifetime**

The lifetime of a callback registration MUST be explicit.

Unregistering a callback MUST establish that no invocation can still be executing or begin afterward, according to the foreign API's contract.

A safe wrapper MUST prevent callback execution after the referenced Tether state has been destroyed.

### **9.2 Callback context**

Opaque context pointers may be used to associate callbacks with Tether state.

Converting the pointer back into a Tether reference requires the appropriate lifetime, provenance, and aliasing guarantees.

### **9.3 Reentrancy**

Foreign code may invoke callbacks:

- synchronously during registration,
- asynchronously on another thread,
- from an interrupt,
- during shutdown,
- recursively.

Tether wrappers MUST declare and enforce their permitted callback execution contexts.

### **9.4 Callback failure**

A Tether callback MUST NOT propagate a Tether exception or panic across a C boundary.

The callback must translate failure into an ABI-compatible return value, error code, or explicitly defined failure policy.

## **10. Variants, layout, and ABI stability**

### **10.1 Native types**

Native Tether types may change representation between compiler versions unless their representation is explicitly stabilized.

### **10.2 C-compatible types**

Types declared with `#[repr(C)]` MUST follow the target C ABI.

However, C layout compatibility alone does not guarantee semantic compatibility.

For example, two structures may have identical layouts while assigning different meanings to their fields.

### **10.3 ABI versioning**

Public Tether libraries SHOULD define ABI versioning policies.

The compiler SHOULD support:

- exported symbol versioning where available,
- explicit ABI version identifiers,
- compatibility metadata,
- ABI comparison reports.

### **10.4 Layout introspection**

The compiler SHOULD expose compile-time layout information:

```
const SIZE: usize = size_of::<DeviceInfo>();
const ALIGN: usize = align_of::<DeviceInfo>();
const OFFSET: usize = offset_of!(DeviceInfo, address);
```

These operations MUST produce target-correct values.

## **11. C atomics and memory interoperability**

C atomics require careful treatment because Tether defines its own memory model in TTH-008.

### **11.1 Atomic representation**

Tether MUST NOT assume that a Tether atomic type is automatically layout-compatible with a C `_Atomic(T)` object.

Compatibility depends on the target C implementation and ABI.

### **11.2 Atomic operations**

When interoperating with C atomics, both languages must agree on:

- atomic object representation,
- alignment,
- supported widths,
- memory ordering,
- object lifetime,
- synchronization semantics.

### **11.3 Mixed-language synchronization**

A Tether atomic operation and a C atomic operation may participate in the same synchronization protocol only when their target-level semantics and object representation are compatible.

The compiler MUST NOT invent synchronization guarantees that the C implementation does not provide.

### **11.4 Non-atomic shared memory**

Shared memory accessed by both C and Tether MUST obey the applicable data-race rules.

A Tether safe wrapper cannot assume that foreign code respects exclusive borrowing merely because the Tether side has a mutable reference.

The external concurrency contract must establish that assumption.

## **12. Exception and panic interoperability**

### **12.1 No implicit exception translation**

C does not provide a universal exception mechanism.

Tether MUST NOT silently translate a C error return into a Tether panic or vice versa.

### **12.2 Unwinding**

Unwinding across a C ABI boundary is forbidden by default.

A target-specific extension MAY support compatible foreign unwinding mechanisms, but only with explicit ABI and runtime support.

### **12.3 Tether panic**

A Tether panic originating in an exported C callback MUST be contained before it crosses the C boundary.

The boundary policy may:

- abort,
- invoke a registered panic handler,
- convert the failure into an ABI-defined error value where safe.

The selected behavior must be explicit.

### **12.4 C termination**

C functions such as `abort`, `exit`, and platform-specific termination functions have their own semantics.

Tether MUST model their behavior according to their actual contracts rather than assuming normal Tether destruction occurs.

## **13. C header generation**

Tether SHOULD generate C headers for exported interfaces.

Example generated header:

```
#ifndef TETHER_DEVICE_H
#define TETHER_DEVICE_H

#include <stdint.h>

int32_t tether_add(int32_t left, int32_t right);

#endif
```

### **13.1 Header correctness**

Generated headers MUST reflect:

- exported symbols,
- calling conventions,
- C-compatible types,
- structure layouts,
- alignment requirements,
- function pointer signatures,
- documented ownership contracts where representable.

### **13.2 Unsupported types**

The compiler MUST reject attempts to export types that cannot be represented faithfully in C.

It MUST NOT generate misleading placeholder declarations.

### **13.3 Header reproducibility**

Header generation SHOULD be deterministic.

Identical source, compiler configuration, target, and ABI settings SHOULD produce identical generated headers.

### **13.4 Documentation generation**

The compiler SHOULD include machine-readable annotations or comments describing:

- pointer ownership,
- nullable parameters,
- buffer lengths,
- callback lifetime,
- error return conventions,
- thread-safety assumptions.

These annotations supplement the C type system, which cannot express all Tether contracts.

## **14. Linking and build integration**

Tether MUST interoperate with established C compilation and linking workflows.

### **14.1 Object formats**

The compiler SHOULD support the object formats used by its target platforms, including:

- ELF,
- PE/COFF,
- Mach-O,
- supported embedded object formats.

### **14.2 Static and dynamic linking**

Tether MUST support linking against:

- C object files,
- static C libraries,
- dynamic C libraries where supported,
- platform runtime libraries,
- firmware-provided interfaces where applicable.

### **14.3 Linker compatibility**

Tether-generated symbols and relocations MUST follow the target platform's object format and ABI requirements.

### **14.4 Build system integration**

The standard toolchain SHOULD support:

- importing C header declarations,
- compiling mixed C/Tether projects,
- linking C and Tether objects,
- dependency tracking,
- cross-compilation,
- target-specific ABI configuration.

C header import SHOULD be based on a compiler frontend or reliable declaration-processing mechanism, not fragile textual parsing.

## **15. C interoperability safety model**

C interoperability creates a trust boundary.

Tether cannot automatically prove the correctness of arbitrary C code.

Therefore, the language MUST distinguish between:

1. ABI correctness.
2. Memory safety of the Tether wrapper.
3. Semantic correctness of the C implementation.
4. Correctness of ownership and lifetime agreements.
5. Correctness of concurrency agreements.

These are separate properties.

### **15.1 Safe wrappers**

A safe wrapper around C code MUST establish all assumptions necessary for safe use.

For example, wrapping a C function that writes into a buffer requires establishing:

- destination capacity,
- pointer validity,
- permitted write range,
- lifetime,
- absence of conflicting access,
- valid error behavior.

### **15.2 Foreign code trust**

Foreign code is outside the ordinary Tether compiler's static safety guarantees.

A verified wrapper does not prove the foreign implementation correct unless its behavior is also verified or trusted under explicit assumptions.

### **15.3 FFI contracts**

Tether SHOULD support machine-readable FFI contracts describing:

- pointer nullability,
- pointer ownership,
- buffer sizes,
- buffer access modes,
- callback behavior,
- reentrancy,
- thread-safety,
- error conventions.

These contracts should integrate with TTH-006 and TTH-010.

## **16. LLVM lowering requirements**

Tether owns FFI semantics. LLVM performs target-specific lowering.

### **16.1 Calling convention**

Tether MUST lower `extern "C"` declarations using the correct LLVM calling convention and target ABI information.

### **16.2 Aggregate lowering**

Structures and unions MUST be lowered according to the target ABI's classification and argument-passing rules.

### **16.3 Variadic lowering**

Variadic calls MUST use the appropriate LLVM representation and target-specific ABI rules.

### **16.4 Attributes**

LLVM attributes such as `nonnull`, `align`, `dereferenceable`, and `noalias` MUST only be emitted when justified by Tether's verified contracts.

Incorrect attributes can introduce miscompilations or undefined behavior.

### **16.5 Memory semantics**

LLVM lowering MUST preserve the source-level memory and atomic semantics.

Foreign calls MUST be treated as potentially effectful unless the compiler has a valid, explicit contract proving otherwise.

### **16.6 Backend responsibility**

LLVM is responsible for machine-level ABI lowering and code generation.

Tether remains responsible for:

- type compatibility,
- ownership,
- lifetimes,
- safety contracts,
- FFI effects,
- panic containment,
- source-level validation.

## **17. Formal invariants**

| ID                  | Invariant                       | Requirement                                                |
| ------------------- | ------------------------------- | ---------------------------------------------------------- |
| `TTH-FFI-C-INV-001` | ABI Compatibility               | C declarations follow the target C ABI                     |
| `TTH-FFI-C-INV-002` | Layout Compatibility            | C-compatible aggregates have correct layout                |
| `TTH-FFI-C-INV-003` | Type Compatibility              | Exported types are valid C representations                 |
| `TTH-FFI-C-INV-004` | Ownership Explicitness          | Ownership transfers are defined                            |
| `TTH-FFI-C-INV-005` | Lifetime Validity               | Foreign pointers cannot outlive valid storage              |
| `TTH-FFI-C-INV-006` | Pointer Validity                | Pointer operations satisfy provenance and validity rules   |
| `TTH-FFI-C-INV-007` | Nullability Safety              | Nullable foreign pointers are handled explicitly           |
| `TTH-FFI-C-INV-008` | Callback Lifetime               | Callbacks cannot access destroyed Tether state             |
| `TTH-FFI-C-INV-009` | Callback Context                | Callback execution obeys context restrictions              |
| `TTH-FFI-C-INV-010` | Variadic ABI Correctness        | Variadic calls obey C promotion and ABI rules              |
| `TTH-FFI-C-INV-011` | Atomic Compatibility            | Mixed-language atomics obey compatible memory semantics    |
| `TTH-FFI-C-INV-012` | Panic Containment               | Unsupported unwinding cannot cross C boundaries            |
| `TTH-FFI-C-INV-013` | Error Conversion                | Foreign failures are translated explicitly                 |
| `TTH-FFI-C-INV-014` | Header Correctness              | Generated headers accurately represent exported APIs       |
| `TTH-FFI-C-INV-015` | Symbol Correctness              | Exported symbols match their declared names                |
| `TTH-FFI-C-INV-016` | Link Compatibility              | Generated objects are compatible with target linkers       |
| `TTH-FFI-C-INV-017` | Safe Wrapper Soundness          | Safe wrappers preserve Tether safety                       |
| `TTH-FFI-C-INV-018` | Backend Preservation            | LLVM lowering preserves FFI contracts                      |
| `TTH-FFI-C-INV-019` | Foreign Assumption Transparency | Unverified foreign behavior remains an explicit assumption |

## **18. Required testing**

The compiler, runtime, and standard library MUST include tests covering:

| Test ID         | Test area                           |
| --------------- | ----------------------------------- |
| `TTH-FFI-C-001` | C function imports                  |
| `TTH-FFI-C-002` | C function exports                  |
| `TTH-FFI-C-003` | Calling convention correctness      |
| `TTH-FFI-C-004` | Primitive type compatibility        |
| `TTH-FFI-C-005` | Fixed-width integer compatibility   |
| `TTH-FFI-C-006` | Pointer-sized integer compatibility |
| `TTH-FFI-C-007` | Boolean representation              |
| `TTH-FFI-C-008` | Enumeration representation          |
| `TTH-FFI-C-009` | Structure layout                    |
| `TTH-FFI-C-010` | Structure padding                   |
| `TTH-FFI-C-011` | Structure alignment                 |
| `TTH-FFI-C-012` | Packed structures                   |
| `TTH-FFI-C-013` | Union representation                |
| `TTH-FFI-C-014` | Flexible array member handling      |
| `TTH-FFI-C-015` | Function pointer compatibility      |
| `TTH-FFI-C-016` | Symbol naming                       |
| `TTH-FFI-C-017` | Symbol collision detection          |
| `TTH-FFI-C-018` | Pointer ownership transfer          |
| `TTH-FFI-C-019` | Null pointer handling               |
| `TTH-FFI-C-020` | Pointer lifetime enforcement        |
| `TTH-FFI-C-021` | C string conversion                 |
| `TTH-FFI-C-022` | Embedded null handling              |
| `TTH-FFI-C-023` | UTF-8 validation                    |
| `TTH-FFI-C-024` | Buffer bounds                       |
| `TTH-FFI-C-025` | Variadic argument promotions        |
| `TTH-FFI-C-026` | Callback invocation                 |
| `TTH-FFI-C-027` | Callback unregistration             |
| `TTH-FFI-C-028` | Callback reentrancy                 |
| `TTH-FFI-C-029` | Callback concurrency                |
| `TTH-FFI-C-030` | Panic containment                   |
| `TTH-FFI-C-031` | C atomic compatibility              |
| `TTH-FFI-C-032` | Mixed-language synchronization      |
| `TTH-FFI-C-033` | Header generation                   |
| `TTH-FFI-C-034` | Header reproducibility              |
| `TTH-FFI-C-035` | Static linking                      |
| `TTH-FFI-C-036` | Dynamic linking                     |
| `TTH-FFI-C-037` | Cross-compilation                   |
| `TTH-FFI-C-038` | ELF ABI compatibility               |
| `TTH-FFI-C-039` | PE/COFF ABI compatibility           |
| `TTH-FFI-C-040` | Mach-O ABI compatibility            |
| `TTH-FFI-C-041` | LLVM aggregate lowering             |
| `TTH-FFI-C-042` | LLVM atomic lowering                |
| `TTH-FFI-C-043` | LLVM FFI attribute correctness      |
| `TTH-FFI-C-044` | Safe wrapper soundness              |
| `TTH-FFI-C-045` | Foreign contract violations         |

Testing SHOULD include differential ABI tests.

For each supported target, compile equivalent declarations using both a C compiler and Tether, then compare:

- `sizeof`,
- `_Alignof` / alignment,
- field offsets,
- calling conventions,
- symbol names,
- aggregate argument passing,
- return-value behavior.

This is particularly important because a compiler can pass ordinary function-call tests while still misclassifying a particular aggregate under the platform ABI.

## **19. Open design questions**

These are deliberately left unresolved for your decisions.

| ID               | Question                                                                                                                                               | Why it matters                                                                           |
| ---------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------ | ---------------------------------------------------------------------------------------- |
| `TTH-011-OQ-001` | Should imported C functions always require an explicit `unsafe extern "C"` block, or should verified declarations be permitted in safe foreign blocks? | Determines how foreign trust boundaries are expressed                                    |
| `TTH-011-OQ-002` | Should C headers be imported through Clang/LibTooling, a dedicated parser, or generated bindings?                                                      | Determines compatibility, implementation complexity, and compiler dependencies           |
| `TTH-011-OQ-003` | Should Tether support C variadic function definitions, or only variadic calls?                                                                         | Determines ABI implementation complexity                                                 |
| `TTH-011-OQ-004` | Should C-compatible layout be limited to `repr(C)`, or should additional layout modes be provided?                                                     | Affects ABI precision and hardware interfaces                                            |
| `TTH-011-OQ-005` | Should flexible array members receive native language support or remain manually modeled?                                                              | Affects low-level data structure interoperability                                        |
| `TTH-011-OQ-006` | Should C `_Atomic(T)` objects be directly interoperable with Tether atomic types?                                                                      | Affects mixed-language synchronization correctness                                       |
| `TTH-011-OQ-007` | Should callbacks be allowed to execute in interrupt contexts when called by foreign code?                                                              | Affects callback safety and runtime constraints                                          |
| `TTH-011-OQ-008` | Should C ABI panic behavior always abort, or may boundary-specific handlers convert failures?                                                          | Determines failure containment                                                           |
| `TTH-011-OQ-009` | Should the compiler generate C headers automatically for every exported interface or require explicit export declarations?                             | Affects public API stability                                                             |
| `TTH-011-OQ-010` | Should Tether support direct C `longjmp` interoperability?                                                                                             | `longjmp` can bypass ordinary Tether destruction and invalidate control-flow assumptions |
| `TTH-011-OQ-011` | Should C++ interoperability be explicitly excluded from this specification and handled separately?                                                     | Prevents accidental expansion of the C ABI scope                                         |
| `TTH-011-OQ-012` | Should ABI compatibility be checked against a target C compiler during compilation?                                                                    | Determines how aggressively target-specific ABI mismatches are detected                  |
| `TTH-011-OQ-013` | Should generated C interfaces include machine-readable ownership and nullability annotations?                                                          | Improves interoperability contract checking                                              |
| `TTH-011-OQ-014` | Should the compiler support a stable external ABI mode with compatibility guarantees across compiler releases?                                         | Important for long-lived OS and library interfaces                                       |
| `TTH-011-OQ-015` | Should foreign declarations be allowed to specify verified effect contracts?                                                                           | Integrates C calls with TTH-007                                                          |

## **20. Completion criteria**

TTH-011 is ready for implementation planning when:

- supported target C ABIs are identified,
- primitive C types are specified,
- aggregate layout rules are defined,
- function and callback interoperability is defined,
- pointer ownership and lifetime rules are finalized,
- variadic behavior is specified,
- atomic interoperability is defined,
- panic and unwinding boundaries are finalized,
- header generation is specified,
- mixed-language linking is tested,
- foreign assumptions integrate with TTH-006 and TTH-010.

# **TTH-012: Rust Interoperability**



Proposed specification

Language interoperability



**Specification ID:** `TTH-012`\
**Title:** Rust Interoperability\
**Status:** Proposed, awaiting design-question resolution\
**Dependencies:** TTH-001 through TTH-011\
**Primary concern:** Define how Tether programs consume Rust libraries, expose interfaces to Rust, exchange data and ownership, and coexist with Rust runtimes without compromising Tether's safety guarantees.

## **1. Design objectives**

Rust interoperability must support real systems-level integration, not just calling a few exported functions.

Tether MUST:

1. Support calling Rust functions through explicitly declared compatible ABIs.
2. Support exporting Tether functions for Rust callers.
3. Support interoperable data structures with defined layout and validity requirements.
4. Define ownership transfer, borrowing, destruction, and allocator boundaries.
5. Support callbacks in both directions.
6. Define panic containment and unwinding boundaries.
7. Support Rust libraries with and without the Rust standard library.
8. Account for Rust runtime dependencies, allocation, threading, and initialization.
9. Support mixed-language static and dynamic linking.
10. Provide generated bindings and ABI compatibility validation.
11. Preserve Tether's ownership, effect, lifetime, and concurrency guarantees.
12. Make every assumption about Rust compiler versions and ABI compatibility explicit.

**Fundamental distinction:** Rust interoperability is not the same as Rust ABI compatibility.

Rust's native calling convention does not provide stability guarantees. Rust's default type representation also does not promise a stable external layout. By contrast, Rust supports explicit C-compatible representations and calling conventions for foreign interfaces.&#x20;

[image](https://www.google.com/s2/favicons?domain=https://doc.rust-lang.org\&sz=32)

The Rust Reference+2



Tether therefore needs a defined interoperability contract rather than an assumption that matching source-level types or using the same backend makes independently compiled Rust and Tether code compatible.

## **2. Interoperability model**

Tether defines three conceptual interoperability modes.

### **2.1 Stable FFI mode**

Stable interface boundary

The primary interoperability mode.

Rust and Tether communicate through explicitly specified ABI-compatible interfaces, principally:

- C-compatible calling conventions;
- C-compatible data representations;
- explicitly defined symbol names;
- raw pointers and opaque handles;
- explicit ownership-transfer functions;
- explicit error and callback protocols.

Example Rust declaration:

```
#[repr(C)]
pub struct DeviceConfig {
    pub identifier: u32,
    pub flags: u32,
}

#[unsafe(no_mangle)]
pub extern "C" fn device_initialize(
    config: *const DeviceConfig,
) -> i32 {
    // Implementation
    0
}
```

Corresponding Tether declaration:

```
#[repr(C)]
struct DeviceConfig {
    identifier: u32,
    flags: u32,
}

unsafe extern "C" {
    fn device_initialize(
        config: *const DeviceConfig,
    ) -> i32;
}
```

The actual Rust symbol-export attribute is toolchain- and edition-dependent. The example illustrates the ABI contract, not a mandatory Rust source spelling.

Stable FFI mode MUST NOT depend on Rust compiler-private type layouts, internal symbol mangling, or undocumented runtime conventions.

### **2.2 Native Rust ABI mode**

This mode would permit direct interoperability with Rust-native calling conventions and representations.

It is inherently sensitive to Rust compiler implementation and compatibility guarantees.

The Rust Reference explicitly states that the native `"Rust"` ABI provides no stability guarantees.&#x20;

[image](https://www.google.com/s2/favicons?domain=https://doc.rust-lang.org\&sz=32)

The Rust Reference+1



Consequently, any implementation of this mode MUST define its compatibility scope. It MUST NOT claim general cross-version or independently compiled compatibility.

### **2.3 Opaque-library mode**

A Rust library may expose an opaque interface where Tether does not inspect Rust internal representations.

For example:

```
extern "C" {
    fn engine_create() -> *mut Engine;
    fn engine_execute(engine: *mut Engine) -> i32;
    fn engine_destroy(engine: *mut Engine);
}
```

Tether treats `Engine` as an opaque foreign object.

Its internal representation, fields, allocator, and destruction implementation remain controlled by the Rust library.

This mode is particularly useful when consuming complex Rust libraries whose internal types are unsuitable for a stable foreign ABI.

## **3. ABI compatibility levels**

Tether distinguishes three different forms of compatibility.

| Level               | Compatibility                                                                             | Guarantee                                                |
| ------------------- | ----------------------------------------------------------------------------------------- | -------------------------------------------------------- |
| ABI-compatible      | Calling convention and data representation agree                                          | Machine-level interface compatibility                    |
| Semantic-compatible | Both sides interpret arguments, ownership, and results identically                        | Correct cross-language behavior under declared contracts |
| Runtime-compatible  | Both sides can coexist with their allocators, runtimes, threading, and failure mechanisms | Valid integrated execution                               |

An interface satisfying only the first level is not necessarily safe.

For example, two functions may accept identical pointer-sized arguments while disagreeing about which side owns the referenced allocation.

### **3.1 Stable ABI requirements**

Stable FFI interfaces MUST explicitly specify:

- calling convention;
- argument and return types;
- structure and union representations;
- pointer validity and nullability;
- ownership and lifetime;
- error representation;
- callback behavior;
- concurrency guarantees;
- panic and termination behavior.

All three compatibility levels MUST be considered before a Rust interface can be exposed as a safe Tether API.

### **3.2 Rust-native ABI limitations**

The native Rust ABI MUST be treated as compiler-controlled.

Tether MUST NOT assume compatibility between independently compiled Rust and Tether functions merely because:

- both compilers use LLVM;
- both programs target the same architecture;
- both declarations have matching source-level types;
- both compilers implement similar ownership systems.

An implementation-specific native ABI mode, if supported, must identify its compiler, toolchain, target, and compatibility constraints.

## **4. Rust type interoperability**

Rust has several type representations that are not interchangeable with Tether's native representations.

Tether MUST distinguish types that can cross a stable FFI boundary from types that must remain behind an opaque interface.

### **4.1 Primitive types**

The following types can participate in stable interoperability when their target representations match:

| Rust type | Tether representation     |
| --------- | ------------------------- |
| `u8`      | `u8`                      |
| `u16`     | `u16`                     |
| `u32`     | `u32`                     |
| `u64`     | `u64`                     |
| `i8`      | `i8`                      |
| `i16`     | `i16`                     |
| `i32`     | `i32`                     |
| `i64`     | `i64`                     |
| `usize`   | Target-compatible `usize` |
| `isize`   | Target-compatible `isize` |
| `f32`     | `f32`                     |
| `f64`     | `f64`                     |

The pointer-sized integer types MUST be checked against the target data model.

Matching names are insufficient if the underlying target representations differ.

### **4.2 Boolean values**

Rust `bool` has a restricted valid-value representation.

Tether MUST NOT accept arbitrary foreign bytes as valid Boolean values without validation.

For general-purpose interfaces, an explicitly represented integer Boolean is preferable:

```
#[repr(C)]
pub struct DeviceOptions {
    pub enabled: u8,
}
```

The receiving side validates that the value belongs to the permitted domain.

```
fn decode_bool(value: u8) -> Result<bool, Error> {
    match value {
        0 => Ok(false),
        1 => Ok(true),
        _ => Err(Error::InvalidBoolean),
    }
}
```

This prevents malformed foreign input from becoming an invalid native Boolean.

### **4.3 Character values**

Rust `char` represents a Unicode scalar value.

It MUST NOT be confused with C's `char` or Tether's byte types.

Interoperability MUST use an explicitly defined representation:

- byte values for encoded text;
- fixed-width integers for code points;
- validated strings for text with a specified encoding.

### **4.4 Enumerations**

Rust enums have validity requirements that foreign integer values may not satisfy.

For example:

```
#[repr(u32)]
enum DeviceState {
    Offline = 0,
    Starting = 1,
    Online = 2,
}
```

This representation provides an explicit discriminant representation, but arbitrary foreign values still cannot automatically become valid instances of `DeviceState`.

For interfaces that accept unknown or forward-compatible values, use an integer field and validate it before converting to a Rust enum.

The language MUST reject unchecked construction of an enum from an invalid foreign discriminant.

Rust's FFI guidance specifically distinguishes representation compatibility from the validity of enum discriminants.&#x20;

[image](https://www.google.com/s2/favicons?domain=https://doc.rust-lang.org\&sz=32)

The Rustonomicon+1



## **5. Compound types and layout**

### **5.1 C-compatible structures**

Rust types declared with `#[repr(C)]` can provide structures compatible with the corresponding target C representation.

Tether MUST validate the complete representation recursively.

```
#[repr(C)]
pub struct MemoryRegion {
    pub base: u64,
    pub length: u64,
    pub permissions: u32,
}
```

A corresponding Tether structure:

```
#[repr(C)]
struct MemoryRegion {
    base: u64,
    length: u64,
    permissions: u32,
}
```

Compatibility requires agreement on:

- field offsets;
- field alignment;
- padding;
- aggregate size;
- aggregate alignment;
- nested field representations.

Applying C representation to an outer structure does not automatically make its nested Rust types C-compatible. Each field must independently satisfy the relevant representation requirements.&#x20;

[image](https://www.google.com/s2/favicons?domain=https://doc.rust-lang.org\&sz=32)

The Rust Reference+1



### **5.2 Transparent structures**

Rust's `#[repr(transparent)]` allows a qualifying structure or single-variant enum to have the representation and ABI of its underlying non-zero-sized field.

Tether MAY support equivalent interoperability mappings when the exact constraints are validated.

For example:

```
#[repr(transparent)]
pub struct DeviceId(u32);
```

This may be represented using an ABI-compatible `u32`.

The compiler MUST NOT assume arbitrary single-field structures have transparent representation.

### **5.3 Packed structures**

Rust and Tether may both represent packed structures.

```
#[repr(C, packed)]
pub struct HardwareDescriptor {
    pub identifier: u8,
    pub address: u32,
}
```

The compiler MUST preserve the declared layout.

References to potentially unaligned fields MUST NOT be created as ordinary aligned references.

Unaligned field access must use explicitly supported operations.

### **5.4 Unions**

C-compatible unions may cross the boundary.

```
#[repr(C)]
pub union RegisterData {
    pub integer: u32,
    pub floating: f32,
}
```

The active field is governed by an external protocol.

Neither compiler can automatically establish which field foreign code most recently wrote.

Reading a union member therefore requires an explicit validity argument and an unsafe boundary where necessary.

### **5.5 Zero-sized types**

Zero-sized Rust types MUST NOT automatically be treated as C-compatible empty structures.

Tether must respect the representation contract of the specific foreign interface.

Rust's representation rules permit zero-sized structures in cases where corresponding C or C++ declarations have different semantics.&#x20;

[image](https://www.google.com/s2/favicons?domain=https://doc.rust-lang.org\&sz=32)

The Rustonomicon+1



## **6. Rust types that MUST NOT cross the stable ABI directly**

The following types MUST NOT be exported or imported by value through the stable FFI mode unless a separate, explicitly specified ABI representation is established.

| Rust type         | Reason                                                                            |
| ----------------- | --------------------------------------------------------------------------------- |
| `String`          | Rust-owned dynamic representation and allocation                                  |
| `Vec<T>`          | Rust-managed allocation, capacity, and ownership                                  |
| `Box<T>`          | Rust ownership and destruction semantics                                          |
| `&T`, `&mut T`    | Borrowing and validity requirements                                               |
| `str`             | Dynamically sized string representation                                           |
| `[T]`             | Dynamically sized slice representation                                            |
| Trait objects     | Rust-specific dynamic dispatch representation                                     |
| Closures          | No stable layout guarantee                                                        |
| `dyn Trait`       | Runtime representation and vtable are not stable FFI contracts                    |
| `Future`          | Rust-specific future representation and polling contract                          |
| `Result<T, E>`    | No general stable external representation                                         |
| Generic types     | Concrete layout and instantiated interfaces require explicit handling             |
| Generic functions | Rust monomorphization and native symbol details are not stable external contracts |
| Tuples            | No general C-compatible tuple representation                                      |

Rust documents that ordinary Rust layout can change between compilations, and that types such as closures, trait objects, tuples, and dynamically sized pointers have additional interoperability limitations.&#x20;

[image](https://www.google.com/s2/favicons?domain=https://doc.rust-lang.org\&sz=32)

The Rust Reference+2



### **6.1 Opaque representation**

An unsupported Rust type MAY still participate through an opaque handle.

For example:

```
pub struct Database {
    // Internal Rust representation.
}

#[unsafe(no_mangle)]
pub extern "C" fn database_create() -> *mut Database {
    // Create and return an opaque object.
    core::ptr::null_mut()
}
```

The receiving Tether program treats the object as an opaque foreign resource.

It MUST NOT inspect its internal representation.

### **6.2 Generic interfaces**

Generic Rust APIs MUST be wrapped in concrete ABI-compatible functions.

For example:

```
pub fn calculate<T: Numeric>(value: T) -> T {
    // Generic implementation.
}

#[unsafe(no_mangle)]
pub extern "C" fn calculate_u64(value: u64) -> u64 {
    calculate(value)
}
```

The foreign interface exposes a concrete ABI rather than Rust's generic abstraction.

## **7. Function interoperability**

### **7.1 Importing Rust functions**

Tether imports Rust functions using an explicit ABI declaration.

```
unsafe extern "C" {
    fn engine_initialize() -> i32;
    fn engine_shutdown();
}
```

Imported functions MUST be treated as foreign operations.

Calling them is unsafe when correctness depends on assumptions that the Tether compiler cannot establish.

An imported function MAY receive a safe wrapper if that wrapper establishes all required preconditions.

### **7.2 Exporting Tether functions to Rust**

Tether functions MAY be exported using an agreed ABI.

```
#[no_mangle]
pub extern "C" fn tether_calculate(
    value: u64,
) -> u64 {
    value * 2
}
```

Rust callers declare the matching interface:

```
unsafe extern "C" {
    fn tether_calculate(value: u64) -> u64;
}
```

The declarations MUST agree on:

- ABI;
- argument representation;
- return representation;
- symbol name;
- pointer and ownership contracts;
- error semantics.

### **7.3 Symbol naming**

Symbol names MUST be explicitly defined for stable exported interfaces.

Rust compiler-generated symbol mangling MUST NOT be treated as a stable external naming convention.

Tether SHOULD support a symbol manifest that records exported and imported names.

### **7.4 Function pointers**

C-compatible function pointers MAY be exchanged when their signatures and calling conventions agree.

```
type ProgressCallback =
    extern "C" fn(completed: u64, context: *mut c_void);
```

A function pointer using the native Rust ABI MUST NOT be substituted for an equivalent-looking C ABI function pointer.

## **8. Ownership and lifetime interoperability**

This is a central part of TTH-012.

Rust and Tether may both implement ownership systems, but those systems do not automatically share a compiler-enforced ownership graph.

### **8.1 Ownership models**

Every resource exchanged between Rust and Tether MUST use one explicitly defined model.

| Model                      | Contract                                                                        |
| -------------------------- | ------------------------------------------------------------------------------- |
| Borrowed reference         | Receiver may access the resource only during its permitted lifetime             |
| Mutable borrowed reference | Receiver obtains exclusive access for the permitted lifetime                    |
| Ownership transfer         | Receiver assumes responsibility for destruction                                 |
| Shared ownership           | Multiple parties access through a defined synchronization and lifetime protocol |
| Opaque resource            | Resource remains controlled by its creating language                            |
| Static resource            | Resource remains valid for an explicitly defined static lifetime                |

### **8.2 Opaque handles**

Opaque handles SHOULD be the primary mechanism for transferring long-lived Rust objects.

Example Rust implementation:

```
pub struct Engine {
    state: EngineState,
}

#[unsafe(no_mangle)]
pub extern "C" fn engine_create() -> *mut Engine {
    Box::into_raw(Box::new(Engine {
        state: EngineState::new(),
    }))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn engine_destroy(
    engine: *mut Engine,
) {
    if !engine.is_null() {
        unsafe {
            drop(Box::from_raw(engine));
        }
    }
}
```

The corresponding Tether API should treat the returned pointer as an opaque handle.

It MUST NOT attempt to deallocate the object using Tether's allocator.

### **8.3 Destruction ownership**

The language that creates an owned object SHOULD remain responsible for destroying it.

This rule prevents:

- cross-allocator deallocation;
- mismatched allocation layouts;
- incompatible destructor execution;
- double destruction;
- destruction with the wrong runtime.

A Rust-created `Box<T>` MUST NOT be reconstructed or freed by Tether merely because both sides use pointer-sized addresses.

### **8.4 Borrowed data**

Borrowed data may cross the boundary through raw pointers and explicit lengths.

A safe wrapper MUST prove:

- the memory remains alive;
- the pointer has valid provenance;
- the accessible range is correct;
- the object is initialized;
- mutation permissions are respected;
- concurrent access is valid.

The wrapper MUST NOT manufacture a Rust or Tether reference solely because the pointer is non-null.

### **8.5 Lifetime annotations**

Tether SHOULD support foreign lifetime contracts that identify whether a pointer:

- is valid only for a function call;
- remains valid until explicit release;
- is owned by the caller;
- is retained by the foreign library;
- is valid until callback deregistration;
- is valid for the lifetime of the process.

These contracts integrate with TTH-004 and TTH-010.

## **9. Allocation and allocator interoperability**

Different language runtimes may use different allocators.

Tether MUST NOT assume that memory allocated by Rust can be safely deallocated by Tether, or vice versa.

### **9.1 Allocator ownership**

Every allocation crossing the language boundary MUST identify its owning allocator.

The allocation owner MUST define the corresponding deallocation operation.

### **9.2 Rust-managed allocations**

Rust-managed objects SHOULD be destroyed through Rust-exported functions.

For example:

```
#[unsafe(no_mangle)]
pub unsafe extern "C" fn buffer_destroy(
    buffer: *mut RustBuffer,
);
```

Tether MUST NOT call its own `free` operation on a Rust-owned allocation unless a formally specified shared allocation protocol exists.

### **9.3 Tether-managed allocations**

Rust code may access Tether-managed memory through an explicit borrowing or ownership contract.

When Tether retains ownership, Rust MUST NOT independently deallocate the allocation.

### **9.4 Shared allocators**

A shared allocator protocol MAY be defined for specialized integrations.

Such a protocol MUST specify:

- allocator implementation;
- allocation alignment;
- allocation size;
- allocation domain;
- deallocation ownership;
- failure behavior;
- thread-safety;
- lifetime and reclamation rules.

Merely using the same underlying operating-system heap is insufficient to establish allocator compatibility.

## **10. String and slice interoperability**

### **10.1 Rust strings**

Rust `String` is an owned string type.

It is not a stable foreign string representation.

Tether SHOULD interact with Rust strings through:

- byte pointers;
- explicit lengths;
- explicit encoding;
- opaque owned-string handles;
- explicit destruction functions.

### **10.2 Borrowed string data**

A Rust API may expose borrowed bytes:

```
#[unsafe(no_mangle)]
pub extern "C" fn engine_name(
    engine: *const Engine,
    output: *mut *const u8,
    length: *mut usize,
) -> i32 {
    // Return borrowed byte range.
    0
}
```

The interface MUST specify how long the returned bytes remain valid.

A pointer and length do not independently establish UTF-8 validity.

### **10.3 UTF-8 conversion**

Rust `str` represents valid UTF-8.

Tether MUST validate incoming byte sequences before treating them as UTF-8 text.

A Rust API receiving a byte buffer MUST NOT assume that arbitrary foreign bytes form valid UTF-8.

### **10.4 Owned strings**

Ownership transfer for strings SHOULD use an explicit foreign string handle with a matching destruction function.

A Tether `String` and Rust `String` MUST NOT be directly reinterpreted as one another.

## **11. Trait and interface interoperability**

Rust traits have no general stable foreign representation.

Tether MUST NOT attempt to exchange arbitrary Rust trait objects directly through the stable ABI.

### **11.1 Function-table interface**

Rust traits MAY be represented using an explicit C-compatible function table.

Example:

```
#[repr(C)]
pub struct DeviceInterface {
    pub context: *mut c_void,
    pub initialize: Option<
        extern "C" fn(*mut c_void) -> i32
    >,
    pub shutdown: Option<
        extern "C" fn(*mut c_void)
    >,
}
```

This provides an explicitly represented interface.

The function table MUST define:

- field order;
- optional function semantics;
- version compatibility;
- context pointer ownership;
- callback lifetime;
- thread-safety;
- destruction behavior.

### **11.2 Interface versioning**

Function tables SHOULD include an explicit ABI version and structure size.

For example:

```
#[repr(C)]
pub struct PluginInterface {
    pub abi_version: u32,
    pub structure_size: usize,
    pub context: *mut c_void,
    pub execute: Option<
        extern "C" fn(*mut c_void, u64) -> i32
    >,
}
```

This permits compatibility checks when interfaces evolve.

Unknown trailing fields MUST NOT be accessed by older implementations.

### **11.3 Dynamic dispatch**

Dynamic dispatch MAY be provided through function tables.

The compiler MUST NOT assume a Rust trait object's internal vtable is compatible with a Tether interface table.

## **12. Callbacks and reentrancy**

Rust and Tether MUST support callbacks in both directions.

### **12.1 Callback registration**

A callback registration operation MUST define:

- callback calling convention;
- callback parameters;
- context-pointer validity;
- ownership of callback state;
- permitted execution contexts;
- concurrency behavior;
- unregistration semantics.

### **12.2 Callback lifetime**

Unregistering a callback MUST establish whether outstanding callback invocations have completed.

Destroying callback state while foreign code can still invoke the callback is forbidden by the safe interface contract.

### **12.3 Reentrancy**

The implementation MUST account for synchronous and asynchronous callbacks.

A callback MAY be invoked:

- during registration;
- during an ordinary function call;
- from another thread;
- recursively;
- during shutdown;
- from a platform execution context.

Tether MUST NOT assume callbacks are always invoked on the thread that registered them.

### **12.4 Panic containment**

A panic originating in Rust callback code MUST NOT cross into Tether unless the boundary explicitly permits compatible unwinding.

A Tether panic originating in a callback invoked by Rust MUST likewise be contained according to the boundary contract.

## **13. Panic and unwinding interoperability**

TTH-009 defines Tether panic and termination semantics.

TTH-012 defines their interaction with Rust.

### **13.1 Default boundary behavior**

Stable FFI calls MUST NOT permit uncontrolled unwinding across the boundary.

The default contract is:

- Rust panics are contained within Rust;
- Tether panics are contained within Tether;
- errors are converted into explicit return values or status codes;
- unsupported unwinding terminates according to the configured failure policy.

Rust documents that non-unwinding ABI boundaries cannot be treated as general exception-propagation boundaries. A Rust panic crossing such a boundary causes a safe abort, while foreign exceptions entering Rust across an incompatible boundary are undefined behavior.&#x20;

[image](https://www.google.com/s2/favicons?domain=https://doc.rust-lang.org\&sz=32)

The Rustonomicon+1



### **13.2 Explicit unwind ABI**

Rust provides ABI variants such as `C-unwind` for interfaces that explicitly permit unwinding.

Tether MAY support compatible unwind interfaces as a separate capability.

Support MUST require:

- an explicitly selected ABI;
- compatible runtime support;
- compatible unwind implementation;
- defined cleanup semantics;
- defined panic classification;
- valid behavior across every intervening frame.

The compiler MUST NOT infer unwind compatibility from matching ABI names alone.

### **13.3 Panic conversion**

Rust wrappers SHOULD translate recoverable errors into explicit status codes or tagged error structures.

Where supported by the Rust panic strategy, a wrapper MAY contain unwinding panics and translate them into a boundary-local failure result.

However, aborting panic configurations cannot be treated as recoverable through such a wrapper.

### **13.4 Double panic**

If panic handling itself panics, the behavior MUST follow TTH-009's double-panic policy.

The boundary MUST NOT permit recursive cross-language unwinding.

## **14. Rust runtime interoperability**

Rust libraries may rely on runtime facilities beyond the ABI.

Tether MUST account for these dependencies before linking a Rust library into a system component.

### **14.1&#x20;**`core`

Rust's `core` library provides foundational language facilities without requiring the Rust standard library.

It includes facilities such as:

- fundamental types;
- `Option`;
- `Result`;
- core traits;
- low-level memory operations.

A Rust `no_std` crate does not automatically require the full Rust standard library.&#x20;

[image](https://www.google.com/s2/favicons?domain=https://doc.rust-lang.org\&sz=32)

Rust+1



### **14.2&#x20;**`alloc`

Rust's `alloc` library provides allocation-dependent facilities.

Integrating an `alloc`-using Rust component requires a compatible allocation configuration.

Tether MUST establish:

- allocator ownership;
- allocation failure policy;
- alignment support;
- deallocation behavior;
- concurrency requirements.

### **14.3&#x20;**`std`

A Rust library using `std` may depend on:

- operating-system services;
- thread support;
- synchronization primitives;
- environment facilities;
- file and network I/O;
- process services;
- panic and allocation behavior.

The Tether runtime integration MUST explicitly establish whether these services exist.

A library MUST NOT be declared compatible with a kernel or freestanding environment merely because its public functions use the C ABI.

### **14.4&#x20;**`no_std`**&#x20;binaries and panic handling**

Rust `no_std` environments may require an explicit panic handler and startup implementation because the ordinary standard-library startup and default panic handling are absent.&#x20;

[image](https://www.google.com/s2/favicons?domain=https://doc.rust-lang.org\&sz=32)

Rust+1



Tether MUST provide a defined integration mechanism for such Rust components.

### **14.5 Runtime initialization**

Rust libraries that require initialization MUST expose a defined initialization protocol.

Tether MUST NOT assume that:

- static initialization has already occurred;
- TLS is available;
- thread-local destructors can run;
- the Rust allocator has been initialized;
- panic handling is configured;
- runtime services are available during boot.

Initialization and shutdown requirements MUST be represented in the integration contract.

## **15. Concurrency and thread-safety interoperability**

Rust's `Send` and `Sync` traits describe important thread-safety properties within Rust.

They do not automatically create equivalent guarantees in Tether.

### **15.1&#x20;**`Send`

A Rust type implementing `Send` may be transferred between Rust execution contexts under its trait contract.

Tether MUST NOT infer that arbitrary foreign pointers are safe to transfer between threads.

A Rust API crossing into Tether SHOULD explicitly document whether a resource may be moved between execution contexts.

### **15.2&#x20;**`Sync`

A Rust type implementing `Sync` permits shared references to be used across threads under Rust's rules.

This does not eliminate Tether's need to validate:

- pointer lifetime;
- foreign mutation;
- synchronization protocol;
- object destruction;
- memory ordering.

### **15.3 Synchronization**

Shared memory accessed by Rust and Tether MUST obey a compatible synchronization protocol.

The protocol MUST define:

- atomic representation;
- memory ordering;
- ownership transitions;
- lock ownership;
- blocking behavior;
- reclamation;
- thread-affinity restrictions.

### **15.4 Rust atomics**

Rust atomic objects MUST NOT automatically be assumed layout-compatible with Tether atomic objects.

Cross-language atomic interoperability requires an explicitly validated representation and compatible memory semantics.

### **15.5 Task and thread integration**

Rust and Tether execution contexts MAY coexist.

However, the integration must define:

- who creates threads;
- who owns thread stacks;
- who initializes thread-local state;
- whether Rust threads may call Tether;
- whether Tether threads may enter Rust;
- how task termination is handled;
- how panic and cancellation interact.

## **16. Asynchronous Rust interoperability**

Rust asynchronous execution introduces additional state, pinning, polling, and cancellation semantics.

Tether MUST NOT treat an arbitrary Rust future as an ordinary ABI-compatible structure.

### **16.1 Futures**

A Rust `Future` MUST NOT cross the stable ABI directly.

Its implementation representation is compiler- and type-dependent.

### **16.2 Explicit task interface**

Asynchronous Rust functionality MAY be exposed through an opaque task interface.

Conceptual API:

```
extern "C" {
    fn rust_task_create() -> *mut RustTask;

    fn rust_task_poll(
        task: *mut RustTask,
        result: *mut TaskResult,
    ) -> i32;

    fn rust_task_cancel(
        task: *mut RustTask,
    ) -> i32;

    fn rust_task_destroy(
        task: *mut RustTask,
    );
}
```

This interface is illustrative.

It MUST define:

- task ownership;
- poll exclusivity;
- wakeup notification;
- executor integration;
- cancellation;
- destruction;
- execution-context compatibility;
- synchronization.

### **16.3 Pinning**

Rust's pinning model must be respected by any wrapper that stores or moves an asynchronous task.

Tether MUST NOT move a Rust future after its contract requires pinning.

### **16.4 Executor integration**

The language integration MUST NOT assume Rust and Tether share an executor.

A bridge SHOULD use explicit wakeup and polling interfaces rather than depending on private executor internals.

### **16.5 Cancellation**

Cancellation MUST obey TTH-008 and TTH-009.

Dropping or cancelling a task MUST NOT silently bypass foreign cleanup, invalidate active references, or destroy state while callbacks remain possible.

## **17. Linking and build integration**

Tether MUST support mixed Rust and Tether projects through established object and library formats.

### **17.1 Library forms**

Rust libraries MAY be consumed through supported static or dynamic linking formats.

The integration MUST define the target's requirements for:

- object format;
- symbol visibility;
- relocations;
- calling convention;
- runtime dependencies;
- library initialization;
- allocator configuration.

### **17.2 Cargo integration**

Tether SHOULD support consuming Rust projects built using Cargo.

This does not require Tether to adopt Cargo as its own package manager.

The build integration SHOULD consume explicit metadata describing:

- crate name;
- crate version;
- target triple;
- enabled features;
- library artifacts;
- linker dependencies;
- native dependencies;
- runtime requirements;
- panic strategy;
- exported symbols.

### **17.3 Toolchain compatibility manifest**

A Rust dependency SHOULD provide a machine-readable compatibility manifest.

Example:

```
[package]
name = "device-engine"
version = "1.0.0"

[rust]
edition = "2024"
abi = "C"
target = "x86_64-unknown-linux-gnu"
panic = "abort"

[interface]
abi_version = 1
header = "device_engine.h"

[runtime]
requires_std = false
requires_alloc = true
requires_tls = false
```

This is a proposed manifest structure, not an established Rust metadata format.

The compiler SHOULD validate manifest requirements against the active Tether target and execution profile.

### **17.4 Cross-language LTO**

Cross-language link-time optimization MAY be supported where the Rust and Tether toolchains use compatible intermediate representations and toolchain versions.

It MUST remain an optional optimization.

Correctness and ABI compatibility MUST NOT depend on LTO being enabled.

## **18. Binding generation and API discovery**

Tether SHOULD provide tooling for generating Rust bindings from Tether interfaces and consuming Rust interfaces.

### **18.1 Rust bindings from Tether**

Tether SHOULD generate Rust declarations for exported functions and structures.

Generated bindings MUST include:

- exact ABI;
- symbol names;
- primitive representations;
- aggregate layouts;
- nullable pointer contracts;
- ownership documentation;
- error conventions;
- callback definitions.

Example generated Rust declaration:

```
#[repr(C)]
pub struct TetherBuffer {
    pub data: *mut u8,
    pub length: usize,
}

unsafe extern "C" {
    pub fn tether_buffer_destroy(
        buffer: *mut TetherBuffer,
    );
}
```

### **18.2 Tether bindings from Rust**

Rust interfaces MAY be exposed to Tether through:

- generated C headers;
- explicit FFI declarations;
- machine-readable interface manifests;
- generated binding metadata.

Tether MUST NOT rely on parsing arbitrary Rust source as the sole authoritative method of discovering ABI contracts.

Rust macros, conditional compilation, generic APIs, and compiler-generated constructs make source-level inspection insufficient as a complete ABI description.

### **18.3 Binding validation**

Generated bindings MUST be validated against the actual compiled Rust artifacts.

Validation SHOULD include:

- symbol existence;
- layout compatibility;
- calling convention compatibility;
- argument and return compatibility;
- target compatibility;
- contract consistency.

### **18.4 ABI reports**

The toolchain SHOULD generate an ABI report that identifies:

- exported symbols;
- imported symbols;
- compatible and incompatible types;
- runtime dependencies;
- unresolved ownership contracts;
- required compiler versions;
- unsupported features.

## **19. Security and trust boundaries**

Rust interoperability does not automatically inherit Rust's memory-safety guarantees.

An interface may be implemented in Rust and still expose unsafe contracts to Tether.

Tether MUST treat Rust code as foreign code unless its specific guarantees have been established.

### **19.1 Unsafe Rust**

An unsafe Rust implementation may violate assumptions required by a Tether safe wrapper.

The wrapper MUST account for its external safety assumptions.

### **19.2 Safe Rust APIs**

A Rust function being callable from safe Rust code does not prove it is safe to expose through arbitrary foreign pointers.

Its Rust-side safety contract may depend on borrowing, aliasing, or lifetime restrictions that are no longer enforced by the Tether caller.

### **19.3 Dependency trust**

A Rust library's dependency graph SHOULD be included in the integration's trust analysis.

Relevant components include:

- library implementation;
- transitive dependencies;
- procedural macros affecting generated code;
- native libraries;
- runtime libraries;
- allocator;
- compiler and linker.

### **19.4 Supply-chain metadata**

The build system SHOULD record dependency versions and artifact identities.

This is particularly important for privileged components, kernel code, firmware, and trusted runtime libraries.

## **20. LLVM lowering requirements**

Tether owns the language-level interoperability contract.

LLVM handles target-specific lowering.

### **20.1 Calling conventions**

Tether MUST lower stable FFI declarations using the correct target ABI.

It MUST NOT silently substitute the native Tether calling convention.

### **20.2 Aggregate representation**

Aggregate arguments and return values MUST use the correct target ABI classification.

Matching field layouts do not necessarily establish matching calling conventions.

### **20.3 Pointer validity**

LLVM IR pointer types do not eliminate Tether's source-level provenance and lifetime requirements.

The frontend MUST retain and enforce those requirements.

### **20.4 Optimization**

LLVM optimization MUST preserve:

- ownership transitions;
- required destruction;
- callback behavior;
- foreign memory effects;
- atomic semantics;
- ABI compatibility;
- panic containment.

### **20.5 Attributes**

LLVM attributes such as `nonnull`, `noalias`, `dereferenceable`, `align`, and memory-effect attributes MUST only be emitted when justified by verified interface contracts.

Incorrect assumptions at an FFI boundary can produce invalid optimizations.

### **20.6 No competing backend**

Tether MUST NOT implement a separate Rust ABI optimizer or attempt to reproduce Rust compiler internals.

It should implement explicit frontend validation and lower compatible interfaces through LLVM.

## **21. Formal invariants**

| ID                 | Invariant                  | Requirement                                                            |
| ------------------ | -------------------------- | ---------------------------------------------------------------------- |
| `TTH-RUST-INV-001` | ABI Explicitness           | Every cross-language call uses an explicitly specified ABI             |
| `TTH-RUST-INV-002` | ABI Compatibility          | Both sides agree on machine-level calling conventions                  |
| `TTH-RUST-INV-003` | Layout Validity            | Exchanged structures satisfy representation requirements               |
| `TTH-RUST-INV-004` | Type Validity              | Foreign values satisfy the receiving language's validity rules         |
| `TTH-RUST-INV-005` | Rust ABI Isolation         | Native Rust ABI assumptions are never presented as stable guarantees   |
| `TTH-RUST-INV-006` | Ownership Explicitness     | Every transferred resource has a defined ownership model               |
| `TTH-RUST-INV-007` | Allocator Isolation        | Allocations are released through compatible allocator operations       |
| `TTH-RUST-INV-008` | Lifetime Preservation      | Foreign references cannot outlive their resources                      |
| `TTH-RUST-INV-009` | Destruction Correctness    | Owned resources are destroyed exactly once                             |
| `TTH-RUST-INV-010` | Opaque Type Integrity      | Foreign opaque objects are not accessed through unsupported layouts    |
| `TTH-RUST-INV-011` | Callback Lifetime          | Callbacks cannot access destroyed state                                |
| `TTH-RUST-INV-012` | Callback Context           | Callback execution obeys context restrictions                          |
| `TTH-RUST-INV-013` | Panic Containment          | Unsupported unwinding cannot cross language boundaries                 |
| `TTH-RUST-INV-014` | Error Preservation         | Foreign failures are converted without silent loss                     |
| `TTH-RUST-INV-015` | Runtime Compatibility      | Required runtime services are established before use                   |
| `TTH-RUST-INV-016` | Concurrency Compatibility  | Shared resources obey a valid synchronization protocol                 |
| `TTH-RUST-INV-017` | Async Ownership            | Foreign asynchronous tasks preserve ownership and pinning requirements |
| `TTH-RUST-INV-018` | Binding Correctness        | Generated bindings correspond to compiled interfaces                   |
| `TTH-RUST-INV-019` | Toolchain Accountability   | Required toolchain and target assumptions are recorded                 |
| `TTH-RUST-INV-020` | Backend Preservation       | LLVM lowering preserves all interface contracts                        |
| `TTH-RUST-INV-021` | Foreign Trust Transparency | Unverified Rust implementation behavior remains an explicit assumption |

## **22. Required testing**

The compiler, runtime, and binding tools MUST include tests covering:

| Test ID        | Test area                                              |
| -------------- | ------------------------------------------------------ |
| `TTH-RUST-001` | Rust function imports                                  |
| `TTH-RUST-002` | Tether function exports to Rust                        |
| `TTH-RUST-003` | Native Rust ABI rejection or compatibility enforcement |
| `TTH-RUST-004` | C ABI function compatibility                           |
| `TTH-RUST-005` | Primitive type compatibility                           |
| `TTH-RUST-006` | Pointer-sized integer compatibility                    |
| `TTH-RUST-007` | Boolean validity                                       |
| `TTH-RUST-008` | Character representation                               |
| `TTH-RUST-009` | Enum discriminant validation                           |
| `TTH-RUST-010` | `repr(C)` structure compatibility                      |
| `TTH-RUST-011` | Nested structure layout                                |
| `TTH-RUST-012` | `repr(transparent)` compatibility                      |
| `TTH-RUST-013` | Packed structure access                                |
| `TTH-RUST-014` | Union access validity                                  |
| `TTH-RUST-015` | Zero-sized type handling                               |
| `TTH-RUST-016` | Unsupported type rejection                             |
| `TTH-RUST-017` | Generic API wrapper generation                         |
| `TTH-RUST-018` | Symbol naming                                          |
| `TTH-RUST-019` | Function pointer compatibility                         |
| `TTH-RUST-020` | Opaque handle ownership                                |
| `TTH-RUST-021` | Ownership transfer                                     |
| `TTH-RUST-022` | Borrowed pointer lifetime                              |
| `TTH-RUST-023` | Cross-allocator rejection                              |
| `TTH-RUST-024` | Correct foreign destruction                            |
| `TTH-RUST-025` | String conversion                                      |
| `TTH-RUST-026` | UTF-8 validation                                       |
| `TTH-RUST-027` | Slice length validation                                |
| `TTH-RUST-028` | Function-table interoperability                        |
| `TTH-RUST-029` | Interface version negotiation                          |
| `TTH-RUST-030` | Callback registration                                  |
| `TTH-RUST-031` | Callback unregistration                                |
| `TTH-RUST-032` | Callback reentrancy                                    |
| `TTH-RUST-033` | Callback concurrency                                   |
| `TTH-RUST-034` | Rust panic containment                                 |
| `TTH-RUST-035` | Tether panic containment                               |
| `TTH-RUST-036` | Explicit unwind ABI                                    |
| `TTH-RUST-037` | Double-panic behavior                                  |
| `TTH-RUST-038` | `core`-only Rust integration                           |
| `TTH-RUST-039` | `alloc` integration                                    |
| `TTH-RUST-040` | Rust `std` runtime integration                         |
| `TTH-RUST-041` | Allocator compatibility                                |
| `TTH-RUST-042` | Thread initialization                                  |
| `TTH-RUST-043` | TLS compatibility                                      |
| `TTH-RUST-044` | Rust atomic interoperability                           |
| `TTH-RUST-045` | Mixed-language synchronization                         |
| `TTH-RUST-046` | Rust future opaque-handle integration                  |
| `TTH-RUST-047` | Async cancellation                                     |
| `TTH-RUST-048` | Pinning preservation                                   |
| `TTH-RUST-049` | Cargo dependency integration                           |
| `TTH-RUST-050` | Static and dynamic linking                             |
| `TTH-RUST-051` | Cross-compilation                                      |
| `TTH-RUST-052` | Generated Rust bindings                                |
| `TTH-RUST-053` | Generated Tether bindings                              |
| `TTH-RUST-054` | ABI report correctness                                 |
| `TTH-RUST-055` | LLVM ABI lowering                                      |
| `TTH-RUST-056` | LLVM attribute correctness                             |
| `TTH-RUST-057` | Optimization-level equivalence                         |
| `TTH-RUST-058` | Foreign unsafe implementation testing                  |
| `TTH-RUST-059` | Runtime dependency validation                          |
| `TTH-RUST-060` | Toolchain compatibility enforcement                    |

Differential tests SHOULD compile the same stable interface with Rust and Tether and compare:

- structure sizes;
- alignments;
- field offsets;
- function-call behavior;
- argument passing;
- return-value passing;
- symbol names;
- callback behavior.

Testing MUST cover both directions: Rust calling Tether and Tether calling Rust.

## **23. Open design questions**

These remain yours to resolve.

| ID               | Question                                                                                                                                             | Why it matters                                                          |
| ---------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------- | ----------------------------------------------------------------------- |
| `TTH-012-OQ-001` | Should Tether support only the stable C ABI for Rust interoperability, or provide a restricted Rust-native ABI mode?                                 | Determines how closely Tether can integrate with native Rust interfaces |
| `TTH-012-OQ-002` | Should native Rust ABI compatibility be supported only for exactly pinned compiler/toolchain configurations?                                         | Determines the compatibility and versioning burden                      |
| `TTH-012-OQ-003` | Should Tether directly import Rust metadata, or require generated FFI manifests and bindings?                                                        | Determines interface discovery and validation architecture              |
| `TTH-012-OQ-004` | Should Rust generic functions be exposed exclusively through concrete wrappers, or should Tether support controlled cross-language monomorphization? | Determines generic interoperability complexity                          |
| `TTH-012-OQ-005` | Should `repr(transparent)` receive first-class cross-language ABI support?                                                                           | Enables interoperable newtypes without exposing native layout           |
| `TTH-012-OQ-006` | Should Tether support a standardized opaque Rust object and destructor interface?                                                                    | Simplifies long-lived resource ownership                                |
| `TTH-012-OQ-007` | Should Rust and Tether be allowed to share a global allocator?                                                                                       | Affects allocation overhead, kernel integration, and ownership          |
| `TTH-012-OQ-008` | Should Rust `std` integration be supported in kernel and freestanding profiles?                                                                      | Determines runtime complexity and environmental assumptions             |
| `TTH-012-OQ-009` | Should Rust panic handling always be contained at the boundary, or should explicit cross-language unwinding be supported?                            | Affects cleanup, runtime compatibility, and failure semantics           |
| `TTH-012-OQ-010` | Should C-compatible function tables be the standardized bridge for Rust traits?                                                                      | Defines dynamic dispatch interoperability                               |
| `TTH-012-OQ-011` | Should async interoperability include a standardized task/executor bridge?                                                                           | Affects async runtime integration                                       |
| `TTH-012-OQ-012` | Should Rust `Send` and `Sync` properties be imported through machine-readable contracts?                                                             | Could reduce manual concurrency annotations                             |
| `TTH-012-OQ-013` | Should Rust libraries be permitted to access Tether-managed memory directly, or only through explicit borrowing interfaces?                          | Defines cross-language memory authority                                 |
| `TTH-012-OQ-014` | Should Cargo be integrated directly into Tether's build system or remain an external build dependency?                                               | Affects dependency management and reproducibility                       |
| `TTH-012-OQ-015` | Should cross-language LTO be supported as a first-class build mode?                                                                                  | Affects optimization opportunities and toolchain coupling               |
| `TTH-012-OQ-016` | Should generated bindings be treated as source code, compiler metadata, or both?                                                                     | Determines auditability and reproducibility                             |
| `TTH-012-OQ-017` | Should Tether support Rust procedural macros or compiler plugins as part of interoperability?                                                        | Expands the trusted build and code-generation boundary                  |
| `TTH-012-OQ-018` | Should Rust dependencies be subject to the same unsafe-operation accounting and verification requirements as native Tether dependencies?             | Determines the TCB and security model                                   |

## **24. Completion criteria**

TTH-012 is ready for implementation planning when:

- supported Rust interoperability modes are finalized;
- ABI compatibility guarantees are explicit;
- supported Rust type representations are enumerated;
- unsupported native Rust layouts are rejected;
- ownership and allocator boundaries are established;
- callback and function-table contracts are defined;
- panic and unwinding integration is specified;
- Rust runtime profiles are defined;
- concurrency and asynchronous integration rules are complete;
- binding-generation architecture is established;
- build and toolchain compatibility requirements are specified;
- all foreign assumptions are represented in the verification model.

**Architectural consequence:** Tether can achieve substantial Rust interoperability without implementing Rust's entire type system or depending on Rust's internal compiler ABI. A deliberately designed FFI boundary provides a much smaller compatibility and verification problem.


# TTH-013: Modules, Packages, Crates, and Compilation Units

**Specification ID:** `TTH-013`  
**Title:** Modules, Packages, Crates, and Compilation Units  
**Status:** Proposed, awaiting design-question resolution  
**Dependencies:** TTH-001 through TTH-012  
**Primary concern:** Define how Tether organizes source code, establishes namespaces and visibility boundaries, manages dependencies, and transforms projects into independently compiled and linked artifacts.

---

## 1. Design objectives

Tether requires a project and compilation architecture capable of supporting:

- small freestanding programs;
- operating-system kernels;
- embedded firmware;
- reusable systems libraries;
- large multi-package software projects;
- mixed-language Rust, C, and Tether projects;
- independently compiled libraries;
- cross-compilation;
- incremental development;
- reproducible production builds;
- formal verification and auditable dependency boundaries.

The architecture MUST distinguish source organization from dependency management and compiler execution.

A module hierarchy, package dependency graph, and compiler compilation graph are related, but they are not interchangeable.

Tether MUST provide:

1. Explicit module declarations and deterministic module resolution.
2. Strict and predictable visibility rules.
3. Explicit import and re-export behavior.
4. A formal distinction between modules, packages, crates, and compilation units.
5. Multiple compilation targets within a package.
6. Explicit dependency declarations and dependency resolution.
7. Reproducible dependency and build metadata.
8. Workspace support for coordinated multi-package projects.
9. Deterministic conditional compilation.
10. Incremental compilation with correct dependency invalidation.
11. Explicit interfaces for separately compiled libraries.
12. Integration with LLVM without creating a competing optimization pipeline.
13. Compatibility with the FFI rules in TTH-011 and TTH-012.
14. A build model suitable for freestanding and privileged software.

**Fundamental principle:** Source organization, dependency organization, and compilation organization MUST have distinct semantics and independently verifiable rules.

## 2. Terminology

The following terms have distinct meanings.

| Term | Definition |
|---|---|
| Module | A source-level namespace and organization boundary |
| Package | A distributable and versioned collection of source code, metadata, and build configuration |
| Crate | A compiler-level source unit with a defined root and namespace boundary |
| Compilation unit | A specific compilation instance of a crate under a particular target and configuration |
| Workspace | A coordinated collection of packages |
| Target | A buildable output declared by a package |
| Artifact | An output produced by compilation or linking |
| Dependency | A declared relationship between packages or compilation targets |
| Interface metadata | Compiler-generated information describing an independently consumable crate interface |
| Build configuration | The explicit collection of options determining how a compilation unit is built |

### 2.1 Module

A module organizes declarations into a namespace.

Modules determine:

- hierarchical naming;
- item visibility;
- import scopes;
- source organization;
- local declaration boundaries.

A module does not automatically create an independently linked binary or library.

### 2.2 Package

A package is the unit of distribution and dependency management.

A package has a manifest identifying its name, version, targets, dependencies, and relevant build configuration.

A package MAY contain multiple crates.

### 2.3 Crate

A crate is the primary language-level compilation boundary.

A crate has:

- one root source file;
- one module hierarchy;
- one crate-level namespace boundary;
- a set of declared external dependencies;
- a defined compilation target and configuration.

A library crate and a binary crate are distinct crate instances, even when they originate from the same package.

### 2.4 Compilation unit

A compilation unit is a particular build instance of a crate.

Its identity depends on relevant build inputs, including:

- crate source;
- dependency interfaces;
- compiler version;
- target triple;
- target features;
- conditional compilation configuration;
- enabled package features;
- compilation profile;
- relevant compiler options.

The same crate may produce multiple compilation units for different architectures, profiles, or feature configurations.

### 2.5 Artifact

An artifact is a concrete build output.

Possible artifact classes include:

- LLVM IR;
- object files;
- static libraries;
- shared libraries;
- executables;
- generated interface metadata;
- generated bindings;
- debug information;
- verification reports.

The exact artifact taxonomy remains subject to the build-system design.

---

## 3. Architectural hierarchy

The proposed project organization is:

```text
Workspace
│
├── Package A
│   ├── Manifest
│   ├── Library target
│   │   └── Crate A
│   │       ├── Root module
│   │       ├── Child modules
│   │       └── Nested modules
│   │
│   ├── Binary target
│   │   └── Crate B
│   │
│   └── Dependencies
│
├── Package B
│   ├── Manifest
│   └── Library target
│       └── Crate C
│
└── Package C
    ├── Manifest
    └── Binary target
        └── Crate D
```

The compilation system derives a dependency graph from these declarations.

```text
Source modules
      │
      ▼
Module hierarchy
      │
      ▼
Crate
      │
      ▼
Compilation unit
      │
      ▼
LLVM IR
      │
      ▼
LLVM optimization and code generation
      │
      ▼
Object artifacts
      │
      ▼
Linking
      │
      ▼
Final artifact
```

Tether MUST preserve the distinction between the source-level module graph and the crate-level dependency graph.

Modules inside a crate may reference one another according to name-resolution and type-system rules. They do not necessarily need to compile in a simple topological order.

Crate dependencies, by contrast, participate in compilation and linking dependency resolution.

---

## 4. Source file and module organization

### 4.1 Crate root

Every crate MUST have an explicitly identified root source file.

The root establishes:

- the crate's root module;
- top-level declarations;
- child module declarations;
- crate-wide attributes;
- crate-level imports;
- crate-level visibility.

Example:

```rust
// src/lib.tth

pub mod memory;
pub mod allocator;
pub mod scheduler;

mod internal;
mod initialization;
```

The root module is not interchangeable with the package manifest or workspace root.

### 4.2 Module declarations

A module is declared explicitly.

```rust
pub mod memory;
```

This declares a child module named `memory` and associates it with a source module according to the module-resolution rules.

An inline module MAY be declared directly:

```rust
pub mod memory {
    pub struct Region {
        base: usize,
        length: usize,
    }
}
```

Both forms MUST have identical module semantics.

Their difference is source organization, not visibility or ownership.

### 4.3 Nested modules

Modules MAY contain nested modules.

```rust
pub mod memory {
    pub mod virtual_memory {
        pub fn map_page() {
            // Implementation
        }
    }
}
```

The resulting path is:

```rust
crate::memory::virtual_memory::map_page
```

A module's descendants belong to the same crate unless explicitly declared as an external dependency through a separate language mechanism.

### 4.4 Module file mapping

The module resolver MUST provide deterministic rules for mapping module declarations to source files.

A proposed conventional layout is:

```text
src/
├── lib.tth
├── memory.tth
├── allocator.tth
└── scheduler/
    ├── mod.tth
    ├── task.tth
    └── queue.tth
```

The exact mapping between declarations and file paths MUST be unambiguous.

Two different files MUST NOT silently resolve to the same module identity.

The compiler MUST report ambiguity rather than selecting a source file based on filesystem enumeration order.

### 4.5 Explicit file paths

A module MAY require a nonstandard file location.

Whether Tether permits explicit path attributes, such as a Rust-style `#[path = "..."]`, is a separate design question.

Any supported path mechanism MUST validate:

- the resolved path;
- package-root restrictions;
- duplicate module identities;
- path traversal;
- symlink behavior;
- reproducibility.

### 4.6 File inclusion

Textual inclusion and semantic module declaration MUST be treated as different operations.

A textual inclusion mechanism, if supported, MUST NOT silently create a new module or independent compilation boundary.

Its effects on source maps, diagnostics, macro expansion, and module identity MUST be defined.

---

## 5. Module namespaces and name resolution

### 5.1 Namespaces

Tether MUST define how declarations occupy namespaces.

Candidate namespace categories include:

- type namespace;
- value namespace;
- module namespace;
- macro namespace;
- attribute namespace.

The language MUST specify whether these namespaces are separate or unified, and how collisions are detected.

### 5.2 Fully qualified names

Every declared item MUST have a deterministically resolvable canonical path.

Example:

```rust
crate::memory::Region
crate::scheduler::Task
crate::allocator::allocate
```

A canonical path identifies the declaration independently of local import aliases.

### 5.3 Relative paths

The proposed path vocabulary includes:

| Prefix | Meaning |
|---|---|
| `crate::` | Current crate root |
| `self::` | Current module |
| `super::` | Parent module |
| Unqualified path | Resolved through the applicable local scope rules |

The precise lookup precedence and treatment of shadowing MUST be specified.

### 5.4 Name resolution

Name resolution MUST be deterministic.

The compiler MUST NOT depend on:

- source-file enumeration order;
- directory listing order;
- nondeterministic dependency discovery;
- linker symbol ordering;
- host environment variables not declared as build inputs.

Unresolved names, ambiguous paths, and conflicting imports MUST produce compiler diagnostics.

### 5.5 Circular references

The existence of cyclic references between declarations MUST NOT automatically imply a circular compilation dependency.

For example, two modules may refer to types declared in one another.

The compiler MUST distinguish:

1. declaration dependencies;
2. type dependencies;
3. value dependencies;
4. initialization dependencies;
5. external crate dependencies.

Whether specific kinds of cycles are legal depends on the relevant language semantics.

### 5.6 Declaration order

Tether MUST define whether declaration order affects name visibility or item availability.

The language MUST NOT permit behavior that changes unpredictably based on source-file compilation order.

---

## 6. Imports and re-exports

### 6.1 Explicit imports

Items MAY be brought into scope using explicit imports.

```rust
use crate::memory::Region;
use crate::scheduler::Task;
```

Imports introduce names into the applicable namespace.

They MUST NOT create ownership transfers or modify the imported declaration.

### 6.2 Renamed imports

Aliases MAY be used to avoid naming conflicts.

```rust
use crate::memory::Region as MemoryRegion;
```

The alias affects local name resolution only.

It does not create a new type or declaration.

### 6.3 Grouped imports

Grouped import syntax MAY be supported.

```rust
use crate::memory::{
    Region,
    Mapping,
    Permissions,
};
```

Grouped imports MUST have the same semantics as equivalent individual declarations.

### 6.4 Glob imports

Whether Tether supports wildcard imports such as:

```rust
use crate::memory::*;
```

remains open.

If supported, the compiler MUST define:

- imported namespaces;
- visibility requirements;
- collision behavior;
- interaction with future declarations;
- ambiguity diagnostics.

### 6.5 Re-exports

A module MAY expose an item from another module through re-exporting.

```rust
pub use crate::memory::Region;
```

Re-exports MUST preserve the identity and type of the original declaration.

They MUST NOT create a second independent definition.

### 6.6 Import visibility

An import's visibility MUST be distinct from the visibility of the declaration itself.

Importing a private item MUST NOT make it publicly accessible.

Re-exporting an item MUST be subject to the item's original visibility and the visibility rules of the re-exporting module.

### 6.7 Import cycles

The compiler MUST define how cyclic import relationships are resolved.

An import cycle MUST NOT produce ambiguous name resolution or depend on arbitrary module visitation order.

---

## 7. Visibility and encapsulation

Tether MUST provide explicit declaration visibility.

The visibility system integrates with TTH-001, TTH-003, TTH-004, and TTH-010.

### 7.1 Private visibility

Private declarations are inaccessible outside their permitted module scope.

Proposed syntax:

```rust
struct InternalNode {
    value: u64,
}

fn internal_operation() {
}
```

Private visibility MUST be enforced by the compiler, not merely by generated symbol visibility.

### 7.2 Public visibility

Public declarations form part of the module's externally accessible interface.

```rust
pub struct MemoryRegion {
    pub base: usize,
    pub length: usize,
}
```

Public visibility does not automatically make every nested type or field public.

The compiler MUST validate accessibility throughout public signatures.

### 7.3 Crate-level visibility

A declaration MAY be accessible throughout its defining crate without becoming part of the external interface.

Candidate syntax:

```rust
pub(crate) struct InternalAllocator;
```

Its exact semantics MUST be defined relative to the crate boundary, not the package boundary.

### 7.4 Parent-module visibility

A restricted visibility mechanism MAY allow declarations to be visible to parent modules or a specified ancestor module.

Candidate syntax:

```rust
pub(super) fn helper();
```

The complete set of supported restricted visibility forms remains open.

### 7.5 Field visibility

Struct fields and enum-related declarations MUST have independently specified visibility rules.

Publicly exposing a structure MUST NOT automatically expose every field.

### 7.6 Visibility validation

The compiler MUST reject:

- inaccessible imports;
- illegal re-exports;
- public signatures containing inaccessible types;
- invalid restricted visibility paths;
- declarations that leak private implementation details through unsupported mechanisms.

### 7.7 Visibility is not a security boundary

Language visibility controls source-level access.

It MUST NOT be treated as:

- a memory protection boundary;
- a privilege boundary;
- an isolation mechanism;
- a substitute for capability enforcement.

Security-sensitive access restrictions remain governed by TTH-005, TTH-007, and TTH-010.

---

## 8. Crate organization

### 8.1 Crate root requirements

A crate MUST have:

- a unique crate identity within its compilation environment;
- a root source file;
- a defined crate kind;
- an explicit compilation configuration;
- declared dependencies;
- a target specification.

### 8.2 Proposed crate kinds

The following crate kinds are candidates:

| Crate kind | Purpose |
|---|---|
| Library | Reusable compiled implementation and interface |
| Binary | Executable program |
| Test | Test harness or test compilation unit |
| Example | Standalone example program |
| Benchmark | Benchmark executable |
| Integration test | External-facing test of a library interface |
| Procedural macro | Compile-time code-generation component |
| Compiler plugin | Compiler extension, if supported |
| Build tool | Build-time executable |

The exact target taxonomy and whether all these are first-class crate kinds remain open.

### 8.3 Multiple crates in one package

A package MAY contain multiple crate roots.

For example:

```text
kernel/
├── Tether.toml
├── src/
│   └── lib.tth
├── bin/
│   └── boot.tth
└── tests/
    └── memory_test.tth
```

A library crate and executable crate may share package-level dependencies but have different compilation-unit identities.

### 8.4 Crate identity

Crate identity MUST NOT be determined solely by source directory name.

It SHOULD account for explicit crate metadata and relevant compilation configuration.

The compiler MUST distinguish two instances of the same crate compiled for different targets or incompatible configurations.

### 8.5 Crate boundaries

A crate boundary establishes:

- an independent module root;
- crate-level visibility;
- a compilation boundary;
- an interface boundary for dependent crates;
- a dependency relationship with other crates.

The exact interaction between crate identity and package features MUST be defined.

---

## 9. Package structure and manifest

### 9.1 Package manifest

Every package MUST have a machine-readable manifest.

The manifest identifies the package and declares its build-relevant metadata.

A package manifest SHOULD describe:

- package name;
- package version;
- language edition;
- source roots;
- target declarations;
- dependencies;
- feature declarations;
- target requirements;
- relevant build configuration;
- licensing and distribution metadata.

The exact manifest filename, syntax, and schema remain open.

### 9.2 Illustrative manifest

The following is a proposed example, not a finalized manifest specification.

```toml
[package]
name = "kernel-memory"
version = "1.0.0"
edition = "1"

[lib]
path = "src/lib.tth"

[[bin]]
name = "memory-test"
path = "src/bin/memory_test.tth"

[dependencies]
kernel-core = "1.0"

[features]
default = []
debug-validation = []

[target.x86_64-unknown-none]
required-features = []
```

Manifest configuration MUST be explicit and validated.

### 9.3 Package identity

A package identity SHOULD include:

- canonical package name;
- version;
- source identity;
- integrity information;
- relevant package metadata.

Two packages with identical display names but different identities MUST NOT be silently treated as the same dependency.

### 9.4 Package versioning

The package system MUST define version compatibility rules.

This includes:

- exact versions;
- version ranges;
- prerelease versions;
- development versions;
- incompatible updates;
- dependency replacement;
- source overrides.

The package system MUST make the resolved dependency graph inspectable.

### 9.5 Package contents

The package format MUST define which files participate in a package.

It MUST distinguish:

- source files;
- manifests;
- lockfiles;
- generated source;
- build scripts;
- build tools;
- documentation;
- tests;
- excluded files;
- cached artifacts.

The compiler MUST NOT silently compile arbitrary files discovered inside a package directory.

---

## 10. Dependency management

### 10.1 Dependency declaration

Dependencies MUST be declared explicitly.

A dependency relationship MUST identify the package and the constraints under which it may be selected.

The compiler MUST NOT silently discover and link arbitrary host-installed libraries.

### 10.2 Dependency graph

The package manager MUST construct a dependency graph from declared requirements.

Each dependency edge SHOULD retain:

- requested package identity;
- selected package identity;
- selected version;
- source location;
- integrity information;
- applicable feature configuration;
- target restrictions.

### 10.3 Dependency cycles

The dependency resolver MUST detect dependency cycles.

Whether cyclic package dependencies are prohibited universally or permitted under constrained compilation rules remains open.

A cycle MUST NOT cause nondeterministic build order or ambiguous interface resolution.

### 10.4 Dependency versions

The resolver MUST make version selection deterministic for a fixed set of inputs.

The same declared dependency requirements and lockfile MUST NOT silently resolve to different package versions.

### 10.5 Lockfiles

The package system SHOULD support a lockfile that records exact resolved dependencies.

The lockfile SHOULD record:

- package identity;
- exact version;
- source identity;
- artifact or source integrity hash;
- dependency relationships;
- relevant feature selections;
- target-dependent resolution where applicable.

### 10.6 Dependency updates

Updating dependencies MUST be an explicit operation.

Ordinary production builds MUST NOT silently update dependency versions.

### 10.7 Dependency overrides

The package system MAY support dependency replacement for:

- local development;
- testing;
- vendor integration;
- security patches;
- platform-specific implementations.

Overrides MUST be visible in build metadata.

### 10.8 Dependency classes

The package system SHOULD distinguish dependency classes.

Candidate classes include:

- normal dependencies;
- development-only dependencies;
- build-time dependencies;
- compiler-extension dependencies;
- optional dependencies;
- platform-specific dependencies;
- runtime-provided dependencies.

Their exact semantics and names remain open.

---

## 11. Workspaces

### 11.1 Workspace definition

A workspace is a coordinated collection of packages.

A workspace MAY contain:

- a kernel;
- architecture-specific libraries;
- memory-management packages;
- device drivers;
- runtime components;
- testing packages;
- user-space libraries;
- tools.

### 11.2 Workspace manifest

A workspace manifest SHOULD identify member packages and shared configuration.

Example:

```toml
[workspace]
members = [
    "kernel",
    "memory",
    "scheduler",
    "drivers",
    "runtime",
]

[workspace.dependencies]
kernel-core = { path = "kernel" }
```

The exact syntax is provisional.

### 11.3 Shared dependency management

Workspace packages MAY share dependency declarations and lockfile resolution.

The workspace MUST preserve each package's independent identity and visibility boundary.

### 11.4 Workspace-wide builds

The build system SHOULD support:

- building all workspace targets;
- building a selected package;
- building a selected crate;
- building a selected target;
- testing one package;
- testing the workspace;
- generating workspace-wide dependency reports.

### 11.5 Workspace boundaries

A workspace MUST NOT automatically merge package namespaces.

Two packages in the same workspace remain separate package and crate identities.

Workspace membership MUST NOT grant access to private declarations.

---

## 12. Conditional compilation and configuration

### 12.1 Purpose

Conditional compilation permits source code to vary based on explicit build configuration.

Tether MUST distinguish compile-time configuration from runtime branching.

### 12.2 Configuration inputs

Potential configuration dimensions include:

- target architecture;
- target operating system;
- target ABI;
- pointer width;
- endianness;
- available target features;
- compilation profile;
- explicitly enabled package features;
- compiler configuration;
- freestanding or hosted execution profile.

### 12.3 Conditional declarations

Rust-style conditional attributes are a candidate syntax.

```rust
#[cfg(target_arch = "x86_64")]
pub mod x86_64;

#[cfg(target_arch = "aarch64")]
pub mod aarch64;
```

The compiler MUST determine configuration before compiling the affected declarations.

Disabled declarations MUST NOT produce active module declarations, imports, or symbols.

### 12.4 Feature configuration

Features MAY control optional package capabilities.

```rust
#[cfg(feature = "debug-validation")]
mod validation;
```

The package manager MUST define how features propagate through dependencies.

Feature selection MUST be explicit in the compilation configuration.

### 12.5 Configuration determinism

A compilation MUST record every configuration value that affects its output.

Configuration MUST NOT depend on undeclared environmental state.

### 12.6 Invalid configurations

The compiler MUST provide diagnostics for:

- mutually incompatible configurations;
- missing required features;
- unavailable target capabilities;
- unsupported architecture combinations;
- unresolved conditional module paths.

### 12.7 Configuration explosion

The build system SHOULD provide tooling to identify the number of distinct compilation configurations generated by feature and target combinations.

The design MUST account for the possibility that combinatorial feature selection causes excessive compilation-unit counts.

---

## 13. Interface metadata and separate compilation

### 13.1 Crate interface

A separately compiled crate MUST expose sufficient metadata for dependent crates to type-check and compile against its public interface.

The interface MUST describe all information necessary for correct use.

Candidate contents include:

- public declarations;
- type representations;
- generic constraints;
- function signatures;
- effect declarations;
- ownership and lifetime contracts;
- visibility;
- attributes affecting ABI or code generation;
- required target capabilities;
- relevant verification metadata.

### 13.2 Interface metadata artifact

Tether SHOULD produce an interface metadata artifact for each library compilation unit.

A provisional artifact name is **TMI (Tether Module Interface)**.

TMI is compiler metadata, not LLVM IR and not a replacement for the source-level type system.

Its format MUST be versioned.

### 13.3 Interface validation

The compiler MUST validate TMI before using it as a dependency interface.

Validation SHOULD cover:

- format version;
- crate identity;
- target compatibility;
- compiler compatibility;
- interface integrity;
- dependency references;
- required language features;
- ABI requirements.

### 13.4 Interface and implementation separation

A dependent crate SHOULD be able to compile against a valid crate interface without requiring access to every private implementation source file.

The build system MUST distinguish interface dependencies from implementation and linking dependencies.

### 13.5 Interface stability

Changes to private implementation details SHOULD NOT invalidate dependent crates when those changes do not affect their required interface or generated code.

Changes to public declarations MUST invalidate any compilation results that depend on the changed interface.

### 13.6 Generic declarations

Generic functions and types may require implementation information during downstream compilation.

The compiler MUST define whether generic bodies are:

- embedded in interface metadata;
- made available through source or intermediate representation;
- compiled through explicit specializations;
- handled through another mechanism.

The selected mechanism MUST preserve type checking and correct code generation.

### 13.7 Interface verification

Where a crate exposes formal contracts or proof metadata under TTH-006, the interface artifact SHOULD include the relevant verification obligations and assumptions.

A dependent crate MUST NOT treat an interface's claimed proof status as trustworthy without satisfying the applicable verification rules.

---

## 14. Compilation model

### 14.1 Compilation inputs

A compilation unit is determined by a complete set of declared inputs.

These include:

- root source;
- reachable module sources;
- package metadata;
- dependency interfaces;
- target specification;
- compiler configuration;
- language edition;
- enabled features;
- relevant compiler options;
- generated source and metadata;
- applicable build-time outputs.

Undeclared inputs MUST NOT influence a reproducible compilation.

### 14.2 Compilation stages

The proposed pipeline is:

1. Manifest and target resolution.
2. Dependency resolution.
3. Conditional compilation configuration.
4. Module discovery.
5. Lexical and syntactic analysis.
6. Name resolution.
7. Type checking.
8. Ownership, borrowing, and lifetime checking.
9. Effect and execution-context checking.
10. Safety and verification analysis.
11. Typed frontend representation generation.
12. LLVM IR lowering.
13. LLVM IR verification.
14. LLVM optimization.
15. Machine-code generation.
16. Object artifact production.
17. Linking.

The exact internal representation stages are implementation details except where they affect language guarantees or separate-compilation contracts.

### 14.3 Compilation order

The build system MUST derive compilation order from explicit dependency relationships.

It MUST NOT use filesystem enumeration or source discovery order as a dependency-resolution mechanism.

### 14.4 Module compilation

Modules belong to a crate's semantic compilation context.

The compiler MAY internally parse, analyze, cache, or lower modules separately.

However, internal module processing MUST preserve the crate's language semantics.

### 14.5 Crate compilation

A crate compilation MUST produce results associated with its precise target and configuration.

The compiler MUST NOT reuse incompatible compilation outputs across:

- target triples;
- ABI settings;
- feature selections;
- compiler versions;
- relevant safety configurations;
- incompatible dependency interfaces.

### 14.6 Linking

The linker combines compatible object and library artifacts.

The linker MUST receive sufficient metadata to detect incompatible artifacts where supported.

Tether's source-level safety guarantees MUST NOT depend solely on linker success.

---

## 15. Incremental compilation

### 15.1 Objective

Incremental compilation SHOULD avoid repeating work that is unaffected by a source or dependency change.

It MUST NOT compromise correctness.

### 15.2 Dependency tracking

The compiler SHOULD track dependencies between:

- source files;
- modules;
- declarations;
- public interfaces;
- private implementation bodies;
- generated files;
- crate interfaces;
- LLVM IR artifacts;
- object files;
- final linked artifacts.

### 15.3 Change invalidation

A source change MUST invalidate all compilation results that depend semantically or operationally on the changed input.

It SHOULD avoid invalidating unrelated compilation results.

### 15.4 Public interface changes

A public interface change MUST invalidate dependent results that consume the changed interface.

Private implementation changes SHOULD NOT invalidate external dependents unless the implementation is embedded, inlined, specialized, or otherwise consumed during downstream compilation.

### 15.5 Content-addressed compilation

The build system MAY use content-addressed compilation artifacts.

An artifact key MUST account for all relevant inputs.

A cache hit MUST NOT be accepted when the artifact's compilation assumptions differ from those of the current build.

### 15.6 Compiler cache integrity

Cached artifacts MUST be validated against their metadata.

Corrupted, incomplete, incompatible, or untrusted cache entries MUST be rejected.

### 15.7 Parallel compilation

Independent compilation work MAY execute concurrently.

Parallel compilation MUST preserve deterministic diagnostics and final artifact semantics.

Race-free build execution is mandatory.

### 15.8 Incremental correctness

An incremental build MUST be semantically equivalent to a clean build with the same effective inputs.

The compiler MUST support differential testing between clean and incremental builds.

---

## 16. Build scripts and compile-time code generation

### 16.1 General model

Packages may require generated source or metadata before ordinary compilation.

Potential sources include:

- interface generators;
- hardware-description tools;
- linker-script generators;
- binding generators;
- resource embedding;
- code-generation tools;
- procedural macros;
- custom build scripts.

These mechanisms can execute code during compilation and therefore introduce additional trust and reproducibility concerns.

### 16.2 Generated files

Generated source MUST have explicit provenance.

The build system MUST track:

- generator identity;
- generator version;
- input files;
- configuration;
- output files;
- relevant environment;
- generated artifact hashes.

Generated files MUST NOT silently overwrite ordinary handwritten source.

### 16.3 Build-time execution

Any build-time executable MUST have an explicitly defined execution environment and dependency set.

Build-time execution MUST NOT implicitly inherit unrestricted access to the host environment.

The exact sandboxing and capability model remains open.

### 16.4 Procedural macros

Procedural macros, if supported, MUST be treated as compile-time code execution rather than ordinary declarative syntax.

Their expansion behavior, trust boundary, determinism, dependency handling, and diagnostic model require separate specification.

### 16.5 Build scripts

The design MUST distinguish declarative build configuration from arbitrary executable build scripts.

The compiler MUST be able to identify which packages execute code during the build process.

---

## 17. Standard library and core package organization

### 17.1 Standard library organization

The standard library SHOULD be divided into independently identifiable packages or crates where doing so improves dependency control and target compatibility.

Potential components include:

- core language support;
- allocation;
- collections;
- synchronization;
- concurrency;
- memory management;
- hardware access;
- I/O;
- filesystem;
- networking;
- diagnostics;
- runtime services.

### 17.2 Freestanding support

A freestanding build MUST be able to avoid unsupported runtime dependencies.

The compiler and package manager MUST provide a way to identify transitive dependencies on:

- operating-system facilities;
- dynamic allocation;
- threading;
- TLS;
- unwinding;
- hosted I/O;
- process services.

### 17.3 Kernel profiles

Kernel-oriented projects SHOULD be able to depend on a restricted package set.

A package's required effects, runtime capabilities, target features, and unsafe surface SHOULD be available for inspection.

### 17.4 Standard library versioning

Standard-library compatibility MUST be defined independently of package source organization.

A compiler MUST NOT silently combine incompatible core library interfaces.

---

## 18. Linking and artifact organization

### 18.1 Artifact classes

The build system SHOULD distinguish:

- intermediate LLVM IR;
- target object files;
- static archives;
- shared libraries;
- executable files;
- debug artifacts;
- interface metadata;
- generated binding files.

### 18.2 Static and dynamic linking

Packages and crate targets MAY generate statically or dynamically linked artifacts where supported by the target platform.

The build system MUST record linking requirements.

### 18.3 Link dependencies

The linker dependency graph MUST account for:

- object files;
- static libraries;
- shared libraries;
- runtime components;
- foreign libraries;
- linker scripts;
- target-specific startup objects.

### 18.4 Symbol conflicts

Conflicting externally visible symbols MUST be diagnosed or handled according to an explicit symbol-resolution contract.

The compiler MUST distinguish source-level name collisions from linker-level symbol collisions.

### 18.5 Link-time optimization

Link-time optimization MAY be enabled through LLVM.

LTO MUST NOT alter Tether's ownership, effects, ABI, or safety semantics.

Tether MUST NOT create a second optimization framework in order to manage crate boundaries.

### 18.6 Linker scripts

Kernel and embedded builds commonly require explicit linker scripts.

The build system SHOULD support target-specific linker inputs, with declared provenance and deterministic ordering.

---

## 19. Cross-language package dependencies

Packages may contain or consume artifacts produced by languages other than Tether.

The package and compilation systems MUST distinguish language identity from artifact identity.

### 19.1 C dependencies

C dependencies MUST comply with TTH-011.

The build graph SHOULD track:

- C source inputs;
- C compiler version;
- compiler options;
- target ABI;
- header dependencies;
- generated headers;
- native libraries.

### 19.2 Rust dependencies

Rust dependencies MUST comply with TTH-012.

The build graph SHOULD track:

- Rust toolchain identity;
- Cargo metadata where applicable;
- enabled features;
- target triple;
- panic strategy;
- runtime requirements;
- ABI artifacts;
- native dependencies.

### 19.3 Foreign artifact validation

Foreign artifacts MUST identify their target compatibility.

Tether MUST NOT assume that a foreign artifact is compatible merely because the linker accepts its object format.

### 19.4 Mixed-language dependency graph

A mixed-language project SHOULD have one inspectable overall build graph while preserving language-specific compilation and runtime semantics.

---

## 20. Reproducible builds

### 20.1 Build identity

A production build SHOULD be reproducible from a complete, recorded set of inputs.

Its identity SHOULD include:

- source content;
- package manifests;
- dependency lockfile;
- dependency source hashes;
- compiler and linker identities;
- target triple;
- target configuration;
- feature selection;
- generated input hashes;
- relevant environment configuration.

### 20.2 Undeclared host state

The build system MUST NOT silently depend on undeclared host state.

Examples include:

- arbitrary environment variables;
- host-installed libraries;
- untracked configuration files;
- network responses;
- filesystem enumeration order;
- local compiler settings;
- undeclared tool versions.

### 20.3 Network access

Ordinary compilation SHOULD be separable from network-based dependency retrieval.

A production build using an existing dependency lockfile SHOULD be capable of running without network access, provided all required inputs are available locally.

### 20.4 Reproducibility reports

The build system SHOULD generate a report describing:

- resolved dependency graph;
- source identities;
- compiler and linker versions;
- build configuration;
- generated artifacts;
- environment assumptions;
- reproducibility limitations.

### 20.5 Deterministic artifact generation

The build system SHOULD produce deterministic artifacts when all relevant inputs and toolchain behavior permit it.

Timestamps, random identifiers, directory traversal order, and host-specific paths MUST NOT introduce uncontrolled nondeterminism.

---

## 21. Security and dependency trust

### 21.1 Package trust

A package is not trusted merely because it is part of a workspace or dependency graph.

Trust MUST be evaluated independently of source organization.

### 21.2 Dependency visibility

The package manager SHOULD provide a complete transitive dependency report.

The report SHOULD include:

- direct and transitive dependencies;
- dependency versions;
- source origins;
- native components;
- build-time executables;
- generated-code tools;
- foreign-language artifacts.

### 21.3 Supply-chain integrity

The package system SHOULD support source and artifact integrity verification.

It SHOULD allow package provenance information to be recorded and checked.

### 21.4 Build-time trust boundary

Build scripts, procedural macros, code generators, and compiler extensions may execute code with build-time privileges.

Their trust requirements MUST be distinct from those of ordinary compiled library code.

### 21.5 Reproducibility and verification

Reproducible builds and formal verification are related but distinct.

A reproducible artifact does not prove that its source is correct.

A verified source program does not prove that an untrusted compiler or build process produced the intended artifact.

The build architecture SHOULD preserve enough provenance to connect source, interface, verification results, and generated artifacts.

---

## 22. Diagnostics and development tooling

### 22.1 Module diagnostics

The compiler MUST report:

- missing modules;
- ambiguous module resolution;
- duplicate module identities;
- inaccessible declarations;
- unresolved imports;
- conflicting imports;
- invalid re-exports;
- invalid visibility paths.

### 22.2 Package diagnostics

The package manager MUST report:

- missing dependencies;
- incompatible version constraints;
- dependency cycles;
- unavailable target packages;
- invalid manifests;
- feature conflicts;
- integrity failures.

### 22.3 Compilation diagnostics

The compiler SHOULD identify the dependency chain responsible for a compilation failure.

Diagnostics SHOULD distinguish:

- source-level errors;
- interface errors;
- dependency errors;
- target incompatibility;
- code-generation failures;
- linker failures;
- verification failures.

### 22.4 Tooling

The development toolchain SHOULD expose commands or machine-readable APIs for:

- listing modules;
- listing crate targets;
- listing packages;
- inspecting dependency graphs;
- showing resolved compilation units;
- explaining rebuild invalidation;
- showing generated artifacts;
- inspecting crate interfaces;
- generating dependency reports.

---

## 23. Formal invariants

| ID | Invariant | Requirement |
|---|---|---|
| `TTH-MOD-INV-001` | Module Identity | Each module has one unambiguous identity within its crate |
| `TTH-MOD-INV-002` | Module Resolution | Module resolution is deterministic |
| `TTH-MOD-INV-003` | Namespace Integrity | Declarations occupy valid, explicitly defined namespaces |
| `TTH-MOD-INV-004` | Import Correctness | Every import resolves to an accessible declaration |
| `TTH-MOD-INV-005` | Re-export Integrity | Re-exports preserve original declaration identity |
| `TTH-MOD-INV-006` | Visibility Enforcement | Access rules are enforced by the compiler |
| `TTH-MOD-INV-007` | Interface Privacy | Private declarations are not unintentionally exposed |
| `TTH-MOD-INV-008` | Crate Isolation | Crates retain independent namespace and compilation boundaries |
| `TTH-MOD-INV-009` | Package Identity | Package identities are unambiguous |
| `TTH-MOD-INV-010` | Dependency Explicitness | External dependencies are declared |
| `TTH-MOD-INV-011` | Dependency Determinism | Dependency resolution is deterministic for fixed inputs |
| `TTH-MOD-INV-012` | Dependency Integrity | Resolved dependency identities and contents are validated |
| `TTH-MOD-INV-013` | Workspace Isolation | Workspace membership does not bypass package or crate boundaries |
| `TTH-MOD-INV-014` | Configuration Explicitness | Compilation-affecting configuration is recorded |
| `TTH-MOD-INV-015` | Conditional Determinism | Conditional compilation has deterministic outcomes |
| `TTH-MOD-INV-016` | Compilation Identity | Compilation units have distinguishable build identities |
| `TTH-MOD-INV-017` | Interface Validity | Imported crate interfaces are validated before use |
| `TTH-MOD-INV-018` | Incremental Correctness | Incremental builds are equivalent to clean builds |
| `TTH-MOD-INV-019` | Cache Integrity | Incompatible or corrupted artifacts are rejected |
| `TTH-MOD-INV-020` | Build Graph Correctness | Compilation and linking follow declared dependencies |
| `TTH-MOD-INV-021` | Foreign Artifact Compatibility | Foreign artifacts satisfy their declared target and ABI requirements |
| `TTH-MOD-INV-022` | Build Input Completeness | Relevant build inputs are declared and accounted for |
| `TTH-MOD-INV-023` | Reproducibility Accountability | Reproducibility assumptions are explicit |
| `TTH-MOD-INV-024` | Build Trust Transparency | Executable build-time dependencies are identifiable |
| `TTH-MOD-INV-025` | Backend Separation | Tether owns frontend semantics and LLVM owns backend optimization and code generation |

---

## 24. Required testing

The compiler, package manager, build system, and linker integration MUST include tests covering the following areas.

| Test ID | Test area |
|---|---|
| `TTH-MOD-001` | Crate root discovery |
| `TTH-MOD-002` | Inline module declarations |
| `TTH-MOD-003` | Out-of-line module declarations |
| `TTH-MOD-004` | Nested modules |
| `TTH-MOD-005` | Module path mapping |
| `TTH-MOD-006` | Missing module diagnostics |
| `TTH-MOD-007` | Duplicate module identity rejection |
| `TTH-MOD-008` | Explicit module path handling |
| `TTH-MOD-009` | Source inclusion behavior |
| `TTH-MOD-010` | Canonical declaration paths |
| `TTH-MOD-011` | Relative path resolution |
| `TTH-MOD-012` | Namespace collision detection |
| `TTH-MOD-013` | Name shadowing rules |
| `TTH-MOD-014` | Declaration order independence |
| `TTH-MOD-015` | Cross-module type references |
| `TTH-MOD-016` | Cyclic declaration references |
| `TTH-MOD-017` | Explicit imports |
| `TTH-MOD-018` | Renamed imports |
| `TTH-MOD-019` | Grouped imports |
| `TTH-MOD-020` | Glob import behavior |
| `TTH-MOD-021` | Re-export identity |
| `TTH-MOD-022` | Re-export visibility checks |
| `TTH-MOD-023` | Private visibility enforcement |
| `TTH-MOD-024` | Public visibility enforcement |
| `TTH-MOD-025` | Crate-level visibility |
| `TTH-MOD-026` | Restricted visibility |
| `TTH-MOD-027` | Field visibility |
| `TTH-MOD-028` | Public interface privacy |
| `TTH-MOD-029` | Multiple crate roots in one package |
| `TTH-MOD-030` | Crate identity separation |
| `TTH-MOD-031` | Binary and library target separation |
| `TTH-MOD-032` | Package manifest validation |
| `TTH-MOD-033` | Package identity uniqueness |
| `TTH-MOD-034` | Dependency version resolution |
| `TTH-MOD-035` | Lockfile generation |
| `TTH-MOD-036` | Lockfile reproducibility |
| `TTH-MOD-037` | Dependency cycle detection |
| `TTH-MOD-038` | Dependency override behavior |
| `TTH-MOD-039` | Workspace membership |
| `TTH-MOD-040` | Workspace isolation |
| `TTH-MOD-041` | Workspace-wide builds |
| `TTH-MOD-042` | Target-specific dependencies |
| `TTH-MOD-043` | Conditional module compilation |
| `TTH-MOD-044` | Conditional feature selection |
| `TTH-MOD-045` | Conflicting feature detection |
| `TTH-MOD-046` | Configuration reproducibility |
| `TTH-MOD-047` | Configuration combination analysis |
| `TTH-MOD-048` | Interface metadata generation |
| `TTH-MOD-049` | Interface metadata validation |
| `TTH-MOD-050` | Interface version incompatibility |
| `TTH-MOD-051` | Public interface invalidation |
| `TTH-MOD-052` | Private implementation invalidation |
| `TTH-MOD-053` | Generic interface consumption |
| `TTH-MOD-054` | Verification metadata propagation |
| `TTH-MOD-055` | Clean compilation |
| `TTH-MOD-056` | Incremental compilation |
| `TTH-MOD-057` | Incremental versus clean build equivalence |
| `TTH-MOD-058` | Parallel compilation determinism |
| `TTH-MOD-059` | Compilation cache integrity |
| `TTH-MOD-060` | Cache invalidation correctness |
| `TTH-MOD-061` | Build-time code generation |
| `TTH-MOD-062` | Build-script environment isolation |
| `TTH-MOD-063` | Generated artifact provenance |
| `TTH-MOD-064` | Standard library dependency analysis |
| `TTH-MOD-065` | Freestanding dependency validation |
| `TTH-MOD-066` | Static linking |
| `TTH-MOD-067` | Dynamic linking |
| `TTH-MOD-068` | Symbol conflict detection |
| `TTH-MOD-069` | Linker-script integration |
| `TTH-MOD-070` | Cross-language dependency integration |
| `TTH-MOD-071` | Target incompatibility detection |
| `TTH-MOD-072` | Reproducible artifact generation |
| `TTH-MOD-073` | Dependency integrity verification |
| `TTH-MOD-074` | Build graph inspection |
| `TTH-MOD-075` | Build provenance reporting |

Testing SHOULD include large synthetic projects with deep module hierarchies, many packages, large dependency graphs, and multiple target configurations.

Performance testing SHOULD measure:

- clean build time;
- incremental build time;
- dependency resolution time;
- module discovery time;
- interface metadata generation time;
- cache hit rate;
- memory consumption during compilation;
- parallel compilation scalability;
- unnecessary invalidation frequency.

---

## 25. Open design questions

These questions remain unresolved.

### Module system

| ID | Question | Why it matters |
|---|---|---|
| `TTH-013-OQ-001` | Should modules be declared exclusively through explicit `mod` declarations, or should directory-based automatic module discovery also be supported? | Determines how explicit and predictable source organization must be |
| `TTH-013-OQ-002` | What exact source-file mapping rules should module declarations follow? | Determines how module hierarchies map to the filesystem |
| `TTH-013-OQ-003` | Should arbitrary module paths be allowed through attributes, or must modules follow package-root-relative conventions? | Affects build reproducibility and path security |
| `TTH-013-OQ-004` | Should textual source inclusion exist separately from module declarations? | Determines whether textual composition is part of the language |
| `TTH-013-OQ-005` | Should name resolution use separate namespaces for types, values, macros, and modules? | Affects ambiguity, language complexity, and compatibility |
| `TTH-013-OQ-006` | Should wildcard imports be supported? | Determines whether imports are always explicit at the item level |
| `TTH-013-OQ-007` | What exact restricted visibility forms should exist? | Determines encapsulation granularity |
| `TTH-013-OQ-008` | Should packages have any visibility scope distinct from crate visibility? | Affects multi-crate packages and API boundaries |
| `TTH-013-OQ-009` | Should circular module references be unrestricted subject to type checking, or should specific dependency cycles be prohibited? | Affects name resolution and initialization analysis |

### Crates and packages

| ID | Question | Why it matters |
|---|---|---|
| `TTH-013-OQ-010` | Should the language formally use the term crate, or should Tether use a distinct term for its compilation unit? | Establishes terminology and compatibility expectations |
| `TTH-013-OQ-011` | Should a package be required to contain at least one crate target? | Determines whether metadata-only packages are valid |
| `TTH-013-OQ-012` | Which crate kinds should be first-class compiler targets? | Determines the target and artifact model |
| `TTH-013-OQ-013` | Can a package contain multiple library crates, or exactly one primary library target? | Affects package organization and dependency interfaces |
| `TTH-013-OQ-014` | Should a crate be allowed to depend on multiple versions of the same package? | Affects type identity, linking, and dependency resolution |
| `TTH-013-OQ-015` | Should package identity include source origin as part of its canonical identity? | Prevents collisions between independently sourced packages |
| `TTH-013-OQ-016` | Should dependency cycles ever be permitted between packages? | Affects independent compilation and interface generation |
| `TTH-013-OQ-017` | Should dependency resolution use semantic versioning, exact versions, content hashes, or a combination? | Determines compatibility and reproducibility policy |
| `TTH-013-OQ-018` | Should workspaces require a single shared lockfile, or permit package-specific lockfiles? | Affects independent package development and coordinated builds |

### Features and configuration

| ID | Question | Why it matters |
|---|---|---|
| `TTH-013-OQ-019` | What exact conditional-compilation syntax and configuration vocabulary should Tether provide? | Defines the interface for target-specific code |
| `TTH-013-OQ-020` | Should features be unified across dependency instances, isolated per dependency, or governed by another model? | Affects compilation determinism and configuration conflicts |
| `TTH-013-OQ-021` | Should feature selection be additive only, or should packages support mutually exclusive and negatively selected features? | Affects configuration complexity |
| `TTH-013-OQ-022` | Should target capabilities be exposed as compiler-provided configuration values or explicit package requirements? | Connects the build system to hardware capability validation |
| `TTH-013-OQ-023` | Should profiles such as kernel, freestanding, embedded, and hosted be standardized or entirely user-defined? | Determines how target assumptions are shared |
| `TTH-013-OQ-024` | How should the compiler handle configuration combinations that are unsupported or contradictory? | Determines whether invalid builds fail early and consistently |

### Compilation and interfaces

| ID | Question | Why it matters |
|---|---|---|
| `TTH-013-OQ-025` | Should TMI be a stable, versioned public compiler artifact or an implementation-specific cache format? | Determines compatibility and distribution requirements |
| `TTH-013-OQ-026` | What exact information must appear in crate interface metadata? | Determines separate-compilation capabilities |
| `TTH-013-OQ-027` | Should generic implementation bodies be distributed in interface metadata, source form, or another representation? | Affects privacy, code generation, and downstream compilation |
| `TTH-013-OQ-028` | Should crate interfaces include machine-checkable proof certificates and verification assumptions? | Connects separate compilation to TTH-006 |
| `TTH-013-OQ-029` | Should compilation units be cached at crate level, module level, declaration level, or a combination? | Determines incremental compilation granularity |
| `TTH-013-OQ-030` | What exact inputs define compilation-unit identity and cache validity? | Prevents incorrect reuse of compiled artifacts |
| `TTH-013-OQ-031` | Should cross-crate LTO be a standard build feature or a target-specific optional capability? | Affects optimization flexibility and build complexity |
| `TTH-013-OQ-032` | Should the compiler permit multiple incompatible configurations of the same crate inside one final executable? | Affects duplicate symbols, type identity, and code size |

### Build execution and distribution

| ID | Question | Why it matters |
|---|---|---|
| `TTH-013-OQ-033` | Should executable build scripts be permitted, or should builds use declarative configuration and isolated generators only? | Determines the build-system trust boundary |
| `TTH-013-OQ-034` | Should procedural macros be part of the language, a compiler extension system, or a separate facility? | Affects compile-time code execution and TCB size |
| `TTH-013-OQ-035` | How restrictive should build-time sandboxing be? | Affects security, reproducibility, and developer tooling |
| `TTH-013-OQ-036` | Should generated source be committed, regenerated during builds, or support both models? | Affects source provenance and build reproducibility |
| `TTH-013-OQ-037` | Should dependency retrieval and compilation be separate mandatory operations? | Determines offline-build guarantees |
| `TTH-013-OQ-038` | Should package signatures and publisher identity be mandatory, optional, or outside the package system? | Affects supply-chain trust |
| `TTH-013-OQ-039` | Should build artifacts use a standardized content-addressed store? | Affects caching, integrity, and distributed builds |
| `TTH-013-OQ-040` | Should the build system support remote compilation and remote caches? | Affects scalability and trust architecture |
| `TTH-013-OQ-041` | Should C and Rust dependencies be represented as ordinary package dependencies or as a separate foreign-artifact dependency class? | Determines mixed-language build graph semantics |
| `TTH-013-OQ-042` | What compatibility guarantees should package and interface metadata provide across Tether compiler releases? | Determines long-term library distribution and ABI evolution |

---

## 26. Completion criteria

TTH-013 is ready for implementation planning when:

1. Module identity and source-file resolution rules are fully specified.
2. Namespace and name-resolution semantics are deterministic.
3. Import, re-export, and visibility rules are complete.
4. Crate and package boundaries are formally distinguished.
5. Supported package targets are enumerated.
6. Dependency identity, resolution, and locking are defined.
7. Workspace semantics are established.
8. Conditional compilation and feature propagation are specified.
9. The compilation-unit identity model is complete.
10. Interface metadata format and validation rules are established.
11. Incremental compilation invalidation rules are defined.
12. Build-time code execution and generated source have explicit trust models.
13. Linking and cross-language dependencies are integrated.
14. Reproducibility requirements are specified.
15. Required invariants and test obligations are satisfied.

**Architectural consequence:** Tether's module hierarchy defines how code is organized and accessed. Packages define how code is distributed and versioned. Crates define language-level compilation boundaries. Compilation units define the precise instances the compiler builds.

# TTH-014: Generics, Traits, and Polymorphism

**Specification ID:** `TTH-014`  
**Title:** Generics, Traits, and Polymorphism  
**Status:** Proposed, awaiting design-question resolution  
**Dependencies:** TTH-001 through TTH-013  
**Primary concern:** Define parametric types, generic functions, trait contracts, implementation resolution, static and dynamic polymorphism, and the compilation mechanisms required to implement them.

---

## 1. Design objectives

Tether requires an abstraction system capable of expressing reusable algorithms, hardware-independent interfaces, generic data structures, constrained operations, and dynamically extensible interfaces.

The system must support low-level programming without forcing developers to surrender control over representation, memory behavior, or execution costs.

Tether MUST provide mechanisms for:

1. Generic functions and types.
2. Explicit generic parameters and arguments.
3. Compile-time constraints on generic parameters.
4. Traits as formal behavioral and capability contracts.
5. Trait implementation and resolution.
6. Associated types and associated constants.
7. Generic methods and generic trait implementations.
8. Static polymorphism and monomorphization.
9. Dynamic polymorphism where explicitly requested.
10. Trait object representation and lifetime management.
11. Compile-time validation of implementation compatibility.
12. Coherence rules preventing conflicting implementations.
13. Generic interaction with ownership, borrowing, and lifetimes.
14. Generic interaction with effects and execution contexts.
15. Generic interaction with unsafe operations and formal verification.
16. Separate compilation and cross-crate implementation resolution.
17. Predictable code generation and resource usage.

**Fundamental principle:** Abstraction MUST preserve explicit types, explicit contracts, and predictable execution semantics.

The compiler MUST NOT introduce implicit type inference into the generic system unless separately authorized by the language's type-system specification.

A generic abstraction MUST NOT silently introduce allocation, dynamic dispatch, synchronization, or additional runtime effects.

---

## 2. Terminology

| Term | Definition |
|---|---|
| Generic declaration | A declaration parameterized by types, constants, lifetimes, or other permitted parameters |
| Type parameter | A named parameter representing a type |
| Const parameter | A compile-time value parameter |
| Lifetime parameter | A parameter representing a lifetime relationship |
| Trait | A named contract describing required types, constants, and operations |
| Trait implementation | A declaration satisfying a trait's requirements for particular types |
| Trait bound | A constraint requiring a type to implement a trait |
| Associated type | A type declared as part of a trait and selected by an implementation |
| Associated constant | A constant declared as part of a trait |
| Static dispatch | Compile-time selection of a concrete implementation |
| Dynamic dispatch | Runtime selection of an implementation through an indirect interface |
| Monomorphization | Generation of concrete implementations for particular generic arguments |
| Coherence | Rules ensuring trait implementation resolution is unambiguous |
| Orphan rule | A restriction on which crates may implement a trait for a type |
| Blanket implementation | A generic implementation applying to a family of types |
| Trait object | A dynamically dispatched value exposing a specified trait interface |
| Specialization | Selection of a more specific implementation when multiple implementations overlap |
| Generic constraint solver | Compiler subsystem resolving trait and generic obligations |

These definitions MUST remain distinct from ordinary subtype inheritance.

---

## 3. Generic declarations

### 3.1 General model

A generic declaration defines an item in terms of one or more explicit parameters.

Candidate parameters include:

- type parameters;
- const parameters;
- lifetime parameters;
- effect parameters, if supported by TTH-007;
- other explicitly specified compile-time parameters.

Example:

```rust
pub fn identity<T>(value: T) -> T {
    value
}
```

The generic declaration defines a family of functions parameterized by `T`.

### 3.2 Parameter declarations

Generic parameters MUST have explicit declarations.

```rust
pub struct Array<T, const N: usize> {
    elements: [T; N],
}
```

The compiler MUST validate:

- parameter identity;
- parameter kind;
- parameter scope;
- parameter constraints;
- parameter usage;
- argument compatibility.

### 3.3 Parameter kinds

Generic parameter kinds MUST be distinguishable.

A type argument MUST NOT be silently accepted where a const argument is required.

Likewise, a const argument MUST NOT be treated as a type.

### 3.4 Explicit generic arguments

Tether's no-inference rule applies to generic arguments.

A generic function call SHOULD explicitly identify its generic arguments.

```rust
let value: u32 = identity::<u32>(42);
```

The compiler MUST NOT silently infer an omitted generic type argument.

The syntax for specifying lifetime and effect arguments MUST be consistent with their respective specifications.

### 3.5 Generic parameter ordering

Tether MUST define deterministic parameter ordering.

For example:

```rust
pub struct Buffer<T, const SIZE: usize>;
```

Arguments MUST correspond to the declared parameter kinds and ordering unless an explicitly specified named-argument mechanism exists.

### 3.6 Scope

Generic parameters are scoped to the declaration that introduces them.

Nested declarations MUST follow explicitly defined shadowing and name-resolution rules.

A generic parameter MUST NOT silently replace an unrelated declaration in an outer scope.

### 3.7 Unused parameters

The compiler MUST define whether unused generic parameters are legal.

Unused parameters may indicate mistakes, redundant abstraction, or intentional type-level distinctions.

Diagnostics SHOULD distinguish these cases where possible.

---

## 4. Generic functions and methods

### 4.1 Generic functions

Functions MAY declare generic parameters.

```rust
pub fn exchange<T>(
    left: &mut T,
    right: &mut T,
) {
    let temporary = replace(left, right);
    *right = temporary;
}
```

The function body MUST be type-checked against the declared generic constraints.

### 4.2 Generic methods

Methods MAY introduce generic parameters independently of their containing type.

```rust
pub struct RegisterBank<T> {
    registers: T,
}

impl<T> RegisterBank<T> {
    pub fn inspect<U>(&self, value: U) -> U {
        value
    }
}
```

The compiler MUST distinguish:

- generic parameters of the containing type;
- generic parameters of the implementation;
- generic parameters of the method.

### 4.3 Generic return types

Return types MAY depend on generic parameters.

The compiler MUST verify that every return path satisfies the declared return type.

### 4.4 Generic closures

Whether closures can declare generic parameters directly remains open.

Generic functions and generic function pointers MUST remain distinguishable from ordinary closures.

### 4.5 Generic function pointers

A generic function is not automatically representable as a single ordinary function pointer.

Tether MUST define how generic functions become concrete callable entities.

A concrete function pointer MAY refer to a specific instantiation.

An unresolved generic function MUST NOT be implicitly converted into a runtime-polymorphic function pointer.

---

## 5. Generic types

### 5.1 Generic structures

Structures MAY declare type parameters.

```rust
pub struct Pair<A, B> {
    first: A,
    second: B,
}
```

Each concrete instantiation has a type identity determined by its generic arguments.

### 5.2 Generic enumerations

Enumerations MAY use generic parameters.

```rust
pub enum Result<T, E> {
    Ok(T),
    Err(E),
}
```

Every variant MUST obey the representation and validity rules of the instantiated type.

### 5.3 Generic unions

Generic unions MAY be supported subject to the restrictions of TTH-005 and TTH-010.

Their representations MUST be valid for every permitted instantiation.

### 5.4 Generic aliases

Type aliases MAY introduce generic parameters.

```rust
pub type AddressArray<T, const N: usize> = [T; N];
```

An alias MUST NOT create a distinct nominal type unless a separate nominal declaration is used.

### 5.5 Recursive generic types

Recursive generic types MAY be supported.

The compiler MUST distinguish legal recursive type structures from infinitely sized or otherwise invalid representations.

Recursive layout validation MUST account for indirection, pointer representation, and target-specific layout rules.

### 5.6 Generic representation attributes

Attributes such as `#[repr(C)]`, `#[repr(transparent)]`, and `#[repr(align(...))]` MUST retain their defined semantics for generic types.

The compiler MUST validate every concrete instantiation for which representation constraints matter.

A generic type MUST NOT receive a stable foreign representation merely because its declaration carries a representation attribute.

---

## 6. Const generics

### 6.1 General model

Const generics permit compile-time values to parameterize declarations.

```rust
pub struct FixedBuffer<T, const N: usize> {
    elements: [T; N],
}
```

Const parameters MAY represent:

- array lengths;
- fixed capacities;
- compile-time dimensions;
- bit widths;
- hardware register counts;
- statically defined resource limits;
- other permitted compile-time values.

### 6.2 Const parameter types

The language MUST define the types permitted as const generic parameters.

Const parameters MUST have a well-defined compile-time representation and equality relation.

### 6.3 Constant expressions

The compiler MAY support expressions involving const parameters.

```rust
pub struct DoubleBuffer<T, const N: usize> {
    first: [T; N],
    second: [T; N],
}
```

More complex expressions may introduce substantial evaluation and proof obligations.

The language MUST define which expressions are legal in generic constant contexts.

### 6.4 Const evaluation

Const generic expressions MUST be evaluated deterministically.

Evaluation MUST reject:

- arithmetic overflow where the operation is defined to reject overflow;
- invalid array dimensions;
- unsupported operations;
- unavailable runtime values;
- non-terminating compile-time evaluation.

### 6.5 Const parameter equality

The compiler MUST define how const arguments are compared for type identity and specialization.

Expressions that evaluate to the same permitted value SHOULD have explicitly defined equivalence semantics.

### 6.6 Generic constant constraints

The language MAY support constraints over const parameters.

Example:

```rust
pub struct PowerOfTwoBuffer<T, const N: usize>
where
    N > 0,
    (N & (N - 1)) == 0,
{
    elements: [T; N],
}
```

This syntax is illustrative.

The actual constraint language, arithmetic semantics, and proof requirements remain open.

---

## 7. Traits

### 7.1 General model

A trait describes a contract that a type may satisfy.

Traits define requirements without prescribing a particular representation or implementation strategy.

Example:

```rust
pub trait Readable {
    type Error;

    fn read(
        &mut self,
        output: &mut [u8],
    ) -> Result<usize, Self::Error>;
}
```

A trait MAY contain:

- required methods;
- default method implementations;
- associated types;
- associated constants;
- generic parameters;
- supertrait requirements;
- documented safety contracts;
- formal behavioral contracts.

### 7.2 Trait declarations

Traits MUST have explicit identities and visibility.

Trait names MUST participate in the declared namespace rules of TTH-013.

A trait declaration MUST define its required items and constraints.

### 7.3 Required methods

An implementation MUST provide every required method unless a valid default implementation satisfies the requirement.

Method signatures MUST match the trait's requirements.

Compatibility includes:

- parameter types;
- return types;
- generic constraints;
- lifetime relationships;
- effect declarations;
- execution-context requirements;
- relevant attributes.

### 7.4 Default implementations

Traits MAY provide default method implementations.

```rust
pub trait Resettable {
    fn reset(&mut self);

    fn is_resettable(&self) -> bool {
        true
    }
}
```

An implementation MAY use a valid default implementation unless the trait imposes an override requirement.

Default method dispatch MUST obey the normal implementation-resolution rules.

### 7.5 Trait constants

Traits MAY define associated constants.

```rust
pub trait RegisterWidth {
    const WIDTH: usize;
}
```

Each implementation MUST provide the constant or use a valid default.

The compiler MUST validate constant expressions under the rules of TTH-003 and the const-evaluation subsystem.

### 7.6 Supertraits

A trait MAY require another trait.

```rust
pub trait Storage:
    Readable + Writable
{
}
```

Implementing `Storage` requires satisfying its supertrait obligations.

The compiler MUST resolve transitive supertrait requirements.

Supertrait cycles MUST be detected and classified.

### 7.7 Trait visibility

A public trait forms part of a crate's public interface.

Its public methods, associated types, constants, and supertrait constraints MUST satisfy the visibility rules of TTH-013.

A public trait MUST NOT silently expose private types through its required interface.

---

## 8. Trait implementations

### 8.1 Implementation declarations

A type satisfies a trait through an explicit implementation declaration.

```rust
pub struct RamStorage {
    base: usize,
    length: usize,
}

impl Readable for RamStorage {
    type Error = ReadError;

    fn read(
        &mut self,
        output: &mut [u8],
    ) -> Result<usize, Self::Error> {
        // Implementation
        Ok(0)
    }
}
```

The compiler MUST verify the implementation against the full trait contract.

### 8.2 Implementation completeness

Every required associated item MUST be implemented.

Missing or incompatible declarations MUST produce compile-time errors.

### 8.3 Method compatibility

An implementation MUST NOT weaken required safety preconditions or invalidate required postconditions.

The compiler MUST validate effect and context compatibility according to TTH-007.

### 8.4 Inherent implementations

Tether MAY support methods associated directly with a type without implementing a trait.

Candidate syntax:

```rust
impl RamStorage {
    pub fn new(base: usize, length: usize) -> Self {
        Self { base, length }
    }
}
```

Inherent implementations MUST remain distinguishable from trait implementations.

### 8.5 Multiple implementations

The compiler MUST define when multiple implementations of the same trait for the same type are legal.

Ambiguous implementations MUST NOT be resolved using source-file order or arbitrary compiler selection.

### 8.6 Conditional implementations

Implementations MAY be conditional on generic constraints.

```rust
impl<T: Copy> CloneValue for T {
    // Implementation
}
```

Conditional implementation validity MUST be checked through the generic constraint solver.

### 8.7 Negative implementations

The language MAY support explicitly stating that a type does not implement a trait.

The semantics of negative implementations, including interaction with generic bounds and future implementations, remain open.

---

## 9. Trait bounds and constraints

### 9.1 Basic bounds

Generic parameters MAY be constrained by traits.

```rust
pub fn inspect<T: Readable>(
    value: &mut T,
) {
    // Operations permitted by Readable
}
```

A generic function may only rely on capabilities established by its declared constraints.

### 9.2 Multiple bounds

Multiple requirements MAY be specified.

```rust
pub fn process<T: Readable + Writable>(
    value: &mut T,
) {
}
```

The compiler MUST verify every bound.

### 9.3 Where clauses

Complex bounds MAY be expressed through a where-clause.

```rust
pub fn transfer<S, D>(
    source: &mut S,
    destination: &mut D,
)
where
    S: Readable,
    D: Writable,
{
}
```

The exact syntax MUST be consistent across functions, methods, types, and implementations.

### 9.4 Associated-type constraints

Bounds MAY constrain associated types.

```rust
pub fn process<S>(
    source: &mut S,
)
where
    S: Readable<Error = IoError>,
{
}
```

The compiler MUST verify the equality constraint.

### 9.5 Lifetime constraints

Trait bounds MAY include lifetime requirements where permitted by TTH-004.

The generic constraint system MUST NOT accept a reference lifetime incompatible with the trait's required usage.

### 9.6 Effect constraints

Trait method declarations MUST participate in TTH-007.

A generic implementation MUST satisfy the effect requirements of the trait contract.

Effect polymorphism MAY be used where formally supported.

A generic bound MUST NOT silently grant additional capabilities or effects.

### 9.7 Execution-context constraints

Trait methods MAY declare context requirements.

An implementation MUST NOT permit execution in a context where the trait contract prohibits it.

For example, an interface intended for interrupt-safe operations cannot be implemented by a method that may block or suspend.

---

## 10. Associated types and associated constants

### 10.1 Associated types

Associated types allow an implementation to choose a type associated with a trait.

```rust
pub trait Iterator {
    type Item;

    fn next(&mut self) -> Option<Self::Item>;
}
```

Each implementation determines the concrete associated type.

### 10.2 Associated-type equality

Generic bounds MAY constrain associated types to a specific type.

The compiler MUST ensure that equality requirements are unambiguous.

### 10.3 Associated-type defaults

Whether associated types may have defaults remains an open question.

If defaults are supported, the compiler MUST define override and compatibility behavior.

### 10.4 Generic associated types

A trait MAY potentially declare associated types with their own parameters.

```rust
pub trait Storage {
    type View<'a>
    where
        Self: 'a;
}
```

Generic associated types introduce interactions with higher-ranked lifetimes, borrowing, and trait resolution.

Their exact supported scope remains open.

### 10.5 Associated constants

Associated constants MUST have deterministic values for a given implementation and compilation configuration.

They MAY participate in const generic expressions only under explicitly supported evaluation rules.

---

## 11. Trait implementation coherence

### 11.1 General requirement

Trait resolution MUST be coherent.

A given type and trait combination MUST have a uniquely determined implementation under the applicable coherence rules.

### 11.2 Overlapping implementations

The compiler MUST detect conflicting implementation declarations.

Example:

```rust
impl<T> Processor for T {
}

impl Processor for RamStorage {
}
```

If both apply to `RamStorage`, the compiler MUST apply a formally defined coherence rule rather than choosing an arbitrary implementation.

### 11.3 Orphan restrictions

The language MUST define which crate may implement a trait for a given type.

The rule must account for ownership of:

- the trait declaration;
- the implementing type;
- relevant generic parameters;
- fundamental or specially designated types.

This determines whether two independent dependency graphs can introduce conflicting implementations.

### 11.4 Blanket implementations

Blanket implementations MAY provide functionality to families of types.

Their applicability MUST be formally constrained to prevent ambiguity.

### 11.5 Specialization

Specialization allows a more specific implementation to override a general implementation.

If supported, it introduces additional complexity:

- overlap detection;
- specialization ordering;
- downstream implementation stability;
- method selection;
- separate compilation;
- coherence across dependency boundaries.

The compiler MUST NOT perform implicit specialization.

### 11.6 Implementation visibility

The compiler MUST define the visibility and downstream availability of trait implementations.

A private implementation MUST NOT accidentally become part of a public guarantee unless explicitly exposed through a suitable interface.

### 11.7 Compilation-order independence

Trait resolution MUST NOT depend on the order in which source files or dependencies are discovered.

---

## 12. Generic constraint resolution

### 12.1 Constraint obligations

Generic compilation creates proof obligations.

Examples include:

- whether a type implements a required trait;
- whether an associated type satisfies an equality;
- whether a lifetime outlives another lifetime;
- whether a const expression is valid;
- whether supertrait requirements are satisfied;
- whether implementation coherence holds.

The compiler MUST identify and resolve these obligations.

### 12.2 Constraint solver

The compiler MUST provide a deterministic trait and generic constraint resolution mechanism.

The solver MUST support:

- trait-bound lookup;
- associated-type normalization;
- supertrait expansion;
- generic substitution;
- lifetime-related obligations;
- const-evaluation obligations;
- implementation coherence checks;
- ambiguity detection.

### 12.3 Recursive obligations

Recursive trait requirements MUST be handled through explicitly defined recursion and cycle rules.

The solver MUST distinguish:

- valid recursive relationships;
- coinductive obligations, if supported;
- unsatisfied obligations;
- ambiguous cycles;
- non-terminating resolution.

### 12.4 Solver termination

The compiler MUST define termination safeguards for generic resolution.

It MUST NOT hang indefinitely when presented with pathological recursive bounds or implementation structures.

A resource exhaustion or solver-depth failure MUST produce a diagnostic rather than an uncontrolled compiler failure.

### 12.5 Ambiguous resolution

If multiple valid implementations remain possible, the compiler MUST report ambiguity.

It MUST NOT silently select an implementation based on declaration order.

### 12.6 Error diagnostics

Diagnostics SHOULD identify:

- the failed generic obligation;
- the relevant type arguments;
- the required trait;
- the available implementations;
- the relevant source locations;
- the dependency boundaries involved.

---

## 13. Static dispatch and monomorphization

### 13.1 Static dispatch

Generic functions and trait methods MAY use static dispatch.

At compile time, the compiler resolves the concrete implementation and emits a direct call where applicable.

Example:

```rust
pub fn clear<T: Clearable>(
    value: &mut T,
) {
    value.clear();
}
```

If `T` is a concrete type, the compiler can select its implementation during compilation.

### 13.2 Monomorphization

Monomorphization produces concrete instantiations of generic declarations.

For example:

```rust
let a: u32 = identity::<u32>(10);
let b: u64 = identity::<u64>(20);
```

The compiler may produce separate concrete implementations for the two instantiations.

### 13.3 Code generation

The compiler MUST define how generic declarations are lowered to LLVM IR.

The implementation MUST preserve all type-system, ownership, effect, and safety guarantees.

### 13.4 Code sharing

The compiler MAY share generated code when concrete instantiations are proven to have compatible machine-level implementations.

Code sharing MUST NOT merge distinct source-level type identities or invalidate type-specific semantics.

### 13.5 Dead instantiations

Unused generic instantiations SHOULD NOT be emitted unless required by explicit export, reflection, registration, or other language semantics.

### 13.6 Recursive monomorphization

Recursive generic instantiation MUST be detected.

The compiler MUST reject infinitely expanding instantiation patterns.

### 13.7 Code-size implications

Monomorphization can increase code size.

The compiler SHOULD provide tooling to inspect:

- generated instantiation count;
- per-instantiation code size;
- repeated equivalent implementations;
- monomorphization depth;
- compile-time cost.

Code-sharing optimization remains separate from language semantics.

---

## 14. Dynamic dispatch and trait objects

### 14.1 General model

Dynamic dispatch allows an implementation to be selected at runtime through an explicit interface representation.

Candidate syntax:

```rust
let device: &dyn Device = &hardware;
```

The exact syntax and type semantics remain open.

Dynamic dispatch MUST be explicit.

A generic type MUST NOT silently become dynamically dispatched.

### 14.2 Trait object representation

A trait object requires sufficient runtime information to locate and invoke its implementation.

A conventional representation may include:

- a data pointer;
- a vtable pointer.

The exact representation is an implementation detail unless exposed through an explicit ABI.

### 14.3 Vtable contents

The compiler MUST define which operations a trait object may expose through its vtable.

Potential entries include:

- required trait methods;
- default trait methods;
- destruction functions;
- size and alignment metadata;
- other explicitly supported runtime operations.

The vtable MUST preserve the method and object validity contracts.

### 14.4 Object safety

Not every trait can be represented as a dynamically dispatched trait object.

The compiler MUST define object-safety restrictions.

Potential restrictions include:

- methods using unsupported generic parameters;
- methods returning or accepting `Self` in incompatible positions;
- associated types not fully specified;
- methods requiring compile-time-only behavior;
- unsupported higher-ranked lifetime relationships.

### 14.5 Associated types in trait objects

A trait object MUST resolve any associated types needed to establish a complete runtime interface.

For example:

```rust
dyn Iterator<Item = u32>
```

The compiler MUST define whether all associated types must be specified explicitly or whether some can be fixed by other rules.

### 14.6 Trait object lifetime

A trait object MUST have a defined object lifetime.

The lifetime MUST be enforced under TTH-004.

The compiler MUST reject trait objects that can outlive their referenced data.

### 14.7 Owned trait objects

Owned dynamic trait objects require a defined ownership and destruction mechanism.

The implementation MUST ensure that the concrete object is destroyed correctly.

### 14.8 Dynamic allocation

Dynamic dispatch MUST NOT inherently imply heap allocation.

A borrowed trait object may use existing storage.

An owned trait object may use stack, static, heap, or explicitly managed storage depending on the representation and ownership model.

Allocation effects MUST be explicit under TTH-007.

### 14.9 Dynamic dispatch overhead

Dynamic dispatch introduces indirect calls and may restrict optimization.

Tether SHOULD make dispatch boundaries inspectable.

The compiler MUST NOT claim that dynamic dispatch has zero runtime cost.

### 14.10 Trait object ABI

The internal representation of trait objects MUST NOT automatically be considered a stable FFI ABI.

Cross-language interfaces must follow TTH-011 or TTH-012 and use an explicitly defined representation.

---

## 15. Polymorphism model

Tether MUST distinguish several forms of polymorphism.

| Form | Mechanism | Selection |
|---|---|---|
| Parametric polymorphism | Generic declarations | Compile time |
| Trait-based static polymorphism | Generic bounds and trait implementations | Compile time |
| Dynamic polymorphism | Trait objects or explicit interface handles | Runtime |
| Const-parametric polymorphism | Compile-time constant arguments | Compile time |
| Lifetime-parametric relationships | Lifetime parameters and bounds | Compile time |
| Effect polymorphism | Explicit effect parameters, if supported | Compile time |

The compiler MUST NOT conflate static polymorphism with subtype inheritance.

### 15.1 No implicit virtual dispatch

A trait implementation MUST NOT cause dynamic dispatch unless the call uses an explicitly dynamic interface.

### 15.2 No implicit boxing

Converting a concrete value into a dynamically dispatched interface MUST NOT silently allocate or transfer ownership.

Any storage conversion MUST have explicit semantics.

### 15.3 Representation transparency

Generic and trait-based abstractions MUST NOT alter a type's representation unless the language semantics explicitly require it.

---

## 16. Generic interaction with ownership and borrowing

### 16.1 Ownership preservation

Generic declarations MUST preserve TTH-004 ownership rules for every valid instantiation.

The generic implementation MUST NOT assume ownership properties that are not established by its constraints.

### 16.2 Borrowing

Generic functions MAY accept borrowed parameters.

```rust
pub fn inspect<T: Inspectable>(
    value: &T,
) {
}
```

The borrow MUST obey the lifetime and aliasing constraints of the concrete type.

### 16.3 Mutable access

A generic bound permitting mutation MUST NOT bypass exclusive-access requirements.

The compiler MUST reject operations that violate borrowing rules regardless of the concrete implementation.

### 16.4 Drop behavior

Generic types may contain values with different destruction behavior.

The compiler MUST instantiate and validate destruction semantics for each concrete type.

Destructor effects MUST obey TTH-007 and TTH-009.

### 16.5 Generic raw pointers

Generic abstractions involving raw pointers MUST retain pointer provenance, initialization, alignment, and lifetime requirements.

Generic code MUST NOT treat all pointer parameters as universally valid references.

### 16.6 Pinning

Generic abstractions involving pinned values MUST preserve the pinning contract for every permitted instantiation.

Moving a generic value MUST remain subject to its established type and ownership constraints.

---

## 17. Generic interaction with effects and execution contexts

### 17.1 Effect preservation

A generic function's effect declaration MUST account for the effects of its implementation and all valid operations permitted by its constraints.

### 17.2 Trait method effects

Trait methods MUST declare their effects.

Implementations MUST satisfy the trait's effect contract.

An implementation MUST NOT introduce undeclared effects merely because it is selected through generic resolution.

### 17.3 Effect polymorphism

Tether MAY support explicitly parameterized effects.

Conceptual example:

```rust
pub fn execute<T, Effects>(
    value: &mut T,
)
where
    T: Processor<Effects = Effects>,
{
}
```

The actual effect parameter syntax and semantics MUST follow TTH-007.

### 17.4 Execution-context compatibility

Generic code MUST be valid for the execution contexts in which it may be called.

A trait method requiring task context MUST NOT be callable from NMI context merely because a concrete type implements the trait.

### 17.5 Bounded resource contracts

Trait methods may have resource requirements.

If resource contracts are supported, generic implementations MUST satisfy the declared requirements for every accepted instantiation.

---

## 18. Unsafe traits and unsafe implementations

### 18.1 Unsafe traits

Some traits describe properties that ordinary type checking cannot establish.

Examples include:

- thread-transfer safety;
- shared-reference safety;
- specific memory-layout guarantees;
- hardware access requirements;
- custom allocator contracts;
- synchronization protocols.

Such traits MAY be declared unsafe.

```rust
pub unsafe trait DeviceSafe {
}
```

### 18.2 Unsafe implementations

Implementing an unsafe trait requires satisfying its complete safety contract.

```rust
unsafe impl DeviceSafe for DeviceBuffer {
}
```

The compiler MUST distinguish unsafe trait implementation from ordinary implementation.

### 18.3 Safety contracts

Unsafe trait definitions MUST specify:

- required invariants;
- implementation preconditions;
- implementation postconditions;
- ownership requirements;
- lifetime requirements;
- concurrency requirements;
- memory representation requirements;
- permitted effects and execution contexts.

### 18.4 Generic unsafe bounds

A generic function requiring an unsafe trait MAY rely only on the guarantees explicitly provided by that trait's verified contract.

### 18.5 Verification

Unsafe implementation correctness MUST remain subject to TTH-010.

The existence of an unsafe trait implementation MUST NOT be treated as proof of safety by itself.

---

## 19. Auto traits and automatically derived properties

### 19.1 General model

An auto trait describes a property that may be automatically established for a type based on its components and declared rules.

Candidate properties include:

- transferable between execution contexts;
- safely shareable between execution contexts;
- structurally immutable;
- eligible for specific representation or optimization guarantees.

Rust's `Send` and `Sync` provide examples of this category.

### 19.2 Auto-trait derivation

If supported, auto-trait implementation MUST use explicitly defined structural rules.

The compiler MUST account for:

- every relevant field;
- generic arguments;
- pointer categories;
- ownership wrappers;
- unsafe representations;
- external type contracts.

### 19.3 Negative implementations

The language MUST define whether a type can explicitly reject an automatically derived property.

### 19.4 Foreign types

An imported foreign type MUST NOT automatically receive a safety property without an adequate external contract.

### 19.5 Soundness

An incorrectly derived auto trait can invalidate memory or concurrency guarantees.

The compiler MUST treat auto-trait derivation as part of the trusted type-system implementation.

---

## 20. Separate compilation and generic implementation distribution

### 20.1 Generic implementation visibility

Generic declarations commonly require implementation information during downstream compilation.

The compiler MUST define how generic bodies become available to dependent crates.

### 20.2 Interface metadata

TMI from TTH-013 MUST represent generic declarations sufficiently to support dependent compilation.

The metadata MUST preserve:

- generic parameters;
- parameter kinds;
- trait bounds;
- associated-type relationships;
- const constraints;
- effect constraints;
- lifetime requirements;
- implementation visibility;
- relevant safety contracts.

### 20.3 Generic body distribution

The compiler MUST define whether generic bodies are distributed as:

- source;
- typed intermediate representation;
- compiler-specific intermediate metadata;
- an alternative validated representation.

The selected mechanism MUST preserve diagnostics and implementation correctness.

### 20.4 Cross-crate trait resolution

The compiler MUST resolve implementations across crate boundaries under the coherence rules.

It MUST NOT depend on implementation discovery order.

### 20.5 Metadata compatibility

Generic interface metadata MUST be versioned and validated.

An incompatible metadata format MUST be rejected rather than misinterpreted.

### 20.6 Code generation boundary

The language MUST define which generic instantiations are generated by the defining crate and which are generated by downstream crates.

This decision affects compilation time, binary size, visibility, and distribution.

---

## 21. Compilation and LLVM lowering

### 21.1 Frontend responsibility

Tether's frontend owns:

- generic parameter validation;
- trait declarations;
- implementation resolution;
- coherence;
- associated-type normalization;
- object-safety checking;
- lifetime checking;
- ownership validation;
- effect validation;
- unsafe contract validation.

### 21.2 LLVM responsibility

LLVM owns:

- IR optimization;
- target lowering;
- instruction selection;
- register allocation;
- machine-code generation;
- supported backend-level code specialization and optimization.

Tether MUST NOT implement a competing backend optimization framework.

### 21.3 Monomorphization lowering

The frontend or an explicitly designated Tether compilation stage MUST produce concrete representations for generic declarations requiring static code generation.

### 21.4 Dynamic dispatch lowering

Dynamic dispatch MAY lower to indirect calls and implementation tables.

The lowering MUST preserve object lifetime, ownership, and method contracts.

### 21.5 Generic metadata

Compiler metadata MUST NOT become an unverified mechanism for bypassing source-level type checks.

### 21.6 Optimization independence

Safety and correctness MUST remain invariant across optimization levels.

A program that is valid under one optimization level MUST NOT become memory-unsafe under another.

---

## 22. Diagnostics and tooling

The compiler SHOULD provide diagnostics and inspection tools for:

- generic parameter declarations;
- concrete instantiation lists;
- failed trait bounds;
- associated-type mismatches;
- ambiguous implementations;
- overlapping implementations;
- orphan-rule violations;
- specialization conflicts;
- recursive instantiation;
- constraint solver recursion;
- unsupported trait objects;
- object-safety failures;
- generic code size;
- dispatch mechanism selection;
- generated vtables;
- generic compilation metadata.

Developers SHOULD be able to inspect whether a call uses:

- direct static dispatch;
- monomorphized generic code;
- a concrete function pointer;
- dynamic trait-object dispatch;
- another explicitly defined mechanism.

The tooling SHOULD identify allocation and effects introduced by abstraction boundaries.

---

## 23. Formal invariants

| ID | Invariant | Requirement |
|---|---|---|
| `TTH-GEN-INV-001` | Explicit Parameters | Generic parameters have explicit declarations |
| `TTH-GEN-INV-002` | Explicit Arguments | Generic arguments obey Tether's explicit-type policy |
| `TTH-GEN-INV-003` | Parameter Kind Safety | Type, const, and lifetime arguments cannot be confused |
| `TTH-GEN-INV-004` | Generic Type Validity | Every concrete instantiation satisfies type-system rules |
| `TTH-GEN-INV-005` | Generic Layout Validity | Representation rules hold for every permitted instantiation |
| `TTH-GEN-INV-006` | Trait Contract Validity | Implementations satisfy declared trait requirements |
| `TTH-GEN-INV-007` | Method Compatibility | Implemented methods preserve required signatures and contracts |
| `TTH-GEN-INV-008` | Bound Satisfaction | Every generic obligation is satisfied |
| `TTH-GEN-INV-009` | Associated-Type Consistency | Associated-type equalities are valid |
| `TTH-GEN-INV-010` | Supertrait Closure | All transitive supertrait obligations are satisfied |
| `TTH-GEN-INV-011` | Coherence | Trait resolution produces no conflicting implementation |
| `TTH-GEN-INV-012` | Orphan Compliance | Implementations obey crate ownership restrictions |
| `TTH-GEN-INV-013` | Resolution Determinism | Trait selection does not depend on declaration order |
| `TTH-GEN-INV-014` | Solver Termination | Constraint resolution terminates or reports a defined failure |
| `TTH-GEN-INV-015` | Ambiguity Rejection | Ambiguous implementations are not silently selected |
| `TTH-GEN-INV-016` | Monomorphization Validity | Concrete generic instantiations preserve source semantics |
| `TTH-GEN-INV-017` | Recursive Instantiation Safety | Infinite generic expansion is detected |
| `TTH-GEN-INV-018` | Static Dispatch Explicitness | Static dispatch is selected according to defined compile-time rules |
| `TTH-GEN-INV-019` | Dynamic Dispatch Explicitness | Dynamic dispatch is never silently introduced |
| `TTH-GEN-INV-020` | Object Lifetime Safety | Dynamic trait objects cannot outlive their referenced data |
| `TTH-GEN-INV-021` | Vtable Correctness | Dynamic interfaces invoke valid implementations |
| `TTH-GEN-INV-022` | Object-Safety Enforcement | Only valid traits can form supported trait objects |
| `TTH-GEN-INV-023` | Ownership Preservation | Generic abstractions preserve ownership requirements |
| `TTH-GEN-INV-024` | Borrowing Preservation | Generic abstractions preserve aliasing and lifetime requirements |
| `TTH-GEN-INV-025` | Destructor Correctness | Generic values are destroyed according to their concrete type semantics |
| `TTH-GEN-INV-026` | Effect Preservation | Generic and trait-based calls preserve declared effects |
| `TTH-GEN-INV-027` | Context Preservation | Generic calls obey execution-context restrictions |
| `TTH-GEN-INV-028` | Unsafe Trait Soundness | Unsafe implementations satisfy their declared safety contracts |
| `TTH-GEN-INV-029` | Auto-Trait Soundness | Automatic property derivation cannot establish invalid guarantees |
| `TTH-GEN-INV-030` | Interface Metadata Integrity | Generic metadata preserves all required constraints |
| `TTH-GEN-INV-031` | Separate Compilation Correctness | Cross-crate generic resolution preserves interface semantics |
| `TTH-GEN-INV-032` | Backend Preservation | LLVM lowering preserves generic and trait semantics |
| `TTH-GEN-INV-033` | Optimization Independence | Optimizations cannot invalidate generic safety guarantees |
| `TTH-GEN-INV-034` | Resource Transparency | Generic abstraction cannot silently introduce allocation or additional effects |

---

## 24. Required testing

The compiler and standard library MUST test the following.

| Test ID | Test area |
|---|---|
| `TTH-GEN-001` | Generic function declarations |
| `TTH-GEN-002` | Explicit generic argument validation |
| `TTH-GEN-003` | Generic parameter kind validation |
| `TTH-GEN-004` | Generic parameter scoping |
| `TTH-GEN-005` | Duplicate generic parameters |
| `TTH-GEN-006` | Unused generic parameters |
| `TTH-GEN-007` | Generic method declarations |
| `TTH-GEN-008` | Generic function pointers |
| `TTH-GEN-009` | Generic structure instantiation |
| `TTH-GEN-010` | Generic enumeration instantiation |
| `TTH-GEN-011` | Generic union validation |
| `TTH-GEN-012` | Generic aliases |
| `TTH-GEN-013` | Recursive generic types |
| `TTH-GEN-014` | Generic type layout |
| `TTH-GEN-015` | Generic representation attributes |
| `TTH-GEN-016` | Const generic declarations |
| `TTH-GEN-017` | Const generic type checking |
| `TTH-GEN-018` | Const expression evaluation |
| `TTH-GEN-019` | Const arithmetic overflow |
| `TTH-GEN-020` | Const argument equality |
| `TTH-GEN-021` | Const generic constraints |
| `TTH-GEN-022` | Trait declarations |
| `TTH-GEN-023` | Required trait methods |
| `TTH-GEN-024` | Default trait methods |
| `TTH-GEN-025` | Associated types |
| `TTH-GEN-026` | Associated constants |
| `TTH-GEN-027` | Supertrait validation |
| `TTH-GEN-028` | Trait visibility |
| `TTH-GEN-029` | Trait implementation completeness |
| `TTH-GEN-030` | Trait method signature matching |
| `TTH-GEN-031` | Inherent implementations |
| `TTH-GEN-032` | Conditional implementations |
| `TTH-GEN-033` | Multiple implementation detection |
| `TTH-GEN-034` | Negative implementation behavior |
| `TTH-GEN-035` | Basic trait bounds |
| `TTH-GEN-036` | Multiple trait bounds |
| `TTH-GEN-037` | Where-clause resolution |
| `TTH-GEN-038` | Associated-type equality constraints |
| `TTH-GEN-039` | Lifetime-bound validation |
| `TTH-GEN-040` | Effect-bound validation |
| `TTH-GEN-041` | Execution-context constraints |
| `TTH-GEN-042` | Trait implementation coherence |
| `TTH-GEN-043` | Overlapping implementations |
| `TTH-GEN-044` | Orphan-rule enforcement |
| `TTH-GEN-045` | Blanket implementation resolution |
| `TTH-GEN-046` | Specialization conflict detection |
| `TTH-GEN-047` | Trait solver recursion |
| `TTH-GEN-048` | Trait solver termination |
| `TTH-GEN-049` | Trait resolution ambiguity |
| `TTH-GEN-050` | Recursive supertrait rejection |
| `TTH-GEN-051` | Static dispatch correctness |
| `TTH-GEN-052` | Monomorphization correctness |
| `TTH-GEN-053` | Monomorphization recursion |
| `TTH-GEN-054` | Monomorphization code sharing |
| `TTH-GEN-055` | Unused instantiation elimination |
| `TTH-GEN-056` | Generic code-size accounting |
| `TTH-GEN-057` | Dynamic trait object construction |
| `TTH-GEN-058` | Trait object representation |
| `TTH-GEN-059` | Vtable generation |
| `TTH-GEN-060` | Vtable method dispatch |
| `TTH-GEN-061` | Object-safety validation |
| `TTH-GEN-062` | Associated types in trait objects |
| `TTH-GEN-063` | Trait object lifetime enforcement |
| `TTH-GEN-064` | Owned trait object destruction |
| `TTH-GEN-065` | Trait object allocation behavior |
| `TTH-GEN-066` | Generic ownership preservation |
| `TTH-GEN-067` | Generic borrowing preservation |
| `TTH-GEN-068` | Generic destructor correctness |
| `TTH-GEN-069` | Generic pointer validity |
| `TTH-GEN-070` | Generic pinning preservation |
| `TTH-GEN-071` | Trait method effect compatibility |
| `TTH-GEN-072` | Generic context restriction enforcement |
| `TTH-GEN-073` | Unsafe trait declaration |
| `TTH-GEN-074` | Unsafe implementation validation |
| `TTH-GEN-075` | Auto-trait derivation |
| `TTH-GEN-076` | Negative auto-trait implementation |
| `TTH-GEN-077` | Foreign type auto-trait restrictions |
| `TTH-GEN-078` | Generic interface metadata generation |
| `TTH-GEN-079` | Generic interface metadata validation |
| `TTH-GEN-080` | Cross-crate generic instantiation |
| `TTH-GEN-081` | Cross-crate trait implementation resolution |
| `TTH-GEN-082` | Cross-crate coherence |
| `TTH-GEN-083` | Generic body distribution |
| `TTH-GEN-084` | Generic metadata version compatibility |
| `TTH-GEN-085` | LLVM generic lowering |
| `TTH-GEN-086` | LLVM static dispatch lowering |
| `TTH-GEN-087` | LLVM dynamic dispatch lowering |
| `TTH-GEN-088` | Optimization-level semantic equivalence |
| `TTH-GEN-089` | Generic allocation-effect enforcement |
| `TTH-GEN-090` | Generic verification-contract propagation |

Testing SHOULD include adversarial generic programs designed to trigger:

- deeply recursive trait bounds;
- pathological associated-type normalization;
- large overlapping implementation sets;
- excessive monomorphization;
- recursive const expressions;
- large numbers of generic instantiations;
- complex cross-crate trait resolution;
- ambiguous object-safety conditions.

The compiler MUST fail predictably within its defined resource limits.

---

## 25. Open design questions

These questions remain unresolved.

### Generic parameter system

| ID | Question | Why it matters |
|---|---|---|
| `TTH-014-OQ-001` | Which generic parameter categories should the language support: types, consts, lifetimes, effects, or additional compile-time parameters? | Establishes the full expressive scope of generics |
| `TTH-014-OQ-002` | Must every generic argument always be written explicitly, or can a narrowly defined form of generic argument elision exist without introducing type inference? | Determines call-site verbosity and language consistency |
| `TTH-014-OQ-003` | Should generic parameters support named arguments? | Affects readability and parameter ordering |
| `TTH-014-OQ-004` | Should default generic arguments be supported? | Affects abstraction ergonomics and compatibility |
| `TTH-014-OQ-005` | Should generic parameter shadowing be prohibited? | Affects name resolution and diagnostics |
| `TTH-014-OQ-006` | Should generic closures and generic function values be supported directly? | Determines higher-order generic capabilities |
| `TTH-014-OQ-007` | Which const parameter types and compile-time expressions should be legal? | Determines const-generic expressiveness and solver complexity |
| `TTH-014-OQ-008` | Should generic constraints support arbitrary compile-time predicates or only a restricted decidable expression language? | Determines verification and termination complexity |
| `TTH-014-OQ-009` | Should generic type parameter ordering be fixed, or should declarations support named argument binding? | Affects interface stability |

### Trait system

| ID | Question | Why it matters |
|---|---|---|
| `TTH-014-OQ-010` | Should traits support default method implementations? | Determines the expressiveness of reusable behavioral contracts |
| `TTH-014-OQ-011` | Should associated types have default definitions? | Affects implementation compatibility and API evolution |
| `TTH-014-OQ-012` | Should generic associated types be fully supported? | Affects advanced borrowing and abstraction patterns |
| `TTH-014-OQ-013` | Should associated constants participate in generic const expressions? | Connects traits with compile-time computation |
| `TTH-014-OQ-014` | Should trait methods support overloads with identical names but different signatures? | Affects name resolution and method selection |
| `TTH-014-OQ-015` | Should inherent methods be allowed for types defined in other crates? | Affects encapsulation and API extension |
| `TTH-014-OQ-016` | Should trait aliases exist? | Determines support for reusable compound constraints |
| `TTH-014-OQ-017` | Should traits support explicit implementation requirements beyond method signatures, such as algebraic laws? | Connects trait contracts with formal verification |
| `TTH-014-OQ-018` | Should traits support static methods without a `Self` receiver? | Affects type-level factories and construction contracts |
| `TTH-014-OQ-019` | Should trait inheritance be restricted to supertrait composition, or should a broader interface inheritance mechanism exist? | Determines the relationship between traits and subtype-like abstraction |

### Coherence and constraint resolution

| ID | Question | Why it matters |
|---|---|---|
| `TTH-014-OQ-020` | What exact orphan rule should govern trait implementations across crates? | Determines global implementation coherence |
| `TTH-014-OQ-021` | Should overlapping trait implementations be prohibited universally? | Affects consistency and specialization |
| `TTH-014-OQ-022` | Should specialization be supported at all? | Determines whether more-specific implementations can override general ones |
| `TTH-014-OQ-023` | Should negative trait implementations be supported? | Enables explicit exclusion of capabilities |
| `TTH-014-OQ-024` | Should the solver use a deliberately restricted, terminating trait logic or support more expressive recursive resolution? | Determines solver complexity and predictability |
| `TTH-014-OQ-025` | Which trait-resolution failure conditions should be compile-time errors versus resource-limit diagnostics? | Determines compiler failure semantics |
| `TTH-014-OQ-026` | Should coinductive trait resolution be supported? | Affects recursive types and structural capabilities |
| `TTH-014-OQ-027` | Should trait implementation selection be globally coherent across all dependency instances or scoped to explicit dependency contexts? | Affects compilation isolation and implementation visibility |

### Dispatch and representation

| ID | Question | Why it matters |
|---|---|---|
| `TTH-014-OQ-028` | Should static dispatch and monomorphization be the exclusive default for generic calls? | Determines the default execution model |
| `TTH-014-OQ-029` | Should dynamic dispatch use built-in trait objects, explicit interface handles, or both? | Determines runtime polymorphism architecture |
| `TTH-014-OQ-030` | What exact object-safety restrictions should apply? | Determines which traits can become dynamic interfaces |
| `TTH-014-OQ-031` | Should trait objects support owned, borrowed, mutable, and shared forms? | Determines ownership and aliasing capabilities |
| `TTH-014-OQ-032` | Should trait object storage support unsized values and custom allocation strategies? | Affects memory management and dynamic object construction |
| `TTH-014-OQ-033` | Should trait object vtable representation remain entirely compiler-private? | Affects FFI and ABI exposure |
| `TTH-014-OQ-034` | Should dynamic dispatch support multiple traits on one object? | Affects interface composition and vtable design |
| `TTH-014-OQ-035` | Should the compiler support devirtualization when concrete implementations become statically known? | Affects optimization opportunities |
| `TTH-014-OQ-036` | Should monomorphization be unconditional, or should code-sharing mechanisms be part of the language implementation contract? | Affects compile time and executable size |

### Safety, effects, and formal verification

| ID | Question | Why it matters |
|---|---|---|
| `TTH-014-OQ-037` | Should unsafe traits require machine-readable safety contracts? | Determines the auditability of unsafe abstractions |
| `TTH-014-OQ-038` | Should auto traits be a built-in language facility or ordinary compiler-recognized traits? | Determines how structural properties are represented |
| `TTH-014-OQ-039` | Which properties should support automatic derivation? | Affects safety and concurrency guarantees |
| `TTH-014-OQ-040` | Should negative auto-trait implementations be permitted? | Enables explicit restrictions on derived properties |
| `TTH-014-OQ-041` | Should generic bounds be allowed to require formal proofs of behavioral properties? | Connects generic contracts with TTH-006 |
| `TTH-014-OQ-042` | Should trait method contracts support preconditions, postconditions, and invariants inherited by implementations? | Determines behavioral substitutability |
| `TTH-014-OQ-043` | How should effect polymorphism interact with generic trait bounds? | Determines whether effects can be abstracted without becoming implicit |
| `TTH-014-OQ-044` | Should real-time resource bounds be expressible as generic constraints? | Enables compile-time verification of bounded generic components |
| `TTH-014-OQ-045` | Should generic abstractions be permitted to encapsulate unsafe implementations while exposing safe traits? | Determines the boundary between abstraction and trusted code |

### Compilation and distribution

| ID | Question | Why it matters |
|---|---|---|
| `TTH-014-OQ-046` | Should generic implementation bodies be distributed as source, typed IR, or another compiler artifact? | Determines separate-compilation and distribution architecture |
| `TTH-014-OQ-047` | Should generic instantiations be emitted by the defining crate, consuming crate, or through a hybrid mechanism? | Affects compile time, code ownership, and library distribution |
| `TTH-014-OQ-048` | Should public trait implementations be embedded in TMI or separately represented? | Affects trait discovery and interface compatibility |
| `TTH-014-OQ-049` | Should the compiler support explicit specialization export and precompiled generic instantiations? | Affects binary size and compilation time |
| `TTH-014-OQ-050` | Should generic and trait metadata have a compatibility guarantee across compiler releases? | Determines long-term binary and package distribution |
| `TTH-014-OQ-051` | Should users be able to explicitly request monomorphization of a generic declaration? | Enables control over code generation and exported symbols |
| `TTH-014-OQ-052` | Should generic compilation have user-configurable resource limits? | Protects the compiler and build environment from pathological instantiation |
| `TTH-014-OQ-053` | Should generic dispatch and code-size decisions be exposed through compiler reports? | Enables performance and resource auditing |

---

## 26. Completion criteria

TTH-014 is ready for implementation planning when:

1. Generic parameter categories and argument syntax are finalized.
2. Generic type and function semantics are specified.
3. Const generic expression capabilities are defined.
4. Trait declaration and implementation rules are complete.
5. Associated types and constants have formal semantics.
6. Trait bounds and constraint resolution are specified.
7. Coherence and orphan rules are established.
8. Specialization and negative implementation behavior are decided.
9. Static dispatch and monomorphization semantics are complete.
10. Dynamic trait object representation and lifetime rules are specified.
11. Generic ownership, lifetime, and effect behavior is established.
12. Unsafe trait and auto-trait semantics are defined.
13. Cross-crate generic metadata is specified.
14. LLVM lowering responsibilities are established.
15. All invariants have corresponding compiler tests.

# TTH-015: Operators, Overloading, and Conversion Semantics

**Specification ID:** `TTH-015`  
**Title:** Operators, Overloading, and Conversion Semantics  
**Status:** Proposed, awaiting design-question resolution  
**Dependencies:** TTH-001 through TTH-014  
**Primary concern:** Define the semantics of built-in operators, user-defined operator overloading, value conversions, explicit casts, coercions, and representation reinterpretation.

---

## 1. Design objectives

Tether requires an operator and conversion system suitable for high-performance systems programming, numerical computation, hardware interaction, and strongly constrained abstractions.

Operators must remain predictable and must not become a mechanism for hiding expensive operations, unsafe behavior, or undeclared effects.

The language MUST define:

1. Built-in arithmetic and logical operators.
2. Bitwise and comparison operators.
3. Unary and binary operator semantics.
4. Assignment and compound-assignment semantics.
5. Operator precedence and associativity.
6. Operator overloading through explicitly defined contracts.
7. Generic operator constraints.
8. Numeric conversion rules.
9. Explicit and fallible conversions.
10. Implicit coercion rules, if supported.
11. Pointer and address conversions.
12. Representation reinterpretation.
13. Enumeration conversion and discriminant validation.
14. Constant evaluation of operators and conversions.
15. Interaction with ownership, borrowing, effects, and execution contexts.
16. Interaction with LLVM optimization and machine-level arithmetic.
17. Deterministic behavior across supported targets.

**Fundamental principle:** An operator MUST have defined semantics independent of the programmer's expectations about a particular processor, compiler optimization, or underlying machine instruction.

A conversion MUST make its validity, information loss, and representation effects explicit.

An overloaded operator MUST NOT silently bypass the language's type, ownership, effect, safety, or execution-context rules.

## 2. Terminology

| Term | Definition |
|---|---|
| Built-in operator | An operator whose semantics are defined directly by Tether |
| Overloaded operator | An operator whose operation is implemented through an explicitly permitted trait contract |
| Operator expression | An expression containing one or more operators |
| Operand | A value supplied to an operator |
| Result type | The type produced by an operator |
| Conversion | A defined transformation from one type or representation to another |
| Coercion | An implicit conversion permitted by a specific language rule |
| Cast | An explicit conversion expression |
| Numeric conversion | Conversion between numeric types |
| Narrowing conversion | Conversion that may discard representable information |
| Widening conversion | Conversion into a representation with a larger representable range or precision |
| Checked arithmetic | Arithmetic that reports an invalid or overflowing operation |
| Wrapping arithmetic | Arithmetic performed modulo a defined integer range |
| Saturating arithmetic | Arithmetic clamped to a representable boundary |
| Representation reinterpretation | Treating existing bits as another representation without ordinary value conversion |
| Provenance | The authority and origin information associated with a pointer |
| Operator contract | The trait or built-in semantic rule governing an operator |

The compiler MUST distinguish value conversion from representation reinterpretation.

A numerically equivalent value and an identical bit pattern are not interchangeable concepts.

---

## 3. Operator categories

Tether defines the following operator categories.

### 3.1 Arithmetic

Candidate operators:

| Operator | Operation |
|---|---|
| `+` | Addition |
| `-` | Subtraction |
| `*` | Multiplication |
| `/` | Division |
| `%` | Remainder |
| `-x` | Unary negation |
| `+x` | Unary positive operation |

Arithmetic operators operate on compatible numeric operands or user-defined types satisfying the applicable operator contract.

### 3.2 Bitwise

| Operator | Operation |
|---|---|
| `&` | Bitwise AND |
| `|` | Bitwise OR |
| `^` | Bitwise XOR |
| `!` | Bitwise complement or logical negation, depending on operand type |
| `<<` | Left shift |
| `>>` | Right shift |

The language MUST distinguish logical negation from bitwise complement through operand typing and defined operator semantics.

### 3.3 Comparison

| Operator | Operation |
|---|---|
| `==` | Equality |
| `!=` | Inequality |
| `<` | Less than |
| `<=` | Less than or equal |
| `>` | Greater than |
| `>=` | Greater than or equal |

Comparison operators MUST produce an explicitly defined Boolean result type unless a separately specified comparison facility is introduced.

### 3.4 Logical

| Operator | Operation |
|---|---|
| `&&` | Logical conjunction |
| `||` | Logical disjunction |
| `!` | Logical negation |

Logical operators MUST have defined evaluation and short-circuit behavior.

### 3.5 Assignment

| Operator | Operation |
|---|---|
| `=` | Assignment |
| `+=` | Addition assignment |
| `-=` | Subtraction assignment |
| `*=` | Multiplication assignment |
| `/=` | Division assignment |
| `%=` | Remainder assignment |
| `&=` | Bitwise AND assignment |
| `|=` | Bitwise OR assignment |
| `^=` | Bitwise XOR assignment |
| `<<=` | Left-shift assignment |
| `>>=` | Right-shift assignment |

Assignment semantics integrate with TTH-004 and TTH-007.

### 3.6 Access and indirect operations

The following operators or syntactic forms have special semantics:

- `[]` indexing;
- `*` dereference;
- `&` borrowing;
- `&mut` mutable borrowing;
- `()` invocation;
- `?` error propagation;
- `as` explicit casting;
- `.` member access.

They MUST NOT automatically be treated as ordinary arithmetic operators.

Their semantics are governed by the relevant language specifications.

---

## 4. Built-in arithmetic semantics

### 4.1 Numeric categories

Tether MUST distinguish at least:

- signed integer types;
- unsigned integer types;
- floating-point types;
- pointer-sized integer types;
- explicitly defined extended numeric types, if supported.

Each category MUST have defined arithmetic behavior.

### 4.2 Operand compatibility

Built-in arithmetic MUST require compatible operand types.

Tether MUST NOT silently convert operands merely because their values appear numerically compatible.

Example:

```rust
let left: u32 = 10;
let right: u64 = 20;

let result: u64 = left + right;
```

The expression above MUST be rejected unless an explicit conversion or a specifically authorized coercion makes the operands compatible.

### 4.3 Integer arithmetic

Integer operations MUST have precisely defined behavior for:

- addition;
- subtraction;
- multiplication;
- division;
- remainder;
- negation.

The language MUST specify the behavior of every operation whose mathematical result is outside the destination type's representable range.

Integer overflow MUST NOT be left to accidental backend behavior.

### 4.4 Overflow policies

Candidate overflow policies include:

- trap or panic;
- checked result;
- wrapping arithmetic;
- saturating arithmetic;
- compile-time rejection for constant expressions.

The final language semantics MUST define the default behavior and the availability of alternative operations.

### 4.5 Wrapping arithmetic

Wrapping operations perform arithmetic modulo the defined integer width.

For an unsigned \(n\)-bit integer:

\[
a + b \pmod {2^n}
\]

The operation MUST produce the mathematically defined modular result.

Signed wrapping behavior MUST also be defined independently of the host compiler's assumptions.

### 4.6 Checked arithmetic

Checked arithmetic MUST report whether the mathematical operation produced a representable result.

A conceptual interface is:

```rust
let result: Option<u32> = checked_add(left, right);
```

The actual API may instead use a dedicated result structure.

A failed checked operation MUST NOT silently produce a truncated or wrapped value.

### 4.7 Saturating arithmetic

Saturating operations clamp values at the representable boundaries.

For example:

```rust
let result: u8 = saturating_add(250, 20);
```

The resulting value is the maximum representable `u8`.

The exact signed and unsigned behavior MUST be defined.

### 4.8 Division

Integer division MUST specify:

- division by zero;
- negative operand behavior;
- quotient rounding;
- signed minimum divided by negative one;
- remainder sign and magnitude.

The implementation MUST NOT inherit unspecified processor behavior.

### 4.9 Remainder

Remainder semantics MUST be consistent with the language's integer division rule.

For every permitted operation, the relationship between quotient, remainder, and operands MUST be formally defined.

### 4.10 Unary negation

Unary negation MUST define behavior for the minimum representable signed value.

For a signed integer type, its most-negative value may not have a positive counterpart in the same type.

This case MUST follow the selected overflow policy.

### 4.11 Floating-point arithmetic

Floating-point operations MUST follow a defined floating-point semantic model.

The language MUST specify behavior involving:

- NaN;
- positive and negative infinity;
- positive and negative zero;
- subnormal values;
- rounding;
- overflow;
- underflow;
- invalid operations;
- division by zero.

The compiler MUST NOT assume that ordinary real-number algebraic identities always hold for floating-point operations.

### 4.12 Floating-point environment

The language MUST define whether floating-point rounding modes and exception flags are:

- fixed;
- target-dependent;
- explicitly configurable;
- controlled through a defined floating-point environment.

Any supported environment state MUST be represented in the effect and execution model.

### 4.13 Fused operations

Fused multiply-add and other operations with defined fused rounding behavior MUST have explicit semantics.

The compiler MUST NOT silently transform ordinary floating-point expressions into fused operations when doing so violates the selected floating-point mode.

---

## 5. Bitwise operations and shifts

### 5.1 Bitwise operand requirements

Bitwise operators MUST operate on compatible integer or explicitly designated bit-oriented types.

They MUST NOT silently reinterpret floating-point values as integers.

### 5.2 Complement

Bitwise complement MUST operate over the defined width of its operand.

The result MUST NOT depend on an implementation-specific machine integer width.

### 5.3 Shift amount

The language MUST define the valid range of shift amounts.

It MUST specify behavior when a shift amount is:

- negative, where representable;
- equal to the operand width;
- greater than the operand width;
- too large for the implementation's supported shift operation.

The language MUST NOT leave invalid shift behavior to backend or processor conventions.

### 5.4 Left shift

Left-shift semantics MUST define:

- bit movement;
- introduced low-order bits;
- discarded high-order bits;
- overflow relationship;
- signed operand behavior.

### 5.5 Right shift

Right shift MUST define whether signed values use:

- arithmetic right shift;
- logical right shift;
- another explicitly selected operation.

Unsigned right shift and signed right shift MUST have unambiguous semantics.

### 5.6 Hardware bit manipulation

Target-specific bit manipulation instructions MAY be used by LLVM where the resulting behavior is equivalent to the language operation.

Architecture-specific operations with different semantics MUST require explicitly specified intrinsics or unsafe target interfaces.

---

## 6. Comparison semantics

### 6.1 Equality

Equality MUST be defined for every built-in type that supports equality.

The compiler MUST distinguish value equality from representation equality.

Two values with identical bytes are not necessarily equal, and equal values are not necessarily represented by identical bytes.

### 6.2 Floating-point equality

Floating-point equality MUST define the behavior of:

- NaN;
- positive and negative zero;
- infinities;
- ordinary finite values.

The compiler MUST NOT assume equality is reflexive for floating-point types under IEEE-style NaN semantics.

### 6.3 Partial ordering

The language SHOULD distinguish partial ordering from total ordering.

Some value domains do not have a total ordering.

Floating-point values containing NaN are an example.

### 6.4 Equality contracts

For user-defined equality, the language SHOULD establish the expected mathematical properties of the comparison operation.

Candidate properties include:

- symmetry;
- reflexivity where applicable;
- transitivity.

Whether these properties are enforced by formal contracts, documentation, or conventional expectations remains open.

### 6.5 Ordering contracts

Ordering implementations MUST define a consistent comparison relation.

A type MUST NOT silently provide mutually contradictory comparison operations.

The exact relationship between equality and ordering contracts remains open.

### 6.6 Comparison results

Comparison operators MUST produce an explicitly defined result type.

The default candidate is `bool`.

A three-way comparison facility MAY be considered separately.

---

## 7. Logical operators

### 7.1 Boolean operands

Logical operators MUST require Boolean operands unless an explicitly specified conversion mechanism exists.

Integers MUST NOT automatically become Boolean values based on whether they are zero or nonzero.

### 7.2 Short-circuit evaluation

The operators `&&` and `||` MUST use short-circuit evaluation.

For conjunction:

- the left operand is evaluated first;
- the right operand is evaluated only when required to determine the result.

For disjunction:

- the left operand is evaluated first;
- the right operand is evaluated only when required to determine the result.

### 7.3 Side effects

The compiler MUST preserve the observable behavior resulting from short-circuit evaluation.

It MUST NOT execute a skipped operand merely because optimization determines that the expression's final Boolean value is known.

### 7.4 Logical operator overloading

The compiler MUST define whether logical operators can be overloaded.

Any supported overloading mechanism MUST preserve or explicitly replace short-circuit semantics.

An ordinary overloaded method call cannot automatically be assumed to have short-circuit behavior.

### 7.5 Negation

Logical negation MUST produce a Boolean result.

Its behavior MUST remain distinct from bitwise complement.

---

## 8. Assignment and compound assignment

### 8.1 Assignment

Assignment replaces the value of a valid destination according to TTH-004.

The destination MUST satisfy mutability and ownership requirements.

### 8.2 Compound assignment

Compound assignment combines an operation with assignment.

```rust
value += increment;
```

Its semantics MUST define whether it is equivalent to:

```rust
value = value + increment;
```

or uses a distinct compound-assignment contract.

### 8.3 Single evaluation

The destination expression MUST be evaluated exactly once.

Example:

```rust
array[index()] += calculate();
```

The destination calculation MUST NOT be repeated during lowering.

### 8.4 Evaluation order

Operand evaluation order MUST follow TTH-007.

The compiler MUST preserve all observable effects and failure behavior.

### 8.5 Overloaded compound assignment

If compound assignment is overloadable, its implementation MUST have a separately defined contract.

The language MUST specify whether compound assignment requires the corresponding binary operator implementation.

### 8.6 Return semantics

The result type and value category of assignment expressions MUST be defined.

The language MUST specify whether assignment is an expression or statement-only operation.

### 8.7 Self-assignment

The compiler MUST preserve defined behavior for self-assignment.

Any optimization that eliminates or transforms self-assignment MUST preserve the required effects and destruction semantics.

---

## 9. Operator overloading

### 9.1 General model

User-defined types MAY implement supported operator contracts.

Candidate syntax:

```rust
pub struct Vector2 {
    x: f32,
    y: f32,
}

impl Add<Vector2> for Vector2 {
    type Output = Vector2;

    fn add(self, other: Vector2) -> Vector2 {
        Vector2 {
            x: self.x + other.x,
            y: self.y + other.y,
        }
    }
}
```

The example uses a trait-based representation.

The final operator trait declarations MUST be established by the standard library and type-system specification.

### 9.2 Explicit implementation

Operator overloading MUST require an explicit implementation.

A type MUST NOT acquire overloaded behavior merely because it contains fields or methods with matching names.

### 9.3 Built-in precedence

Overloaded operators MUST retain the grammar's predefined precedence and associativity.

An implementation MUST NOT redefine parsing rules.

For example, overloading `*` cannot alter how the parser groups multiplication relative to addition.

### 9.4 Operand constraints

Every overloaded operator MUST define its permitted operand types.

The compiler MUST reject invalid operand combinations.

### 9.5 Result types

An overloaded operator MAY return a type different from its operand types, subject to its trait contract.

This MUST remain visible in the type system.

### 9.6 Ownership behavior

An overloaded operator is a function or trait-method invocation with explicit ownership semantics.

The operator MUST NOT silently copy, clone, consume, borrow, or allocate beyond the behavior permitted by its implementation and declared contracts.

### 9.7 Effects

Overloaded operators MUST obey TTH-007.

If an overloaded operator can allocate, perform I/O, mutate external state, block, suspend, or execute privileged operations, those effects MUST be represented in the relevant trait and callable contracts.

Operator syntax MUST NOT bypass effect checking.

### 9.8 Unsafe implementations

An operator implementation MAY internally use unsafe operations where permitted.

The unsafe requirements MUST remain subject to TTH-010.

### 9.9 Implementation coherence

Operator trait implementations MUST obey TTH-014 coherence and orphan rules.

The compiler MUST reject ambiguous or conflicting implementations.

### 9.10 No implicit operator fallback

If no valid operator implementation exists, the compiler MUST report an error.

It MUST NOT silently fall back to an unrelated conversion or alternate operator.

---

## 10. Operator trait mapping

The following mapping is proposed for the operator trait system.

Final trait names and exact signatures remain subject to standard-library design.

| Syntax | Candidate trait | Operation |
|---|---|---|
| `a + b` | `Add<Rhs>` | Addition |
| `a - b` | `Sub<Rhs>` | Subtraction |
| `a * b` | `Mul<Rhs>` | Multiplication |
| `a / b` | `Div<Rhs>` | Division |
| `a % b` | `Rem<Rhs>` | Remainder |
| `-a` | `Neg` | Negation |
| `+a` | `Pos` | Unary positive |
| `a & b` | `BitAnd<Rhs>` | Bitwise AND |
| `a \| b` | `BitOr<Rhs>` | Bitwise OR |
| `a ^ b` | `BitXor<Rhs>` | Bitwise XOR |
| `!a` | `Not` | Complement or negation |
| `a << b` | `Shl<Rhs>` | Left shift |
| `a >> b` | `Shr<Rhs>` | Right shift |
| `a == b` | `PartialEq<Rhs>` | Equality |
| `a < b` | `PartialOrd<Rhs>` | Partial ordering |
| `a += b` | `AddAssign<Rhs>` | Compound addition |
| `a -= b` | `SubAssign<Rhs>` | Compound subtraction |
| `a *= b` | `MulAssign<Rhs>` | Compound multiplication |
| `a /= b` | `DivAssign<Rhs>` | Compound division |
| `a %= b` | `RemAssign<Rhs>` | Compound remainder |
| `a &= b` | `BitAndAssign<Rhs>` | Compound bitwise AND |
| `a \|= b` | `BitOrAssign<Rhs>` | Compound bitwise OR |
| `a ^= b` | `BitXorAssign<Rhs>` | Compound bitwise XOR |
| `a <<= b` | `ShlAssign<Rhs>` | Compound left shift |
| `a >>= b` | `ShrAssign<Rhs>` | Compound right shift |

The table does not establish that every listed operator is overloadable.

The language MUST separately define which operators remain intrinsically built-in.

### 10.1 Equality and inequality

The language MUST define whether `!=`:

- requires an independent trait method;
- is derived from equality;
- uses a default implementation;
- follows another formally specified rule.

### 10.2 Ordering

The language MUST define whether relational operators share one trait contract or use separate operation-specific contracts.

Partial ordering and total ordering MUST remain distinguishable.

### 10.3 Unary operators

Unary operators MUST have independent implementation requirements.

A binary operation MUST NOT automatically establish its corresponding unary operation.

---

## 11. Indexing and dereference operators

### 11.1 Indexing

The expression:

```rust
container[index]
```

MAY use a built-in array or slice operation or a designated indexing trait.

A candidate trait model is:

```rust
pub trait Index<IndexType> {
    type Output;

    fn index(&self, index: IndexType) -> &Self::Output;
}
```

Mutable indexing may require a separate trait.

### 11.2 Index validity

Indexing MUST define out-of-range behavior.

The language MUST distinguish:

- compile-time-known invalid indices;
- runtime-invalid indices;
- unchecked indexing;
- operations with statically established bounds.

Safe indexing MUST NOT produce out-of-bounds memory access.

### 11.3 Indexing effects

An overloaded indexing operation MUST obey normal effect rules.

The syntax MUST NOT imply that indexing is effect-free when its implementation may have observable effects.

### 11.4 Dereference

Raw pointer dereference MUST follow TTH-005 and TTH-010.

Whether user-defined dereference overloading exists remains open.

Any such mechanism MUST NOT bypass ownership, aliasing, provenance, mutability, or lifetime validation.

### 11.5 Borrowing

Borrow operators MUST retain their dedicated language semantics.

User-defined overloads MUST NOT manufacture ordinary references without satisfying TTH-004.

---

## 12. Explicit conversions

### 12.1 General principle

A conversion transforms a value from one type into another.

Tether MUST distinguish conversions based on:

- value preservation;
- information loss;
- failure possibility;
- representation changes;
- ownership changes;
- lifetime changes;
- safety requirements.

### 12.2 Explicit conversion

The language MUST provide a mechanism for explicitly requesting a conversion.

Candidate syntax:

```rust
let value: u64 = source.convert::<u64>();
```

Alternatively, the language may use explicitly defined conversion traits or cast syntax.

The final syntax remains open.

### 12.3 Conversion contracts

Every user-defined conversion MUST define:

- source type;
- destination type;
- whether it can fail;
- whether it can lose information;
- whether it allocates;
- whether it consumes or borrows the source;
- effects;
- safety requirements.

### 12.4 Infallible conversion

An infallible conversion MUST produce a valid destination value for every valid source value accepted by its declared contract.

The compiler MUST NOT assume an arbitrary conversion is infallible merely because the implementation returns a destination type.

### 12.5 Fallible conversion

A fallible conversion MUST represent failure explicitly.

Candidate API:

```rust
pub trait TryFrom<Source> {
    type Error;

    fn try_from(
        value: Source,
    ) -> Result<Self, Self::Error>;
}
```

The failure result MUST preserve the relevant error information under TTH-009.

### 12.6 Conversion direction

The language MUST distinguish conversion direction.

A conversion from `A` to `B` MUST NOT automatically establish a conversion from `B` to `A`.

### 12.7 Round-trip properties

The language SHOULD allow conversion contracts to specify whether a round trip preserves the original value.

For example:

\[
A \rightarrow B \rightarrow A
\]

may be:

- exact;
- conditionally exact;
- lossy;
- undefined for some input values;
- impossible.

These properties MUST NOT be inferred from the existence of both conversion implementations.

---

## 13. Numeric conversions

### 13.1 Integer widening

Integer widening converts a value into an integer representation with a larger representable range.

The language MUST define the behavior of signed and unsigned conversions separately.

### 13.2 Integer narrowing

Integer narrowing may discard high-order bits or make the mathematical value unrepresentable.

The language MUST distinguish:

- checked narrowing;
- wrapping narrowing;
- saturating narrowing;
- explicitly defined truncating conversion.

A narrowing conversion MUST NOT silently choose one behavior without a declared rule.

### 13.3 Signedness conversion

Conversions between signed and unsigned integer types MUST have explicitly defined semantics.

The language MUST NOT rely on source-language assumptions about implicit signedness conversion.

### 13.4 Integer-to-floating conversion

The compiler MUST define behavior when an integer cannot be represented exactly by the destination floating-point type.

The conversion's rounding semantics MUST be specified.

### 13.5 Floating-to-integer conversion

Floating-point to integer conversion MUST define:

- fractional truncation or rounding;
- NaN behavior;
- positive and negative infinity;
- out-of-range values;
- signed and unsigned destination boundaries.

A conversion that may not produce a valid integer MUST use an explicit failure or other defined policy.

### 13.6 Floating-point width conversion

Conversions between floating-point widths MUST specify rounding and exceptional-value behavior.

### 13.7 Numeric literal conversion

Numeric literals MUST have an explicitly determined type under TTH-003.

A literal MUST NOT be assigned an arbitrary type through implicit inference.

Literal suffixes and explicit type declarations MUST produce deterministic values.

### 13.8 Constant conversion

Conversions performed during constant evaluation MUST obey the same value semantics as their runtime counterparts.

The compiler MUST NOT produce a different result simply because an expression was evaluated at compile time.

---

## 14. Explicit casts

### 14.1 Cast syntax

A cast syntax may use:

```rust
let value: u32 = source as u32;
```

If supported, `as` MUST have a precisely specified set of legal source and destination combinations.

### 14.2 Cast categories

The language MUST distinguish:

- numeric value conversion;
- pointer conversion;
- function pointer conversion;
- enum discriminant conversion;
- representation reinterpretation;
- qualification changes;
- address-space conversion.

A single generic cast operation MUST NOT obscure these distinct semantics.

### 14.3 Lossy casts

A cast that can truncate, wrap, round, saturate, or otherwise lose information MUST have an explicitly documented rule.

The compiler SHOULD provide diagnostics for suspicious narrowing or loss of precision.

### 14.4 Invalid casts

Invalid casts MUST be rejected.

The compiler MUST NOT treat arbitrary bit reinterpretation as an ordinary numeric cast.

### 14.5 Cast and effect semantics

A primitive cast SHOULD be free of external effects.

A user-defined conversion invoked through cast-like syntax MUST still obey all effect and ownership requirements.

---

## 15. Implicit coercions

### 15.1 General model

A coercion is a conversion that occurs without explicit conversion syntax.

Tether MUST define a closed and auditable set of permitted coercions.

The compiler MUST NOT introduce arbitrary user-defined coercions as a general form of overload resolution.

### 15.2 Potential coercion categories

Candidates include:

- reborrowing;
- mutable-to-shared reference conversion;
- array reference to slice reference;
- function item to function pointer;
- never-type conversion;
- explicitly permitted unsizing conversions;
- lifetime shortening;
- safe qualification changes.

The exact set remains open.

### 15.3 Coercion constraints

Every permitted coercion MUST:

- preserve type validity;
- preserve memory safety;
- preserve ownership;
- preserve lifetime correctness;
- avoid hidden allocation unless explicitly specified;
- avoid hidden external effects;
- have deterministic resolution.

### 15.4 No implicit numeric conversion

Tether SHOULD distinguish coercion from numeric conversion.

Implicit numeric conversion MUST NOT be inferred merely because two types are both numeric.

### 15.5 User-defined coercions

Whether user-defined coercions may exist remains an open design question.

If supported, they require strict termination, ambiguity, effect, and safety rules.

### 15.6 Coercion diagnostics

The compiler SHOULD explain which coercion was applied and why.

It SHOULD also identify when an otherwise valid expression requires an explicit conversion.

---

## 16. Pointer and address conversions

### 16.1 Pointer type conversion

Pointer conversions MUST respect:

- provenance;
- address space;
- permissions;
- alignment;
- object validity;
- ownership;
- lifetime.

### 16.2 Mutable and immutable pointers

A conversion from mutable access to shared read-only access MAY be supported under the borrowing rules.

The reverse conversion MUST NOT be permitted unless exclusivity and mutability can be established.

### 16.3 Pointer-to-integer conversion

Converting a pointer to an integer MUST NOT erase the language's provenance model.

An integer containing a pointer's numerical address MUST NOT automatically become authority to access that address.

### 16.4 Integer-to-pointer conversion

Constructing a pointer from an integer MUST require an explicitly defined provenance-recovery or exposed-address operation.

A plain integer-to-pointer cast MUST NOT automatically establish a valid dereferenceable pointer.

### 16.5 Address-space conversion

Conversions between address spaces MUST be explicitly controlled.

A pointer to ordinary memory MUST NOT silently become a device-memory or physical-memory pointer.

### 16.6 Function pointers

Function pointer conversions MUST preserve calling-convention and ABI compatibility.

An arbitrary function pointer MUST NOT be cast into another function pointer type and called without satisfying the relevant ABI contract.

### 16.7 Null pointers

Nullability MUST be explicit in the type model.

A non-null pointer MUST NOT be constructed from a nullable pointer without validation.

---

## 17. Representation reinterpretation

### 17.1 General model

Representation reinterpretation treats existing bits as another type's representation.

This is fundamentally different from numeric conversion.

### 17.2 Validity requirements

A representation reinterpretation MUST establish:

- destination size compatibility;
- destination alignment;
- destination representation validity;
- initialization validity;
- provenance requirements;
- lifetime requirements;
- aliasing requirements.

### 17.3 Invalid bit patterns

Some types do not permit every possible bit pattern.

Reinterpreting arbitrary bytes as such a type MUST NOT create an invalid value.

### 17.4 Uninitialized memory

Uninitialized memory MUST NOT be treated as an initialized value through a representation cast.

TTH-005's initialization model applies.

### 17.5 Union-based reinterpretation

Union access MUST obey the active-member and representation validity rules.

The existence of a union MUST NOT imply unrestricted safe reinterpretation.

### 17.6 Transmute-like operations

A general-purpose representation reinterpretation operation MAY exist only under an explicitly defined unsafe contract.

It MUST NOT become a safe general conversion facility.

### 17.7 Serialization

Representation reinterpretation MUST NOT be treated as portable serialization.

Serialized formats require explicit byte-order, layout, alignment, and validity rules.

---

## 18. Enumeration conversions

### 18.1 Discriminants

Enumeration values MUST have a defined valid discriminant set.

Converting an integer into an enumeration MUST validate that the discriminant is permitted.

### 18.2 Unknown discriminants

Unknown foreign or externally provided discriminants MUST NOT automatically become valid enum values.

### 18.3 Discriminant extraction

Converting an enum into its underlying integer representation MUST follow its declared representation rules.

### 18.4 Exhaustiveness

Conversion MUST NOT undermine exhaustive pattern matching.

If an enum permits unknown or extensible values, that property MUST be represented explicitly in its type semantics.

---

## 19. Conversion traits

The standard library MAY provide named conversion contracts.

Candidate traits include:

| Trait | Purpose |
|---|---|
| `From<T>` | Infallible conversion from `T` |
| `Into<T>` | Conversion into `T` |
| `TryFrom<T>` | Fallible conversion from `T` |
| `TryInto<T>` | Fallible conversion into `T` |
| `AsRef<T>` | Borrowed access through a reference conversion |
| `AsMut<T>` | Mutable borrowed access |
| `Borrow<T>` | Borrowing under a defined equivalence contract |
| `ToOwned` | Producing an owned value from a borrowed representation |

Exact trait names and relationships remain subject to standard-library design.

### 19.1 Explicit invocation

The existence of a conversion trait MUST NOT automatically authorize implicit conversion.

Conversion invocation MUST follow TTH-009's explicit conversion rules.

### 19.2 Infallible conversion contracts

`From<T>` MUST represent a conversion whose declared input domain does not require recoverable failure.

### 19.3 Fallible conversion contracts

`TryFrom<T>` MUST preserve failure information and integrate with `Result`.

### 19.4 Coherence

Conversion trait implementations MUST obey TTH-014 coherence rules.

Conflicting conversion paths MUST be diagnosed rather than resolved arbitrarily.

### 19.5 Conversion chains

The compiler MUST define whether multiple conversion implementations may be composed automatically.

Implicitly chaining conversions MUST NOT occur unless specifically permitted.

Explicit conversion chains MUST preserve intermediate failure and information-loss semantics.

---

## 20. Generic operators and numeric abstractions

### 20.1 Generic arithmetic

Generic functions MAY require operator traits.

```rust
pub fn add_values<T>(
    left: T,
    right: T,
) -> T
where
    T: Add<T, Output = T>,
{
    left + right
}
```

The example assumes an associated result type and a corresponding trait contract.

### 20.2 Numeric traits

The standard library SHOULD provide a structured set of numeric capabilities.

Potential categories include:

- arithmetic;
- integer operations;
- signed operations;
- floating-point operations;
- comparisons;
- zero and one values;
- checked arithmetic;
- wrapping arithmetic;
- saturating arithmetic;
- conversion;
- bit manipulation.

A single universal `Numeric` trait MUST NOT be assumed to represent every useful numeric capability.

### 20.3 Trait composition

Numeric capability traits MAY compose smaller operation contracts.

For example, a type may support addition without supporting division.

Generic algorithms MUST request only the operations they require.

### 20.4 Hardware-specific numeric types

Hardware-specific numeric types MAY implement generic operator contracts.

Examples include:

- SIMD vectors;
- fixed-point numbers;
- arbitrary-precision integers;
- bit fields;
- packed numeric structures;
- architecture-specific register values.

Their effects, representation, and execution costs MUST remain inspectable.

### 20.5 Generic conversion

Generic conversion functions MUST declare the required conversion trait bounds.

The compiler MUST NOT infer that every type implements an arbitrary numeric conversion.

---

## 21. Constant evaluation

### 21.1 General requirement

Every built-in operation permitted in constant evaluation MUST have deterministic compile-time semantics.

### 21.2 Operator evaluation

Constant evaluation MUST use the same defined value semantics as runtime evaluation.

### 21.3 Overloaded operations

Whether overloaded operator methods can execute during constant evaluation MUST be explicitly defined.

If supported, such methods MUST satisfy compile-time execution restrictions.

### 21.4 Constant overflow

Constant arithmetic overflow MUST produce the language-defined result or a compile-time diagnostic according to the selected overflow policy.

It MUST NOT depend on compiler optimization settings.

### 21.5 Conversion evaluation

Constant conversions MUST preserve the same validity and information-loss rules as runtime conversions.

### 21.6 Resource limits

Constant evaluation MUST have defined resource limits.

Exceeding a limit MUST produce a diagnostic rather than uncontrolled compiler resource consumption.

---

## 22. Interaction with ownership, effects, and safety

### 22.1 Ownership

Operator calls and conversions MUST obey TTH-004.

An operator consuming an operand MUST have explicitly defined ownership semantics.

### 22.2 Borrowing

An operator MUST NOT manufacture shared or mutable references without satisfying borrowing and lifetime requirements.

### 22.3 Destruction

Operator evaluation may consume values or produce temporary values.

Their destruction MUST obey TTH-007 and TTH-009.

### 22.4 Effects

Every overloaded operator and user-defined conversion MUST participate in effect checking.

The syntactic compactness of an operator MUST NOT hide an effect.

### 22.5 Panic and failure

Built-in and overloaded operations MUST have defined failure behavior.

Possible behaviors include:

- successful value production;
- explicit error result;
- panic;
- abort;
- a specified non-failing result.

The chosen behavior MUST integrate with TTH-009.

### 22.6 Unsafe behavior

Unsafe representation operations and pointer conversions MUST obey TTH-010.

The compiler MUST distinguish operations that are inherently safe from those whose validity depends on caller-supplied guarantees.

### 22.7 Execution context

An operator implementation MUST obey the execution-context restrictions of its declared method.

A syntactic operator MUST NOT make a blocking or suspending operation valid inside an interrupt handler.

---

## 23. LLVM lowering and backend requirements

### 23.1 Frontend responsibility

Tether owns:

- operator typing;
- overload resolution;
- conversion resolution;
- numeric semantics;
- overflow semantics;
- pointer provenance;
- representation validity;
- effect checking;
- ownership checking;
- execution-context validation.

### 23.2 LLVM responsibility

LLVM owns:

- instruction selection;
- target-specific arithmetic lowering;
- machine-level optimization;
- instruction scheduling;
- register allocation;
- code generation.

### 23.3 Arithmetic flags

LLVM arithmetic flags and metadata MUST only be emitted when their assumptions are justified by Tether semantics.

For example, the compiler MUST NOT mark an arithmetic operation as having no signed overflow if the source operation permits or requires defined overflow behavior.

### 23.4 Floating-point flags

Floating-point optimization flags MUST preserve the language's selected NaN, infinity, rounding, signed-zero, and exception semantics.

### 23.5 Intrinsics

LLVM intrinsics MAY be used when their behavior matches the language-defined operation.

An intrinsic MUST NOT be used to implement an operation with incompatible semantics merely because the generated instruction is faster.

### 23.6 Optimization independence

Program correctness MUST NOT depend on optimization level.

Equivalent source expressions MUST retain their required semantics across supported optimization configurations.

### 23.7 Constant folding

The frontend and LLVM MUST agree on the defined semantics of constant operations.

Compilation-time results MUST match runtime behavior.

---

## 24. Diagnostics and tooling

The compiler SHOULD provide diagnostics for:

- incompatible operator operands;
- missing operator implementations;
- ambiguous overload resolution;
- unsupported operator overloading;
- implicit conversion rejection;
- narrowing conversions;
- precision loss;
- signedness changes;
- invalid numeric casts;
- invalid shifts;
- arithmetic overflow;
- division by zero;
- invalid enum discriminants;
- invalid pointer conversions;
- invalid representation reinterpretation;
- unverified unsafe casts;
- effectful overloaded operators;
- unsupported constant evaluation.

The compiler SHOULD provide an operator and conversion inspection facility that reports:

- selected built-in operation or trait implementation;
- operand types;
- result type;
- selected conversion;
- effects;
- ownership behavior;
- whether a temporary is created;
- whether the operation can fail;
- whether it introduces dynamic dispatch;
- whether an unsafe contract is involved.

---

## 25. Formal invariants

| ID | Invariant | Requirement |
|---|---|---|
| `TTH-OP-INV-001` | Operator Typing | Every operator application has valid operand types |
| `TTH-OP-INV-002` | Operator Determinism | Operator semantics are independent of source discovery order and optimization level |
| `TTH-OP-INV-003` | Numeric Compatibility | Built-in numeric operations require permitted operand compatibility |
| `TTH-OP-INV-004` | Overflow Definition | Every integer overflow case has defined behavior |
| `TTH-OP-INV-005` | Division Validity | Division and remainder edge cases have defined semantics |
| `TTH-OP-INV-006` | Shift Validity | Shift amounts and result behavior are explicitly defined |
| `TTH-OP-INV-007` | Floating-Point Preservation | Floating-point semantics are preserved by compilation and optimization |
| `TTH-OP-INV-008` | Logical Short-Circuit | Logical short-circuit behavior is preserved |
| `TTH-OP-INV-009` | Assignment Single Evaluation | Assignment destinations are evaluated according to the specified single-evaluation rule |
| `TTH-OP-INV-010` | Assignment Ownership | Assignment preserves ownership and borrowing invariants |
| `TTH-OP-INV-011` | Overload Explicitness | User-defined operator behavior requires an explicit valid implementation |
| `TTH-OP-INV-012` | Overload Coherence | Operator resolution is unique and obeys TTH-014 |
| `TTH-OP-INV-013` | Grammar Stability | Overloading cannot alter operator precedence or grammar |
| `TTH-OP-INV-014` | Effect Preservation | Overloaded operations preserve declared effect requirements |
| `TTH-OP-INV-015` | Failure Transparency | Operator failure behavior cannot be silently changed |
| `TTH-OP-INV-016` | Conversion Explicitness | Value conversions follow explicitly defined conversion rules |
| `TTH-OP-INV-017` | Conversion Validity | Every conversion produces a valid destination value or defined failure |
| `TTH-OP-INV-018` | Narrowing Accountability | Information-losing conversions have explicit semantics |
| `TTH-OP-INV-019` | Signedness Accountability | Signed and unsigned conversions have defined behavior |
| `TTH-OP-INV-020` | Float Conversion Validity | Floating-point conversions handle exceptional values deterministically |
| `TTH-OP-INV-021` | Coercion Restriction | Implicit coercions are limited to explicitly authorized rules |
| `TTH-OP-INV-022` | No Implicit Numeric Conversion | Numeric compatibility cannot be established through unapproved implicit conversion |
| `TTH-OP-INV-023` | Pointer Provenance | Pointer conversions preserve or explicitly establish valid provenance |
| `TTH-OP-INV-024` | Address Authority | Integer addresses do not automatically grant pointer dereference authority |
| `TTH-OP-INV-025` | Address-Space Integrity | Address-space conversions obey memory-domain requirements |
| `TTH-OP-INV-026` | Representation Validity | Reinterpreted values satisfy destination representation requirements |
| `TTH-OP-INV-027` | Initialization Validity | Uninitialized memory cannot become an initialized value through reinterpretation |
| `TTH-OP-INV-028` | Enum Validity | Enumeration conversions reject invalid discriminants |
| `TTH-OP-INV-029` | Constant Equivalence | Constant and runtime evaluation have equivalent defined semantics |
| `TTH-OP-INV-030` | Ownership Preservation | Operators and conversions cannot bypass ownership rules |
| `TTH-OP-INV-031` | Lifetime Preservation | Conversions cannot extend or invent invalid lifetimes |
| `TTH-OP-INV-032` | Unsafe Boundary Integrity | Unsafe conversion operations remain subject to TTH-010 |
| `TTH-OP-INV-033` | Backend Semantic Preservation | LLVM lowering preserves all source-level operator and conversion semantics |
| `TTH-OP-INV-034` | Optimization Independence | Optimization cannot invalidate operator or conversion guarantees |

---

## 26. Required testing

The compiler and standard library MUST test:

| Test ID | Test area |
|---|---|
| `TTH-OP-001` | Integer addition |
| `TTH-OP-002` | Integer subtraction |
| `TTH-OP-003` | Integer multiplication |
| `TTH-OP-004` | Integer division |
| `TTH-OP-005` | Integer remainder |
| `TTH-OP-006` | Unary negation |
| `TTH-OP-007` | Signed overflow |
| `TTH-OP-008` | Unsigned overflow |
| `TTH-OP-009` | Minimum signed value negation |
| `TTH-OP-010` | Division by zero |
| `TTH-OP-011` | Minimum signed value divided by negative one |
| `TTH-OP-012` | Wrapping arithmetic |
| `TTH-OP-013` | Checked arithmetic |
| `TTH-OP-014` | Saturating arithmetic |
| `TTH-OP-015` | Signed division rounding |
| `TTH-OP-016` | Remainder sign behavior |
| `TTH-OP-017` | Floating-point addition |
| `TTH-OP-018` | Floating-point exceptional values |
| `TTH-OP-019` | NaN equality |
| `TTH-OP-020` | Signed zero behavior |
| `TTH-OP-021` | Floating-point rounding |
| `TTH-OP-022` | Subnormal behavior |
| `TTH-OP-023` | Fused operation semantics |
| `TTH-OP-024` | Bitwise AND |
| `TTH-OP-025` | Bitwise OR |
| `TTH-OP-026` | Bitwise XOR |
| `TTH-OP-027` | Bitwise complement |
| `TTH-OP-028` | Left shift |
| `TTH-OP-029` | Right shift |
| `TTH-OP-030` | Invalid shift amounts |
| `TTH-OP-031` | Signed right shift semantics |
| `TTH-OP-032` | Equality comparisons |
| `TTH-OP-033` | Partial ordering |
| `TTH-OP-034` | Total ordering |
| `TTH-OP-035` | Logical conjunction |
| `TTH-OP-036` | Logical disjunction |
| `TTH-OP-037` | Short-circuit side effects |
| `TTH-OP-038` | Logical operand type validation |
| `TTH-OP-039` | Assignment semantics |
| `TTH-OP-040` | Compound assignment |
| `TTH-OP-041` | Assignment destination single evaluation |
| `TTH-OP-042` | Self-assignment |
| `TTH-OP-043` | Operator precedence |
| `TTH-OP-044` | Operator associativity |
| `TTH-OP-045` | Overloaded addition |
| `TTH-OP-046` | Overloaded subtraction |
| `TTH-OP-047` | Overloaded multiplication |
| `TTH-OP-048` | Overloaded comparison |
| `TTH-OP-049` | Overloaded unary operations |
| `TTH-OP-050` | Overloaded compound assignment |
| `TTH-OP-051` | Operator implementation coherence |
| `TTH-OP-052` | Overload ambiguity |
| `TTH-OP-053` | Overload effect propagation |
| `TTH-OP-054` | Overload ownership behavior |
| `TTH-OP-055` | Overloaded operation failure |
| `TTH-OP-056` | Built-in operator fallback rejection |
| `TTH-OP-057` | Indexing bounds |
| `TTH-OP-058` | Mutable indexing |
| `TTH-OP-059` | Dereference validity |
| `TTH-OP-060` | Explicit infallible conversion |
| `TTH-OP-061` | Explicit fallible conversion |
| `TTH-OP-062` | Conversion direction |
| `TTH-OP-063` | Conversion chain behavior |
| `TTH-OP-064` | Integer widening |
| `TTH-OP-065` | Integer narrowing |
| `TTH-OP-066` | Signedness conversion |
| `TTH-OP-067` | Integer-to-floating conversion |
| `TTH-OP-068` | Floating-to-integer conversion |
| `TTH-OP-069` | Floating-width conversion |
| `TTH-OP-070` | Numeric literal conversion |
| `TTH-OP-071` | Constant conversion equivalence |
| `TTH-OP-072` | Explicit cast validity |
| `TTH-OP-073` | Lossy cast diagnostics |
| `TTH-OP-074` | Implicit coercion rules |
| `TTH-OP-075` | Reborrow coercion |
| `TTH-OP-076` | Array-to-slice coercion |
| `TTH-OP-077` | Function-item conversion |
| `TTH-OP-078` | Lifetime coercion |
| `TTH-OP-079` | User-defined coercion ambiguity |
| `TTH-OP-080` | Pointer-to-integer conversion |
| `TTH-OP-081` | Integer-to-pointer conversion |
| `TTH-OP-082` | Pointer provenance preservation |
| `TTH-OP-083` | Address-space conversion |
| `TTH-OP-084` | Function pointer ABI conversion |
| `TTH-OP-085` | Nullable pointer validation |
| `TTH-OP-086` | Representation reinterpretation |
| `TTH-OP-087` | Invalid bit-pattern rejection |
| `TTH-OP-088` | Uninitialized representation rejection |
| `TTH-OP-089` | Union reinterpretation |
| `TTH-OP-090` | Enum discriminant validation |
| `TTH-OP-091` | Invalid enum conversion |
| `TTH-OP-092` | Operator constant evaluation |
| `TTH-OP-093` | Overloaded constant evaluation |
| `TTH-OP-094` | Constant evaluation resource limits |
| `TTH-OP-095` | Ownership preservation |
| `TTH-OP-096` | Lifetime preservation |
| `TTH-OP-097` | Effect checking |
| `TTH-OP-098` | Unsafe conversion enforcement |
| `TTH-OP-099` | LLVM arithmetic lowering |
| `TTH-OP-100` | Optimization-level semantic equivalence |

Testing SHOULD include differential and property-based checks for numeric operations, with independent reference implementations for integer arithmetic, floating-point conversions, and pointer validity rules.

The test suite MUST cover every supported target architecture and relevant integer width.

---

## 27. Open design questions

These questions remain unresolved.

### Operator semantics

| ID | Question | Why it matters |
|---|---|---|
| `TTH-015-OQ-001` | What should the default integer overflow policy be: panic, checked failure, wrapping behavior, or another defined policy? | Determines fundamental arithmetic semantics |
| `TTH-015-OQ-002` | Should overflow behavior be selectable per operation, type, compilation profile, or package? | Determines how arithmetic policy is controlled |
| `TTH-015-OQ-003` | Should signed integer representation be fixed to two's complement? | Affects numerical representation and cross-target consistency |
| `TTH-015-OQ-004` | What exact division rounding and remainder rules should signed integers use? | Determines portable division semantics |
| `TTH-015-OQ-005` | Should invalid shifts panic, return an error, produce a defined result, or be rejected only when statically known? | Determines shift safety |
| `TTH-015-OQ-006` | Should floating-point behavior follow strict IEEE semantics by default, or provide configurable numerical modes? | Affects reproducibility and optimization |
| `TTH-015-OQ-007` | Should floating-point exception flags and rounding modes be exposed as explicit effects or execution state? | Connects numerical behavior with the effect system |
| `TTH-015-OQ-008` | Should the compiler permit automatic fused multiply-add transformations? | Affects numerical consistency and performance |
| `TTH-015-OQ-009` | Should comparisons use Boolean results exclusively, or should a three-way comparison result be a core facility? | Determines ordering abstractions |
| `TTH-015-OQ-010` | Should logical `&&` and `||` remain permanently non-overloadable? | Protects short-circuit semantics |

### Operator overloading

| ID | Question | Why it matters |
|---|---|---|
| `TTH-015-OQ-011` | Which operators should be overloadable, and which must remain built-in language operations? | Determines the abstraction surface |
| `TTH-015-OQ-012` | Should `!=` be independently overloadable or defined through equality? | Establishes comparison consistency |
| `TTH-015-OQ-013` | Should relational operators use partial ordering, total ordering, or separate contracts? | Handles values without a total order |
| `TTH-015-OQ-014` | Should compound assignment require a separate trait implementation from the corresponding binary operator? | Determines mutation semantics and implementation flexibility |
| `TTH-015-OQ-015` | Should indexing be overloadable through traits, or remain a dedicated compiler-controlled operation? | Affects custom containers and bounds guarantees |
| `TTH-015-OQ-016` | Should dereference and call operators be overloadable? | Affects language complexity and implicit behavior |
| `TTH-015-OQ-017` | Should overloaded operators be required to satisfy a restricted effect contract? | Prevents compact syntax from hiding expensive operations |
| `TTH-015-OQ-018` | Should operator methods be required to avoid blocking, suspension, and allocation? | Affects real-time predictability |
| `TTH-015-OQ-019` | Should the standard library define a complete family of operator traits or only the commonly used operations? | Determines standard abstraction coverage |
| `TTH-015-OQ-020` | Should operator overloading permit different operand and result types? | Determines expressive flexibility |
| `TTH-015-OQ-021` | Should an operator implementation be allowed to consume one operand while borrowing the other? | Affects ownership semantics |
| `TTH-015-OQ-022` | Should overloaded operators support explicit specialization under TTH-014 rules? | Connects operator resolution with trait specialization |

### Conversion semantics

| ID | Question | Why it matters |
|---|---|---|
| `TTH-015-OQ-023` | Should `as` exist as a general cast operator, or should separate syntax distinguish numeric, pointer, and representation conversions? | Determines conversion clarity |
| `TTH-015-OQ-024` | Which numeric conversions, if any, should be infallible? | Determines safe conversion coverage |
| `TTH-015-OQ-025` | Should narrowing conversions always be fallible, or may explicitly selected truncating and wrapping conversions exist? | Determines information-loss policy |
| `TTH-015-OQ-026` | Should saturating conversion be a built-in operation or a standard-library trait? | Determines numeric abstraction design |
| `TTH-015-OQ-027` | Should floating-to-integer conversion truncate, round, saturate, fail, or provide multiple explicit operations? | Determines exceptional conversion behavior |
| `TTH-015-OQ-028` | Should conversion traits follow `From` and `TryFrom` conventions, or use a different naming and direction model? | Establishes standard conversion APIs |
| `TTH-015-OQ-029` | Should the language allow conversion chains automatically? | Affects implicit complexity and ambiguity |
| `TTH-015-OQ-030` | Should user-defined conversions ever participate in implicit coercion? | Determines whether custom conversions can be hidden |
| `TTH-015-OQ-031` | Should numeric literals require suffixes or explicit type annotations in every ambiguous context? | Reinforces the no-inference policy |
| `TTH-015-OQ-032` | Should conversion contracts support formal round-trip guarantees? | Enables stronger conversion verification |

### Coercions and pointers

| ID | Question | Why it matters |
|---|---|---|
| `TTH-015-OQ-033` | Which implicit coercions should be permitted at all? | Determines the boundary between explicitness and usability |
| `TTH-015-OQ-034` | Should reborrowing and lifetime shortening happen implicitly? | Affects borrowing syntax and safety |
| `TTH-015-OQ-035` | Should array-to-slice and function-item-to-function-pointer coercions be implicit? | Determines common language ergonomics |
| `TTH-015-OQ-036` | Should dereference-based coercions exist? | Affects implicit method and function argument resolution |
| `TTH-015-OQ-037` | Should arbitrary pointer-to-integer conversions be allowed in safe code? | Connects casts with provenance and memory authority |
| `TTH-015-OQ-038` | What explicit operation should recover pointer provenance from an exposed address? | Determines address reconstruction rules |
| `TTH-015-OQ-039` | Should address-space conversions require dedicated capability-bearing APIs? | Affects hardware and physical-memory safety |
| `TTH-015-OQ-040` | Should representation reinterpretation use a dedicated intrinsic, unsafe function, or both? | Defines the trusted boundary for bit-level operations |

### Constant evaluation and backend behavior

| ID | Question | Why it matters |
|---|---|---|
| `TTH-015-OQ-041` | Should overloaded operators be usable during constant evaluation? | Connects trait execution with compile-time computation |
| `TTH-015-OQ-042` | What operations and effects should constant-evaluable conversions be permitted to use? | Determines compile-time execution restrictions |
| `TTH-015-OQ-043` | Should constant evaluation use exactly the same floating-point environment as runtime execution? | Affects deterministic numerical results |
| `TTH-015-OQ-044` | Should the compiler expose warnings for potentially lossy or suspicious arithmetic conversions by default? | Affects diagnostics and code review |
| `TTH-015-OQ-045` | Should arithmetic and conversion behavior be formally verified against a mathematical reference model? | Determines verification depth |
| `TTH-015-OQ-046` | Should target-specific arithmetic operations be exposed through standard operator traits, dedicated intrinsics, or both? | Separates portable semantics from hardware-specific behavior |

---

## 28. Completion criteria

TTH-015 is ready for implementation planning when:

1. Built-in operator semantics are completely specified.
2. Integer overflow and division behavior are defined.
3. Floating-point semantics are established.
4. Bitwise and shift operations have precise behavior.
5. Operator precedence and associativity are consistent with TTH-002.
6. Operator overloading rules are complete.
7. Operator trait mappings are finalized.
8. Ownership and effect requirements for overloaded operations are defined.
9. Numeric conversion semantics are complete.
10. Explicit casts and implicit coercions are distinguished.
11. Pointer and address conversion semantics preserve provenance.
12. Representation reinterpretation has an explicit safety boundary.
13. Enum conversion and discriminant validation are specified.
14. Constant evaluation matches runtime semantics.
15. LLVM lowering preserves the defined operations.
16. All formal invariants have corresponding tests.

# TTH-016: Control Flow, Pattern Matching, and Expression Semantics

**Specification ID:** `TTH-016`  
**Title:** Control Flow, Pattern Matching, and Expression Semantics  
**Status:** Proposed, awaiting design-question resolution  
**Dependencies:** TTH-001 through TTH-015  
**Primary concern:** Define the semantics of expressions, statements, structured control flow, pattern matching, branching, iteration, scope exits, and control-flow-dependent ownership and initialization.

---

## 1. Design objectives

Tether requires a control-flow system that is predictable, statically analyzable, and compatible with its strict ownership and effect systems.

Control flow is particularly important in systems programming because incorrect branch handling, partial initialization, invalid cleanup, and unreachable execution paths can compromise memory safety and reliability.

Tether MUST provide:

1. Explicit conditional execution.
2. Structured loops and iteration.
3. Pattern matching and destructuring.
4. Exhaustiveness and unreachable-pattern checking.
5. Explicit control-flow exits.
6. Defined block and expression semantics.
7. Deterministic expression evaluation.
8. Scope and temporary lifetime rules.
9. Control-flow-aware ownership and borrowing analysis.
10. Definite-initialization analysis.
11. Correct cleanup across every control-flow exit.
12. Explicit divergence semantics.
13. Compile-time evaluation rules for permitted control-flow constructs.
14. Formal control-flow analysis suitable for verification.
15. Predictable lowering into LLVM IR.

**Fundamental principle:** Every reachable execution path MUST have well-defined control-flow, value, ownership, initialization, and cleanup semantics.

The compiler MUST NOT accept a control-flow path that can violate Tether's type, ownership, lifetime, or initialization guarantees.

---

## 2. Terminology

| Term | Definition |
|---|---|
| Expression | A construct that evaluates according to defined language semantics and produces a value or diverges |
| Statement | A construct executed for its defined effects without necessarily producing a value |
| Block | A scoped sequence of declarations and expressions |
| Basic block | A compiler-level sequence of instructions with a defined control-flow entry and exit |
| Branch | A conditional or unconditional transfer of execution |
| Control-flow graph | A graph representing possible execution paths |
| Pattern | A structural description used to test and extract values |
| Destructuring | Extracting components from a compound value |
| Match arm | A pattern and associated execution body within a match expression |
| Exhaustiveness | The property that every permitted input value is covered by a pattern set |
| Reachability | Whether a statement or expression can execute under the language semantics |
| Divergence | Execution that does not produce a normal return value |
| Definite initialization | The property that a value has been initialized before every permitted read |
| Scope exit | Leaving a lexical or semantic scope through normal or abnormal control flow |
| Cleanup | Destruction or other mandatory scope-exit processing |
| Temporary | A value created during expression evaluation with a defined lifetime |
| Place expression | An expression identifying a storage location rather than merely producing an independent value |
| Value expression | An expression producing a value |
| Control-flow exit | A transfer of execution out of the current block, function, loop, or task |

---

## 3. Expression and statement model

### 3.1 General semantics

Tether MUST distinguish expressions from statements.

An expression evaluates to a value of a statically determined type, or it diverges.

A statement executes according to its defined semantics and does not necessarily produce a value.

### 3.2 Expression types

Every expression MUST have an explicit type determined by the language's type system.

The compiler MUST NOT use unrestricted expression inference to determine omitted types.

The type of a compound expression MUST follow its explicitly specified typing rules.

### 3.3 Statement termination

The language MUST define how statements are terminated and how statement sequences are parsed.

A statement MUST NOT become an expression merely because its syntax appears at the end of a block.

### 3.4 Unit type

Tether SHOULD provide an explicit unit type representing the absence of a meaningful value.

Candidate spelling:

```rust
()
```

Operations that produce no meaningful result MAY use unit as their result type.

Unit MUST remain distinct from uninitialized storage, null pointers, and absent optional values.

### 3.5 Never type

Tether SHOULD provide a never type representing expressions that cannot complete normally.

Candidate spelling:

```rust
!
```

Examples include:

```rust
panic!("unrecoverable failure");
abort();
loop {
    perform_operation();
}
```

These expressions do not produce an ordinary result.

The never type MUST NOT be confused with an uninitialized value or an invalid type.

### 3.6 Block expressions

A block MAY produce the value of its final expression.

```rust
let result: u32 = {
    let first: u32 = 20;
    let second: u32 = 22;

    first + second
};
```

The block's result type MUST be the type of its final expression when the syntax and typing rules designate that expression as the block result.

A terminating statement at the end of a block MUST follow the defined unit-result rules.

### 3.7 Nested blocks

Nested blocks create nested scopes.

Their declarations and temporary values MUST obey the corresponding scope and lifetime rules.

Leaving an inner block MUST perform all required cleanup before execution continues outside that block.

### 3.8 Expression categories

Tether MUST distinguish expressions that identify storage from expressions that produce independent values.

This distinction is necessary for:

- assignment;
- borrowing;
- mutation;
- pattern matching;
- pointer operations;
- ownership transfers;
- temporary lifetime management.

The exact place-expression and value-expression taxonomy MUST be consistent with TTH-004.

---

## 4. Evaluation order

### 4.1 Deterministic evaluation

Expression evaluation MUST follow a deterministic order.

The proposed default is left-to-right evaluation of operands and subexpressions unless a language rule explicitly specifies otherwise.

This continues the execution-semantics requirement established by TTH-007.

### 4.2 Conditional evaluation

Only the selected conditional branch is evaluated.

Expressions in unselected branches MUST NOT execute.

### 4.3 Short-circuit expressions

Logical conjunction and disjunction MUST preserve the short-circuit semantics defined in TTH-015.

### 4.4 Function arguments

Function arguments MUST be evaluated according to a defined order.

The compiler MUST NOT reorder effectful expressions in a way that changes observable behavior.

### 4.5 Assignment destinations

Assignment destinations MUST obey the single-evaluation requirement established in TTH-015.

### 4.6 Pattern evaluation

Pattern matching MUST define when scrutinee evaluation occurs, when structural tests occur, and when bindings become available.

A scrutinee MUST NOT be evaluated repeatedly merely because multiple match arms exist.

### 4.7 Observable effects

The compiler MUST preserve observable behavior arising from expression evaluation.

An optimization MUST NOT remove, duplicate, or reorder an operation when doing so changes required language semantics.

### 4.8 Failure during evaluation

An expression that fails through an explicit error, panic, or other defined failure mechanism MUST follow TTH-007 and TTH-009.

Any partially created values MUST receive the cleanup required by the language.

---

## 5. Conditional execution

### 5.1 If expressions

Tether SHOULD provide conditional expressions.

Candidate syntax:

```rust
if condition {
    execute_primary();
} else {
    execute_alternative();
}
```

The condition MUST have the required Boolean type.

Integers, pointers, and arbitrary values MUST NOT implicitly convert to Boolean conditions.

### 5.2 If-else expressions

An `if` expression with an `else` branch MAY produce a value.

```rust
let result: u32 =
    if condition {
        100
    } else {
        200
    };
```

Every normally completing branch MUST produce a compatible result type.

A diverging branch MAY be permitted without producing a value, subject to the never-type rules.

### 5.3 Missing else branch

An `if` without an `else` MUST have a defined result type.

A candidate rule is that it produces unit when the condition is false.

The compiler MUST reject attempts to treat such an expression as producing an arbitrary value.

### 5.4 Else-if chains

Multiple conditions MAY be chained.

```rust
if condition_a {
    operation_a();
} else if condition_b {
    operation_b();
} else {
    operation_default();
}
```

Conditions MUST be evaluated in source order.

Later conditions MUST NOT execute after an earlier branch has been selected.

### 5.5 Nested conditions

Nested conditionals MUST obey ordinary scope and ownership rules.

The compiler MUST correctly track initialization, moves, and borrows across every branch.

### 5.6 Pattern conditions

Pattern-based conditions MAY be supported through constructs such as `if let`.

Their semantics MUST integrate with the pattern-matching rules in this specification.

---

## 6. Pattern matching

### 6.1 General model

Pattern matching tests a value against one or more structural patterns and selects an associated execution path.

Candidate syntax:

```rust
match value {
    PatternA => execute_a(),
    PatternB => execute_b(),
}
```

Pattern matching MUST be statically checked.

### 6.2 Scrutinee

The expression being matched is the scrutinee.

The scrutinee MUST be evaluated exactly once.

Its ownership and borrowing behavior MUST be explicitly defined.

### 6.3 Pattern categories

The proposed pattern system includes:

| Pattern category | Purpose |
|---|---|
| Wildcard | Matches any permitted value |
| Binding | Matches and binds a value |
| Literal | Matches a specific literal value |
| Range | Matches values within a defined range |
| Tuple | Matches tuple structure |
| Structure | Matches named fields |
| Enumeration | Matches an enumeration variant |
| Slice | Matches array or slice structure |
| Reference | Matches through a reference |
| Or-pattern | Matches any of several alternative patterns |
| Constant | Matches a permitted compile-time constant |
| Destructuring | Extracts nested components |
| Rest | Matches a permitted remaining portion of a structure |

The exact grammar MUST be consistent with TTH-002.

### 6.4 Wildcard patterns

A wildcard pattern matches any value permitted by the matched type.

Candidate syntax:

```rust
match value {
    _ => handle_value(),
}
```

The wildcard MUST NOT bind or consume the value beyond the defined scrutinee ownership behavior.

### 6.5 Binding patterns

A binding pattern assigns an identifier to the matched value or permitted reference.

```rust
match value {
    result => process(result),
}
```

Binding behavior MUST define whether the binding:

- copies the value;
- moves the value;
- borrows the value;
- mutably borrows the value.

These behaviors MUST NOT be inferred ambiguously from incidental compiler decisions.

### 6.6 Literal patterns

Literal patterns MUST compare values according to the relevant equality semantics.

Floating-point literal patterns require special consideration for NaN, signed zero, and other exceptional values.

The language MUST define whether floating-point pattern matching is permitted and how it behaves.

### 6.7 Range patterns

Range patterns MAY match values within a statically defined interval.

The language MUST define:

- inclusive and exclusive range boundaries;
- permitted endpoint types;
- overflow behavior;
- ordering requirements;
- behavior for non-total ordering domains.

Range matching MUST be deterministic.

### 6.8 Tuple patterns

Tuple patterns MAY destructure tuple values.

The tuple arity and component types MUST be checked statically.

### 6.9 Structure patterns

Structure patterns MAY select named fields.

```rust
match request {
    Request {
        identifier,
        flags,
    } => process(identifier, flags),
}
```

The compiler MUST enforce field visibility and initialization validity.

### 6.10 Enumeration patterns

Enumeration patterns MUST support matching individual variants and destructuring their associated values.

```rust
match result {
    Result::Ok(value) => process(value),
    Result::Err(error) => report(error),
}
```

Every variant MUST be accounted for in exhaustiveness analysis unless an appropriate catch-all pattern exists.

### 6.11 Slice patterns

Slice patterns MAY match array and slice structures.

The compiler MUST validate:

- element compatibility;
- fixed prefix requirements;
- fixed suffix requirements;
- remaining elements;
- length conditions;
- borrowing and ownership behavior.

### 6.12 Reference patterns

Reference patterns MUST respect the borrowing model.

Matching through a reference MUST NOT create additional unauthorized aliases.

A mutable reference pattern MUST require valid exclusive access.

### 6.13 Or-patterns

An or-pattern matches when any listed alternative matches.

Candidate syntax:

```rust
match value {
    State::Starting | State::Stopping => handle_transition(),
    State::Running => handle_running(),
}
```

Every alternative MUST bind compatible names with compatible types and borrowing modes.

### 6.14 Nested patterns

Patterns MAY contain other patterns.

The compiler MUST recursively validate nested structure and bindings.

### 6.15 Rest patterns

Rest patterns MAY represent an unspecified portion of an aggregate or sequence.

The language MUST define their permitted positions and binding behavior.

### 6.16 Pattern precedence

Pattern grammar MUST be unambiguous.

The parser MUST define how nested patterns, ranges, alternatives, and bindings associate.

---

## 7. Match expressions

### 7.1 General syntax

A match expression contains:

- one scrutinee;
- one or more match arms;
- a pattern for each arm;
- an optional guard;
- an associated expression or block.

### 7.2 Arm selection

Arms MUST be considered according to a defined ordering rule.

A candidate rule is first matching arm in source order.

The first arm whose pattern and guard both match is selected.

### 7.3 Arm bodies

A match arm body MAY be an expression or block.

The result type of the complete match expression MUST be compatible across all normally completing arms.

### 7.4 Exhaustiveness

A match expression MUST be exhaustive unless the language explicitly provides a partial matching construct with defined failure semantics.

For a closed enumeration, every permitted variant MUST be covered.

For a Boolean value, both Boolean outcomes MUST be covered.

For integer domains, range patterns and catch-all patterns MUST be handled according to the defined coverage model.

### 7.5 Unreachable patterns

The compiler SHOULD diagnose patterns that can never be selected.

Examples include:

- an arm fully shadowed by an earlier catch-all pattern;
- an impossible enumeration variant;
- an incompatible literal;
- a range with no possible values;
- an arm rendered unreachable by previous unguarded patterns.

Warnings and hard-error behavior remain open.

### 7.6 Guarded patterns

A match arm MAY have a guard.

Candidate syntax:

```rust
match value {
    Some(number) if number > 10 => large(),
    Some(number) => ordinary(number),
    None => empty(),
}
```

A guard is evaluated only after its pattern matches.

If the guard evaluates to false, matching continues with later arms.

Guard evaluation MUST obey TTH-007 effects and evaluation-order rules.

### 7.7 Guard effects

Pattern guards MAY execute effects only if permitted by the language's expression and effect rules.

The compiler MUST account for partial execution when a guard fails.

A guard MUST NOT leave partially initialized or invalid ownership state.

### 7.8 Exhaustiveness with guards

A guarded pattern MUST NOT automatically count as covering every value matched by its structural pattern.

A false guard may allow execution to continue into later arms.

The exhaustiveness algorithm MUST account for that possibility.

### 7.9 Match result type

All normally completing arm expressions MUST have compatible result types.

Diverging arms MAY be handled through the never-type rules.

### 7.10 Match scrutinee ownership

The language MUST define whether matching:

- moves the scrutinee;
- borrows the scrutinee;
- permits per-pattern movement;
- requires explicit reference patterns;
- allows copying of selected fields.

Partial moves MUST be tracked accurately.

### 7.11 Non-exhaustive external types

The language MUST define behavior when matching types that may acquire additional variants across crate or ABI boundaries.

A non-exhaustive external enumeration MUST NOT silently permit an exhaustive match that becomes invalid under a supported compatibility model.

---

## 8. Destructuring and binding semantics

### 8.1 General model

Destructuring extracts components from a value and binds them to identifiers.

It MUST obey ownership, borrowing, and definite-initialization rules.

### 8.2 Declaration destructuring

Candidate syntax:

```rust
let Point {
    x,
    y,
} = point;
```

The compiler MUST determine whether the matched pattern is irrefutable.

A destructuring declaration MUST NOT silently fail at runtime unless it uses an explicitly refutable construct.

### 8.3 Refutable and irrefutable patterns

An irrefutable pattern is guaranteed to match every valid value of its input type.

A refutable pattern may fail for some valid values.

The compiler MUST distinguish these categories.

A declaration construct requiring guaranteed binding MUST reject refutable patterns.

### 8.4 Partial destructuring

Destructuring MAY move or borrow selected fields without consuming the entire aggregate, subject to TTH-004.

The compiler MUST track partially moved structures.

It MUST prohibit operations that require a fully initialized or fully owned object when parts have already been moved.

### 8.5 Ignored fields

Patterns MAY explicitly ignore fields.

Ignored fields MUST still obey the relevant destruction and ownership rules.

Ignoring a field MUST NOT silently suppress its required destructor.

### 8.6 Binding modes

Tether MUST define explicit binding modes.

Candidate modes include:

- move;
- copy;
- shared borrow;
- mutable borrow.

The syntax and whether any binding mode is the default remain open.

### 8.7 Binding consistency

All bindings created by the same pattern alternative MUST have compatible types and binding modes.

The compiler MUST reject inconsistent or ambiguous binding behavior.

---

## 9. Let declarations and conditional bindings

### 9.1 Ordinary let

A `let` declaration establishes a binding.

```rust
let identifier: u64 = 42;
```

The declared type MUST be explicit under TTH-003.

### 9.2 Pattern let

A `let` declaration MAY use an irrefutable pattern.

```rust
let (left, right): (u32, u32) = pair;
```

The compiler MUST verify every component.

### 9.3 Initialization

A binding MUST be initialized before any permitted read.

Definite-initialization analysis MUST account for every reachable control-flow path.

### 9.4 Conditional let

A conditional binding construct MAY be supported.

```rust
if let Some(value) = optional {
    process(value);
}
```

The binding is available only within the scope established by the construct.

### 9.5 While-let

A loop MAY repeatedly evaluate a refutable binding pattern.

```rust
while let Some(item) = iterator.next() {
    process(item);
}
```

The language MUST define when the scrutinee is evaluated and how bindings are destroyed at each iteration boundary.

### 9.6 Let-else

An early-failure declaration form MAY be supported.

```rust
let Some(value) = optional else {
    return Err(Error::MissingValue);
};
```

The alternative branch MUST diverge from the continuation that requires the binding.

The compiler MUST verify the control-flow and definite-initialization conditions.

### 9.7 Shadowing

The compiler MUST define whether a binding may shadow an existing binding.

Shadowing MUST NOT permit access to an invalidated or partially moved value.

### 9.8 Binding lifetime

Bindings remain valid only within their defined scope and ownership lifetime.

Leaving the scope MUST perform required cleanup.

---

## 10. Loop constructs

### 10.1 General model

Tether MUST provide structured iteration facilities.

Candidate loop forms include:

- unconditional loop;
- conditional loop;
- iterator-based loop;
- pattern-based loop;
- explicitly counted loop, if supported.

Each loop MUST have defined initialization, condition, body, iteration, and exit semantics.

### 10.2 Infinite loop

Candidate syntax:

```rust
loop {
    process_work();
}
```

An unconditional loop MAY diverge indefinitely.

It MUST be recognized as diverging when no reachable normal exit exists.

### 10.3 While loop

Candidate syntax:

```rust
while condition {
    process_work();
}
```

The condition MUST be evaluated before every iteration.

The condition MUST have the required Boolean type.

If the condition is false, the loop exits without executing its body.

### 10.4 For loop

Candidate syntax:

```rust
for item in collection {
    process(item);
}
```

The compiler MUST define how the iteration source is converted into an iterator or equivalent iteration mechanism.

If iteration uses traits, the required trait contract MUST be specified by TTH-014 and the standard library.

### 10.5 Iterator semantics

Iteration MUST define:

- iterator initialization;
- next-element retrieval;
- loop termination;
- ownership of the iterator;
- ownership of produced elements;
- temporary destruction;
- early-exit behavior;
- iterator destruction.

### 10.6 Iterator failure

The language MUST distinguish normal iterator exhaustion from an iterator operation that returns an error.

Error behavior MUST follow TTH-009.

### 10.7 Loop values

Whether loops can produce values through `break` remains a design question.

If supported, the language MUST define how values from different break sites are type-checked.

### 10.8 Loop variables

Iteration bindings MUST have a defined scope.

The compiler MUST prevent references to iteration-local values from outliving their valid storage and lifetime.

### 10.9 Nested loops

Nested loops MUST have independent control-flow and scope identities.

A break or continue MUST affect only the explicitly identified target loop.

### 10.10 Counted loops

A dedicated counted-loop construct MAY be provided.

If supported, its iteration semantics MUST specify:

- initialization;
- termination condition;
- increment operation;
- overflow behavior;
- condition evaluation order;
- variable lifetime.

Its semantics MUST remain distinct from arbitrary user-written `while` loops.

---

## 11. Labels and control-flow exits

### 11.1 Break

A break operation exits a loop or another explicitly permitted control-flow construct.

Candidate syntax:

```rust
break;
```

The compiler MUST identify the exact target construct.

### 11.2 Continue

A continue operation begins the next iteration of the selected loop.

Candidate syntax:

```rust
continue;
```

Its interaction with loop-condition evaluation and iterator advancement MUST be explicitly defined.

### 11.3 Labels

Labels MAY be supported for nested control flow.

Candidate syntax:

```rust
'outer: loop {
    loop {
        if finished {
            break 'outer;
        }
    }
}
```

The compiler MUST validate label identity and target legality.

### 11.4 Labeled continue

A labeled continue MAY target an outer loop.

Its semantics MUST define which control-flow stages are executed before the next iteration.

### 11.5 Return

Return exits the current function or callable body.

Candidate syntax:

```rust
return value;
```

The returned value MUST satisfy the declared return type.

Before control leaves the function, all required cleanup MUST occur.

### 11.6 Early return

Early returns MAY appear in nested blocks and conditionals.

Every early return MUST preserve ownership, destruction, and definite-initialization guarantees.

### 11.7 Divergence

A diverging operation MUST be represented accurately in the control-flow model.

The compiler MUST distinguish ordinary return, explicit failure, infinite execution, and other forms of divergence.

### 11.8 Arbitrary jumps

Whether unrestricted `goto`-style jumps exist remains open.

If supported, they require formal restrictions preventing entry into invalid scopes, bypassed initialization, and skipped cleanup.

### 11.9 Control transfer across function boundaries

Ordinary control-flow operations MUST NOT implicitly cross function or task boundaries.

Nonlocal control transfer requires a separately specified mechanism.

---

## 12. Scope exits and cleanup

### 12.1 General requirement

Leaving a scope MUST perform all mandatory cleanup associated with that scope.

This includes normal and abnormal control-flow exits.

### 12.2 Scope-exit causes

Cleanup MUST be considered for:

- reaching the end of a block;
- returning from a function;
- breaking from a loop;
- continuing a loop;
- propagating an error;
- panicking and unwinding;
- task cancellation;
- explicitly terminating a scope through another defined construct.

The exact cleanup behavior of abort and other non-unwinding termination paths is governed by TTH-009.

### 12.3 Destruction order

TTH-007 establishes proposed destruction ordering.

Tether MUST preserve the finalized destruction semantics across all control-flow constructs.

The compiler MUST NOT skip or duplicate destruction when lowering:

- early returns;
- break statements;
- continue statements;
- match-arm exits;
- conditional branches;
- error propagation;
- nested blocks.

### 12.4 Partial initialization

If a value is partially initialized and execution exits its construction scope, every initialized component requiring destruction MUST be cleaned up.

Uninitialized components MUST NOT be destroyed as valid objects.

### 12.5 Partial moves

If a value has been partially moved, cleanup MUST apply only to components that remain owned by the current scope.

The compiler MUST track the exact initialization and ownership state.

### 12.6 Temporary lifetimes

Temporary values MUST have explicitly defined destruction points.

The compiler MUST NOT extend temporary lifetimes unpredictably based on optimization or code-generation strategy.

### 12.7 Destructors

Destructors MUST obey TTH-007 and TTH-009.

Their execution must remain valid in the context from which cleanup occurs.

### 12.8 Deferred cleanup

A `defer`-like construct MAY allow explicitly registered cleanup actions.

If supported, the language MUST define:

- registration time;
- execution order;
- capture semantics;
- ownership of captured values;
- behavior on nested exits;
- panic behavior;
- interaction with cancellation;
- effect declarations.

### 12.9 Cleanup verification

The compiler SHOULD model cleanup as part of control-flow analysis rather than treating it as an incidental backend implementation detail.

---

## 13. Definite initialization and path-sensitive analysis

### 13.1 General model

Tether MUST prove that every read of a local variable or field is preceded by valid initialization on every reachable execution path.

### 13.2 Branch merging

When multiple control-flow paths converge, the compiler MUST combine their initialization states.

A value is readable after the merge only when its initialization requirements are satisfied on every incoming path.

### 13.3 Conditional initialization

Example:

```rust
let value: u32;

if condition {
    value = 10;
} else {
    value = 20;
}

process(value);
```

The compiler MAY accept such a declaration when every reachable path initializes the value exactly as required.

### 13.4 Missing initialization

Example:

```rust
let value: u32;

if condition {
    value = 10;
}

process(value);
```

The compiler MUST reject the read if a reachable path does not initialize the value.

### 13.5 Multiple assignment

The compiler MUST enforce the language's mutability and initialization rules.

A non-mutable binding MUST NOT become assignable through a control-flow path.

### 13.6 Field-sensitive tracking

The compiler SHOULD support field-sensitive initialization analysis.

It should be possible to determine whether individual fields of an aggregate are initialized.

### 13.7 Loop analysis

Initialization analysis MUST account for:

- zero iterations;
- one iteration;
- multiple iterations;
- early exits;
- continues;
- break paths;
- loop invariants where applicable.

### 13.8 Match analysis

Every match arm MUST have an independently checked initialization state.

The compiler MUST merge states across all normally completing arms.

### 13.9 Move analysis

Control-flow merges MUST preserve move information.

A value moved on one incoming path MUST NOT automatically be treated as available after the merge.

### 13.10 Borrow analysis

Borrow validity MUST be checked across branches and loop iterations.

A control-flow merge MUST NOT create a reference whose lifetime or exclusivity is invalid on any path.

---

## 14. Reachability and unreachable code

### 14.1 Reachability model

The compiler MUST determine whether a statement or expression is reachable under the language's control-flow semantics.

### 14.2 Unreachable statements

The compiler SHOULD diagnose unreachable statements.

Examples include:

- statements following an unconditional return;
- statements following an unconditional break;
- statements following a diverging expression;
- match arms fully covered by previous arms.

### 14.3 Unreachable code diagnostics

The language MUST distinguish unreachable code from code that is difficult to prove reachable.

A warning MUST NOT silently be treated as proof of unreachability.

### 14.4 Unreachable operations

The compiler MAY eliminate genuinely unreachable operations.

Elimination MUST follow the formal semantics and MUST NOT remove operations that remain reachable through supported execution mechanisms.

### 14.5 Dead branches

A branch whose condition is statically known MAY be removed when its removal preserves all required semantics.

### 14.6 Dead-code analysis

Dead-code detection SHOULD account for:

- public interfaces;
- foreign entry points;
- callbacks;
- interrupt handlers;
- runtime registration;
- compiler-generated entry points;
- dynamically loaded components.

The absence of an ordinary source-level call does not prove that an externally reachable function is dead.

---

## 15. Control-flow graph model

### 15.1 General model

The compiler MUST construct an internal representation sufficient to reason about control flow and data flow.

A conventional control-flow graph may be represented as:

\[
CFG = (B, E, Entry, Exit)
\]

Where:

- \(B\) is the set of basic blocks;
- \(E\) is the set of directed control-flow edges;
- \(Entry\) identifies the graph entry;
- \(Exit\) identifies permitted normal exits.

The exact frontend representation remains an implementation decision.

### 15.2 Control-flow edges

Edges MUST represent all permitted transitions, including:

- sequential execution;
- conditional branches;
- loop back-edges;
- break exits;
- continue transitions;
- function returns;
- error propagation;
- panic and unwind transitions where applicable;
- task suspension and resumption where relevant.

### 15.3 Basic block validity

Each basic block MUST have well-defined entry and exit behavior.

The compiler MUST NOT emit control-flow structures that violate the LLVM IR verifier's requirements.

### 15.4 Dominance

The compiler SHOULD compute dominance information where needed for:

- initialization analysis;
- SSA construction;
- lifetime analysis;
- optimization;
- verification.

### 15.5 Post-dominance

Post-dominance MAY be used for cleanup validation, control-flow simplification, and structured exit reasoning.

### 15.6 Loop analysis

The compiler SHOULD identify loop headers, back-edges, exits, and nesting relationships.

### 15.7 Path-sensitive reasoning

The frontend MAY perform path-sensitive analysis for ownership, borrowing, initialization, and formal contracts.

Any approximation MUST remain conservative with respect to safety.

---

## 16. Error propagation and exceptional control flow

### 16.1 Recoverable errors

Recoverable error propagation MUST follow TTH-009.

The `?` operator, if retained, represents a defined early-return control-flow mechanism.

It MUST NOT be treated as a generic exception mechanism.

### 16.2 Propagation

Error propagation MUST:

1. Evaluate the operand exactly once.
2. Determine whether the result represents success or failure.
3. Extract the success value or execute the failure path.
4. Perform all required cleanup.
5. Return the error through the declared function result mechanism.

### 16.3 Error conversion

Any permitted error conversion MUST be explicit and must preserve the rules established by TTH-009.

### 16.4 Panic

Panic behavior MUST follow TTH-009.

Whether panic unwinds through the current scopes or terminates execution depends on the selected panic policy.

### 16.5 Cleanup during unwinding

If unwinding is enabled, cleanup behavior MUST be defined for every scope crossed.

The compiler MUST ensure that required destructors are executed according to the language rules.

### 16.6 Abort

Abort MUST follow the failure semantics of TTH-009.

The language MUST NOT promise ordinary scope cleanup when the selected termination model does not provide it.

---

## 17. Concurrency and asynchronous control flow

### 17.1 Task boundaries

Control flow involving task creation, suspension, resumption, and termination MUST follow TTH-008.

### 17.2 Suspension

A suspended computation MUST preserve the necessary state for correct resumption.

Values retained across suspension MUST obey ownership and lifetime rules.

### 17.3 Cleanup at suspension

Suspending execution MUST NOT be treated as leaving the lexical scope unless the language explicitly defines it to do so.

### 17.4 Cancellation

Cancellation MUST follow TTH-008 and TTH-009.

The compiler MUST account for cancellation paths during control-flow and cleanup analysis.

### 17.5 Asynchronous branches

Conditional execution and pattern matching MUST remain deterministic in their local evaluation semantics even when an enclosing task is asynchronous.

### 17.6 Interrupt contexts

Control-flow constructs used inside interrupt and NMI handlers MUST obey TTH-007 and TTH-008 execution-context restrictions.

A loop or branch that may block, allocate, or suspend MUST remain invalid in contexts that prohibit those effects.

---

## 18. Constant evaluation

### 18.1 Supported constructs

The compiler MUST define which control-flow constructs are permitted during constant evaluation.

Candidate constructs include:

- blocks;
- conditional expressions;
- match expressions;
- finite loops;
- constant pattern matching;
- permitted early returns.

### 18.2 Deterministic behavior

Compile-time control flow MUST be deterministic for a fixed set of inputs.

### 18.3 Termination

Constant evaluation MUST have a defined termination and resource-limit model.

Infinite loops MUST NOT cause the compiler to hang without a diagnostic or defined evaluation result.

### 18.4 Side effects

Runtime-only effects MUST NOT execute during constant evaluation.

The compiler MUST reject constant expressions that require unavailable runtime capabilities.

### 18.5 Semantic consistency

The semantics of a construct used in constant evaluation MUST agree with its runtime semantics wherever both are supported.

---

## 19. Formal verification integration

### 19.1 Control-flow properties

The formal verification system MUST be able to represent:

- branch conditions;
- path constraints;
- loop conditions;
- loop invariants;
- termination conditions;
- reachability;
- value-flow relationships;
- initialization states;
- cleanup obligations;
- function exits.

### 19.2 Branch contracts

Contracts MAY specify properties that must hold on particular branches.

The verification system MUST establish whether each branch preserves the relevant invariants.

### 19.3 Loop invariants

Loops SHOULD support explicit invariants.

Candidate syntax:

```rust
while condition {
    #[invariant(index <= length)]
    process_element();
}
```

The final annotation syntax and proof obligations remain open.

### 19.4 Loop termination

Termination proofs MAY establish that a loop completes under specified assumptions.

The compiler MUST distinguish:

- proven termination;
- bounded execution;
- possible divergence;
- unknown termination status.

### 19.5 Exhaustiveness proofs

Pattern exhaustiveness SHOULD be represented in a form that can be independently checked.

### 19.6 Path-sensitive ownership proofs

The verifier SHOULD be able to establish that every reachable path preserves:

- valid ownership;
- valid borrowing;
- proper initialization;
- exactly-once destruction;
- required cleanup;
- permitted effects.

### 19.7 Proof assumptions

Verification results MUST retain their assumptions.

The compiler MUST NOT treat a proof that depends on unverified environmental or foreign assumptions as an unconditional guarantee.

---

## 20. LLVM lowering requirements

### 20.1 Frontend responsibility

Tether owns:

- expression typing;
- pattern analysis;
- branch validity;
- exhaustiveness;
- reachability;
- ownership and borrowing analysis;
- definite initialization;
- scope cleanup;
- error propagation;
- control-flow contract checking.

### 20.2 LLVM responsibility

LLVM owns:

- target-aware control-flow optimization;
- branch simplification;
- instruction scheduling;
- register allocation;
- machine-level lowering;
- code generation.

### 20.3 Control-flow lowering

Tether MUST lower language-level control-flow constructs into valid LLVM IR.

### 20.4 Cleanup lowering

Cleanup requirements MUST be represented explicitly in the generated control flow.

The compiler MUST NOT rely on LLVM to infer destructors or ownership requirements from ordinary machine-level operations.

### 20.5 Branch metadata

Branch likelihood metadata MAY be emitted when justified by valid information.

Such metadata MUST NOT change language semantics.

### 20.6 Divergence

The frontend MUST accurately represent divergence.

LLVM attributes and terminators MUST only reflect verified properties.

### 20.7 Match lowering

Pattern matching MAY lower to:

- conditional branches;
- decision trees;
- switch instructions;
- jump tables;
- other valid backend representations.

The selected lowering MUST preserve pattern order, guards, evaluation order, and cleanup.

### 20.8 Optimization independence

Every supported optimization level MUST preserve the defined semantics of all accepted control-flow programs.

---

## 21. Diagnostics and tooling

The compiler SHOULD provide diagnostics for:

- missing return paths;
- invalid branch result types;
- refutable declaration patterns;
- non-exhaustive matches;
- unreachable match arms;
- impossible patterns;
- inconsistent pattern bindings;
- invalid move paths;
- uninitialized reads;
- invalid loop exits;
- unknown labels;
- invalid break or continue targets;
- unreachable statements;
- invalid control-flow transitions;
- cleanup violations;
- non-terminating constant evaluation;
- unsupported control-flow behavior in restricted execution contexts.

Developer tools SHOULD expose:

- control-flow graphs;
- dominance and post-dominance information;
- branch coverage;
- match coverage;
- initialization-state information;
- ownership-state transitions;
- generated cleanup paths;
- loop structure;
- unreachable-code explanations;
- formal proof obligations.

---

## 22. Formal invariants

| ID | Invariant | Requirement |
|---|---|---|
| `TTH-CF-INV-001` | Expression Typing | Every expression has a valid, explicitly determined type |
| `TTH-CF-INV-002` | Statement Semantics | Statements obey their defined execution and result rules |
| `TTH-CF-INV-003` | Block Scope | Block-local declarations cannot be accessed outside their permitted scope |
| `TTH-CF-INV-004` | Deterministic Evaluation | Expression evaluation follows the defined order |
| `TTH-CF-INV-005` | Conditional Exclusivity | Exactly the selected conditional branch executes |
| `TTH-CF-INV-006` | Boolean Conditions | Conditions satisfy the language's Boolean typing requirements |
| `TTH-CF-INV-007` | Branch Type Compatibility | Normally completing branches produce compatible result types |
| `TTH-CF-INV-008` | Match Single Evaluation | Each match scrutinee is evaluated exactly once |
| `TTH-CF-INV-009` | Pattern Validity | Every accepted pattern is valid for its matched type |
| `TTH-CF-INV-010` | Pattern Binding Consistency | Alternative patterns produce compatible bindings |
| `TTH-CF-INV-011` | Match Exhaustiveness | Required match constructs cover all permitted input values |
| `TTH-CF-INV-012` | Guard Correctness | Pattern guards execute only after their corresponding patterns match |
| `TTH-CF-INV-013` | Pattern Ordering | Pattern selection follows deterministic matching rules |
| `TTH-CF-INV-014` | Destructuring Safety | Destructuring preserves ownership and initialization guarantees |
| `TTH-CF-INV-015` | Irrefutable Declaration | Declaration patterns satisfy their required irrefutability conditions |
| `TTH-CF-INV-016` | Binding Lifetime | Pattern bindings cannot outlive their valid storage and lifetime |
| `TTH-CF-INV-017` | Loop Semantics | Loop execution follows defined initialization, condition, and iteration rules |
| `TTH-CF-INV-018` | Loop Exit Validity | Break and continue target valid control-flow constructs |
| `TTH-CF-INV-019` | Label Integrity | Labels uniquely identify valid control-flow targets |
| `TTH-CF-INV-020` | Return Correctness | Every return value satisfies the callable's declared result type |
| `TTH-CF-INV-021` | Divergence Correctness | Diverging expressions cannot be treated as ordinary completed values |
| `TTH-CF-INV-022` | Cleanup Completeness | Required cleanup occurs on every applicable scope-exit path |
| `TTH-CF-INV-023` | Destruction Uniqueness | Owned values are not destroyed more than permitted |
| `TTH-CF-INV-024` | Partial Initialization | Only initialized components are treated as valid objects |
| `TTH-CF-INV-025` | Partial Move Correctness | Partially moved values obey field-sensitive ownership rules |
| `TTH-CF-INV-026` | Definite Initialization | Every permitted read is preceded by valid initialization on every reachable path |
| `TTH-CF-INV-027` | Branch Merge Correctness | Merged data-flow states preserve all incoming-path requirements |
| `TTH-CF-INV-028` | Borrow Preservation | Control-flow transitions preserve borrowing and aliasing rules |
| `TTH-CF-INV-029` | Reachability Correctness | Reachability analysis does not incorrectly eliminate reachable behavior |
| `TTH-CF-INV-030` | Error Cleanup | Error propagation performs required cleanup |
| `TTH-CF-INV-031` | Panic Cleanup | Unwinding follows the selected panic and destruction policy |
| `TTH-CF-INV-032` | Cancellation Safety | Cancellation preserves the required task and resource invariants |
| `TTH-CF-INV-033` | Context Compatibility | Control-flow operations obey execution-context restrictions |
| `TTH-CF-INV-034` | Constant Evaluation Determinism | Compile-time control flow is deterministic |
| `TTH-CF-INV-035` | Constant Evaluation Termination | Compile-time execution respects termination and resource limits |
| `TTH-CF-INV-036` | Verification Soundness | Formal control-flow results preserve their declared assumptions |
| `TTH-CF-INV-037` | Backend Preservation | LLVM lowering preserves language-level control-flow semantics |
| `TTH-CF-INV-038` | Optimization Independence | Optimization cannot violate control-flow, ownership, or cleanup guarantees |

---

## 23. Required testing

The compiler and standard library MUST test:

| Test ID | Test area |
|---|---|
| `TTH-CF-001` | Basic expression typing |
| `TTH-CF-002` | Unit-valued expressions |
| `TTH-CF-003` | Never-type expressions |
| `TTH-CF-004` | Block result typing |
| `TTH-CF-005` | Nested block scopes |
| `TTH-CF-006` | Temporary lifetime |
| `TTH-CF-007` | Expression evaluation order |
| `TTH-CF-008` | Conditional branch selection |
| `TTH-CF-009` | Boolean condition validation |
| `TTH-CF-010` | If-else result compatibility |
| `TTH-CF-011` | Diverging conditional branches |
| `TTH-CF-012` | Else-if evaluation order |
| `TTH-CF-013` | Conditional ownership merging |
| `TTH-CF-014` | Conditional initialization |
| `TTH-CF-015` | Match scrutinee single evaluation |
| `TTH-CF-016` | Wildcard patterns |
| `TTH-CF-017` | Binding patterns |
| `TTH-CF-018` | Literal patterns |
| `TTH-CF-019` | Range patterns |
| `TTH-CF-020` | Tuple patterns |
| `TTH-CF-021` | Structure patterns |
| `TTH-CF-022` | Enumeration patterns |
| `TTH-CF-023` | Slice patterns |
| `TTH-CF-024` | Reference patterns |
| `TTH-CF-025` | Or-patterns |
| `TTH-CF-026` | Nested patterns |
| `TTH-CF-027` | Rest patterns |
| `TTH-CF-028` | Pattern binding consistency |
| `TTH-CF-029` | Pattern type mismatch |
| `TTH-CF-030` | Match exhaustiveness |
| `TTH-CF-031` | Non-exhaustive enumeration matching |
| `TTH-CF-032` | Boolean exhaustiveness |
| `TTH-CF-033` | Integer range exhaustiveness |
| `TTH-CF-034` | Unreachable match arms |
| `TTH-CF-035` | Pattern guards |
| `TTH-CF-036` | Guard failure continuation |
| `TTH-CF-037` | Guard effect propagation |
| `TTH-CF-038` | Match result typing |
| `TTH-CF-039` | Match ownership behavior |
| `TTH-CF-040` | Partial moves during matching |
| `TTH-CF-041` | Refutable declaration rejection |
| `TTH-CF-042` | Irrefutable declaration acceptance |
| `TTH-CF-043` | Pattern destructuring |
| `TTH-CF-044` | Ignored-field destruction |
| `TTH-CF-045` | Explicit move binding |
| `TTH-CF-046` | Shared-borrow binding |
| `TTH-CF-047` | Mutable-borrow binding |
| `TTH-CF-048` | Binding shadowing |
| `TTH-CF-049` | Conditional let |
| `TTH-CF-050` | While-let |
| `TTH-CF-051` | Let-else |
| `TTH-CF-052` | Let-else divergence validation |
| `TTH-CF-053` | Infinite loop recognition |
| `TTH-CF-054` | While-loop evaluation |
| `TTH-CF-055` | For-loop initialization |
| `TTH-CF-056` | Iterator exhaustion |
| `TTH-CF-057` | Iterator error propagation |
| `TTH-CF-058` | Iterator ownership |
| `TTH-CF-059` | Iterator destruction |
| `TTH-CF-060` | Zero-iteration loop |
| `TTH-CF-061` | Break behavior |
| `TTH-CF-062` | Continue behavior |
| `TTH-CF-063` | Nested-loop exits |
| `TTH-CF-064` | Labeled break |
| `TTH-CF-065` | Labeled continue |
| `TTH-CF-066` | Invalid label targets |
| `TTH-CF-067` | Return type validation |
| `TTH-CF-068` | Early return |
| `TTH-CF-069` | Cleanup on return |
| `TTH-CF-070` | Cleanup on break |
| `TTH-CF-071` | Cleanup on continue |
| `TTH-CF-072` | Cleanup on error propagation |
| `TTH-CF-073` | Cleanup during unwinding |
| `TTH-CF-074` | Cleanup under abort policy |
| `TTH-CF-075` | Partial initialization cleanup |
| `TTH-CF-076` | Partial move cleanup |
| `TTH-CF-077` | Temporary destruction order |
| `TTH-CF-078` | Deferred cleanup, if supported |
| `TTH-CF-079` | Definite initialization across branches |
| `TTH-CF-080` | Uninitialized read rejection |
| `TTH-CF-081` | Field-sensitive initialization |
| `TTH-CF-082` | Initialization across loops |
| `TTH-CF-083` | Initialization across match arms |
| `TTH-CF-084` | Move state across branch merges |
| `TTH-CF-085` | Borrow state across branch merges |
| `TTH-CF-086` | Unreachable statements |
| `TTH-CF-087` | Dead branch elimination |
| `TTH-CF-088` | Externally reachable function preservation |
| `TTH-CF-089` | CFG construction |
| `TTH-CF-090` | Dominance analysis |
| `TTH-CF-091` | Post-dominance analysis |
| `TTH-CF-092` | Loop back-edge analysis |
| `TTH-CF-093` | Error control-flow lowering |
| `TTH-CF-094` | Panic control-flow lowering |
| `TTH-CF-095` | Cancellation cleanup |
| `TTH-CF-096` | Interrupt-context restrictions |
| `TTH-CF-097` | Constant conditional execution |
| `TTH-CF-098` | Constant match evaluation |
| `TTH-CF-099` | Constant loop resource limits |
| `TTH-CF-100` | LLVM control-flow verification |
| `TTH-CF-101` | LLVM cleanup lowering |
| `TTH-CF-102` | Optimization-level equivalence |
| `TTH-CF-103` | Formal exhaustiveness validation |
| `TTH-CF-104` | Formal initialization validation |
| `TTH-CF-105` | Formal cleanup-path validation |

Testing SHOULD include generated control-flow graphs with large numbers of branches, nested loops, partial moves, and cleanup obligations.

Property-based testing SHOULD compare compiler data-flow analysis with an independent reference model for bounded programs.

---

## 24. Open design questions

These questions remain unresolved.

### Expression and block semantics

| ID | Question | Why it matters |
|---|---|---|
| `TTH-016-OQ-001` | Should blocks always be expressions, or should expressions and statements have a stricter separation? | Determines the fundamental execution and typing model |
| `TTH-016-OQ-002` | Should the unit type be the result of every block that lacks a final value expression? | Establishes consistent block typing |
| `TTH-016-OQ-003` | Should the never type be a built-in type or a compiler-level divergence property? | Affects typing, coercion, and control-flow analysis |
| `TTH-016-OQ-004` | Should nested blocks create strictly lexical scopes, or should additional scope forms exist? | Affects name visibility and lifetime rules |
| `TTH-016-OQ-005` | Should the compiler expose place expressions and value expressions as formal language categories? | Affects borrowing, mutation, and temporary handling |
| `TTH-016-OQ-006` | Should every expression have a single statically determined result category, or should certain expressions support context-dependent value categories? | Affects type checking and lowering |

### Conditional execution and patterns

| ID | Question | Why it matters |
|---|---|---|
| `TTH-016-OQ-007` | Should `if` and `match` always be expressions, or should expression and statement forms be distinct? | Determines syntax and result semantics |
| `TTH-016-OQ-008` | Should pattern matching be exhaustive by default with no partial-match escape mechanism? | Determines safety and completeness requirements |
| `TTH-016-OQ-009` | What exact pattern categories should be supported in the initial language? | Defines the complexity and expressiveness of pattern matching |
| `TTH-016-OQ-010` | Should range patterns support only integer-like domains or other ordered types? | Affects exhaustiveness and comparison requirements |
| `TTH-016-OQ-011` | Should floating-point values support literal and range patterns? | Requires explicit exceptional-value semantics |
| `TTH-016-OQ-012` | Should matching use source-order priority exclusively, or should any pattern reordering be permitted when proven equivalent? | Determines predictability and optimization constraints |
| `TTH-016-OQ-013` | Should pattern guards be allowed to perform arbitrary declared effects? | Affects side effects and exhaustiveness |
| `TTH-016-OQ-014` | Should guarded patterns be allowed to participate in exhaustiveness proofs under formally verified guard conditions? | Connects pattern matching with formal verification |
| `TTH-016-OQ-015` | Should non-exhaustive external enumerations be supported? | Affects ABI and dependency compatibility |
| `TTH-016-OQ-016` | Should pattern binding default to moving, borrowing, or require explicit binding annotations? | Determines ownership clarity |
| `TTH-016-OQ-017` | Should match ergonomics automatically insert borrows or dereferences? | Affects implicit ownership behavior |
| `TTH-016-OQ-018` | Should `let` accept any irrefutable pattern, or only explicitly supported destructuring forms? | Defines declaration flexibility |
| `TTH-016-OQ-019` | Should or-patterns allow different binding modes when the resulting types are otherwise compatible? | Affects binding consistency |
| `TTH-016-OQ-020` | Should pattern matching support custom user-defined pattern behavior, or remain restricted to compiler-known structural patterns? | Determines extensibility and verification complexity |

### Loops and control-flow exits

| ID | Question | Why it matters |
|---|---|---|
| `TTH-016-OQ-021` | Should `loop`, `while`, and `for` be the complete loop family, or should a dedicated counted-loop construct exist? | Determines loop syntax |
| `TTH-016-OQ-022` | Should `for` iteration require a standard iterator trait or permit compiler-defined iteration protocols? | Determines abstraction and lowering |
| `TTH-016-OQ-023` | Should loops produce values through `break` expressions? | Affects loop result typing |
| `TTH-016-OQ-024` | Should `break` and `continue` be usable only inside loops, or also inside other labeled blocks? | Determines structured control-flow capabilities |
| `TTH-016-OQ-025` | Should labeled control-flow targets support nested blocks in addition to loops? | Affects exit semantics |
| `TTH-016-OQ-026` | Should `goto` or any equivalent unrestricted jump construct exist? | Affects analysis complexity and safety |
| `TTH-016-OQ-027` | Should loop conditions permit explicit declaration patterns such as `while let`? | Determines pattern-driven iteration |
| `TTH-016-OQ-028` | Should iterator advancement happen before or after the loop body under all supported iteration protocols? | Defines observable iteration order |
| `TTH-016-OQ-029` | Should iterator errors use ordinary `Result` propagation or a dedicated iteration-failure protocol? | Connects iteration with error semantics |
| `TTH-016-OQ-030` | Should the compiler support compile-time bounded-loop annotations? | Enables static resource and real-time analysis |

### Scope, ownership, and cleanup

| ID | Question | Why it matters |
|---|---|---|
| `TTH-016-OQ-031` | Should cleanup occur strictly in reverse declaration order for all ordinary block locals? | Establishes deterministic destruction |
| `TTH-016-OQ-032` | Should deferred cleanup through a `defer` construct be supported? | Adds controlled scope-exit behavior |
| `TTH-016-OQ-033` | If `defer` exists, should cleanup actions execute in reverse registration order or another defined order? | Determines resource-release ordering |
| `TTH-016-OQ-034` | Should deferred cleanup capture values by move, reference, or explicit capture mode? | Affects lifetime and ownership |
| `TTH-016-OQ-035` | Should a single aggregate support arbitrary field-sensitive initialization and destruction? | Affects partial initialization complexity |
| `TTH-016-OQ-036` | Should the compiler permit partial moves from aggregates with custom destructors? | Affects destruction and ownership safety |
| `TTH-016-OQ-037` | Should temporary lifetime extension exist for selected expression contexts? | Affects reference validity and destruction timing |
| `TTH-016-OQ-038` | Should shadowing be supported in nested blocks and pattern bindings? | Affects name resolution and diagnostics |
| `TTH-016-OQ-039` | Should the compiler expose path-sensitive ownership state to formal verification tools? | Connects borrowing analysis with proof infrastructure |

### Analysis and verification

| ID | Question | Why it matters |
|---|---|---|
| `TTH-016-OQ-040` | Should definite initialization be enforced entirely by static analysis, or should selected initialization checks support runtime instrumentation? | Determines the safety enforcement architecture |
| `TTH-016-OQ-041` | Should unreachable code be a warning, hard error, or configurable diagnostic? | Affects development and verification policy |
| `TTH-016-OQ-042` | Should unreachable match arms always be rejected? | Prevents dead or misleading pattern declarations |
| `TTH-016-OQ-043` | How sophisticated should the compiler's range and pattern coverage analysis be? | Affects exhaustiveness completeness |
| `TTH-016-OQ-044` | Should loop invariants be expressible directly in source syntax? | Connects loops to formal verification |
| `TTH-016-OQ-045` | Should loop termination proofs be mandatory under specific execution profiles? | Affects total correctness and real-time guarantees |
| `TTH-016-OQ-046` | Should the compiler generate proof obligations for every control-flow merge? | Determines formal verification granularity |
| `TTH-016-OQ-047` | Should control-flow graph metadata be part of the stable compiler interface or remain internal? | Affects tools and verification integrations |
| `TTH-016-OQ-048` | Which control-flow analyses must be mandatory in the language frontend? | Determines compiler complexity and minimum safety guarantees |
| `TTH-016-OQ-049` | Should bounded model checking be integrated directly with control-flow analysis? | Connects runtime path exploration with TTH-006 |
| `TTH-016-OQ-050` | Should the compiler expose quantitative branch, loop, and path-complexity reports? | Enables analysis of worst-case execution and verification cost |

---

## 25. Completion criteria

TTH-016 is ready for implementation planning when:

1. Expression and statement semantics are finalized.
2. Block result and never-type behavior are specified.
3. Evaluation order is complete.
4. Conditional expressions have defined typing and execution behavior.
5. Pattern categories and binding semantics are established.
6. Match exhaustiveness and unreachable-pattern behavior are specified.
7. Destructuring and refutable-pattern rules are complete.
8. Loop constructs and iteration protocols are defined.
9. Break, continue, return, and label semantics are complete.
10. Cleanup behavior is defined for every supported control-flow exit.
11. Definite initialization and path-sensitive ownership analysis are specified.
12. Reachability and control-flow graph requirements are established.
13. Error propagation, panic, and cancellation integrate correctly.
14. Constant-evaluation rules are complete.
15. Formal verification obligations are defined.
16. LLVM lowering preserves all source-level semantics.
17. The formal invariants have corresponding compiler and runtime tests.

