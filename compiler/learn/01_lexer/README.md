# Lesson 1: the lexer

## What a lexer does
A compiler never works on raw characters. The first step chops the text into **tokens**, the "words" of the language, and throws away what doesn't matter (spaces, comments):

```
cout <= (a and b) or (cin and x);   -- carry
```
becomes
```
Name(cout) Assign LParen Name(a) Name(and) Name(b) RParen Name(or)
LParen Name(cin) Name(and) Name(x) RParen Semi
```
After this, the parser (lesson 2) only ever sees that list. It never worries about spaces, comments or upper/lower case again.

## How: one loop, one index
Keep an index `i` into the string. At each position, look at `src[i]` and decide **what kind of token starts here**. Then consume all of its characters (move `i` past them) and push the token. Repeat until the end.

```
"y <= '1';"
 ^            letter      -> read "y"            -> Name(y)
  ^           space       -> skip
   ^^         '<' and '=' -> Assign (2 chars)
      ^^^     ' 1 '       -> Char(1) (3 chars)
         ^    ';'         -> Semi
```
Some tokens need **lookahead**: `<` alone means nothing to us, but `<` followed by `=` is Assign. `-` followed by `-` starts a comment. Always check `i + 1 < src.size()` before reading `src[i + 1]`.

Design choices (the tests expect these):
- **Keywords are just Names.** `entity`, `xor` and `std_logic` come out as `Name`. The parser decides what's a keyword. This keeps the lexer tiny.
- **Lowercase every Name.** VHDL ignores case, so `XOR` == `xor`.
- **Never stop on bad input.** Emit an `Error` token and keep going. The parser will report it with the line number. That's why each token stores `line`.
- **Always end with `End`.** The parser can then look at "the next token" without checking for running off the end.

## Your task
Fill in `lex()` in `lexer.cpp`. The comments there list every case and the C++ you need. Don't change `token.h` or `test_lexer.cpp`.

## Done when
```
g++ -std=c++17 -Wall test_lexer.cpp lexer.cpp -o test_lexer && ./test_lexer
...
ALL PASS (0 failed)
```
Go one test at a time. The first ones need only a single case (names, whitespace). A FAIL line shows `want:` vs `got:`, so you can see exactly which token is wrong.

## Think about (answer in your commit message or to me)
1. Why does the Name case need its own inner loop, while `;` doesn't?
2. What would break if you checked for a letter before checking for `--`? (Hint: is `-` a letter?)
3. Why `if (i + 1 < src.size())` and not just `src[i+1]`?
