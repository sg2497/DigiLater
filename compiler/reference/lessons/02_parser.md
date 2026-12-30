# Lesson 2: the parser

## What a parser does
The lexer gave us a flat list of tokens. The parser finds the **structure** in it, and builds objects the rest of the compiler can use:

```
cout <= (a and b) or (cin and x);
```
tokens: `NAME(cout) ASSIGN LPAREN NAME(a) NAME(and) NAME(b) RPAREN NAME(or) LPAREN ...`

becomes an `Assign` with target `cout` and this **expression tree**:
```
            or
          /    \
       and      and
      /   \    /   \
     a     b  cin   x
```
`Expr.toString()` prints it operator-first: `(or (and a b) (and cin x))`. That's the format the tests use.

Why a tree? Later stages walk it. Lesson 3 turns every BINARY node into one gate, and every VAR into a wire. The tree already says what feeds what.

## How: recursive descent
Write the grammar down (it's at the top of `src/Parser.java`), then write **one method per rule**. Each method reads exactly the tokens its rule describes and returns what it built.

You always know where you are with one index, `pos`, and a few helpers (all given):

| Helper | Does |
|---|---|
| `peek()` | look at the next token, don't move |
| `next()` | take the next token, move on |
| `at(kind)` / `atWord("is")` | is the next token this? (true/false) |
| `expect(kind)` / `expectWord("is")` | it **must** be this: take it, or throw a ParseError |
| `expectIdent()` | take a plain name (not `and`, `not`, ...), return its text |
| `throw error("...")` | report a problem at the current line |

Grammar pieces map to code like this:

| Grammar | Code |
|---|---|
| `"is"` | `expectWord("is");` |
| `NAME` | `String n = expectIdent();` |
| `[ NAME ]` (optional) | `if (at(Token.Kind.NAME)) next();` |
| `{ "," NAME }` (repeat) | `while (at(Token.Kind.COMMA)) { next(); ... expectIdent() ... }` |
| `a \| b` (choice) | `if (atWord(...)) {...} else if (at(...)) {...} else throw error(...)` |
| another rule | call its method |

## Expressions: where the recursion is
```
expr   = factor { OP factor }
factor = "not" factor | "(" expr ")" | CHAR | NAME
```
- `parseExpr` reads one factor, then loops: while the next token is an OP, take it, read another factor, and make a BINARY node out of "what I have so far" and the new factor. That loop is why `a xor b xor c` becomes `(xor (xor a b) c)`: the left side grows.
- `parseFactor` looks at `peek()` and picks one of the 4 cases. `"(" expr ")"` calls **back up** into `parseExpr`. That's the recursion. A parenthesis can hold a whole expression, which can hold more parentheses, and so on. The Java call stack keeps track of how deep you are.
- `not` is in `factor`, so it grabs only the next factor: `not a and b` is `(and (not a) b)`.

**A VHDL rule:** `and`, `or`, `xor`... all have the *same* precedence, and you can't mix them without parentheses. `a and b or c` is an error in real VHDL. That's why the tests expect a ParseError there. It makes your job easier: remember the first OP in the chain, and throw if a different one shows up.

Trace for `(a and b) or c`:
```
parseExpr
  parseFactor        sees '('  → take it
    parseExpr
      parseFactor    → a
      sees 'and'     → take it, parseFactor → b      left = (and a b)
      sees ')'       → not an OP, return (and a b)
    expect ')'
    return (and a b)
  sees 'or'          → take it, parseFactor → c     left = (or (and a b) c)
  sees END           → return
```

## Your task
In `src/Parser.java`, write the 4 TODO methods. Do them in order, because the tests are in the same order:
1. `parseFactor` and `parseExpr` (part 1, 17 tests)
2. `parseEntity` (part 2)
3. `parseArchitecture` (part 3, then the real file)

`Token`, `Expr`, `Design`, `ParseError` and the helpers are given. Don't change them or `test/TestParser.java`. Your lexer from lesson 1 does the tokenizing.

## Done when
```
javac -d out src/*.java test/*.java
java -cp out TestParser
...
ALL PASS (0 failed)
```
At the start, everything fails (26). Write `parseFactor` first, with just the NAME case. "one name" should pass.

## Think about
1. Why does `parseFactor` call `parseExpr` for `( ... )`, but call `parseFactor` (not `parseExpr`) after `not`? What would `not a and b` become if it called `parseExpr`?
2. Why can the parser decide what to do by looking at just **one** token (`peek()`)? Is there any place in our grammar where one token isn't enough?
3. A ParseError stops the whole parse at the first problem, but the lexer kept going after an ERROR token. Why is it OK for these two to behave differently?
