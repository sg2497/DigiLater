# Lesson 1: the lexer (Java)

## What a lexer does
A compiler never works on raw characters. The first step chops the text into **tokens**, the "words" of the language, and throws away what doesn't matter (spaces, comments):

```
cout <= (a and b) or (cin and x);   -- carry
```
becomes
```
NAME(cout) ASSIGN LPAREN NAME(a) NAME(and) NAME(b) RPAREN NAME(or)
LPAREN NAME(cin) NAME(and) NAME(x) RPAREN SEMI
```
After this, the parser (lesson 2) only ever sees that list. It never worries about spaces, comments or upper/lower case again.

## How: one loop, one index
Keep an index `i` into the string. At each position, look at `src.charAt(i)` and decide **what kind of token starts here**. Then consume all of its characters (move `i` past them) and push the token. Repeat until the end.

```
"y <= '1';"
 ^            letter      -> read "y"            -> NAME(y)
  ^           space       -> skip
   ^^         '<' and '=' -> ASSIGN (2 chars)
      ^^^     ' 1 '       -> CHAR(1) (3 chars)
         ^    ';'         -> SEMI
```
Some tokens need **lookahead**: `<` alone means nothing to us, but `<` followed by `=` is Assign. `-` followed by `-` starts a comment. Always check `i + 1 < src.length()` before reading `src.charAt(i + 1)`.

Design choices (the tests expect these):
- **Keywords are just Names.** `entity`, `xor` and `std_logic` come out as `NAME`. The parser decides what's a keyword. This keeps the lexer tiny.
- **Lowercase every Name.** VHDL ignores case, so `XOR` == `xor`.
- **Never stop on bad input.** Emit an `ERROR` token and keep going. The parser will report it with the line number. That's why each token stores `line`.
- **Always end with `END`.** The parser can then look at "the next token" without checking for running off the end.

## Your task
Fill in `lex()` in `src/Lexer.java`. The comments there list every case and the Java you need. Don't change `src/Token.java` or `test/TestLexer.java`.

## Done when
```
javac -d out src/*.java test/*.java && java -cp out TestLexer
...
ALL PASS (0 failed)
```
Go one test at a time. The first ones need only a single case (names, whitespace). A FAIL line shows `want:` vs `got:`, so you can see exactly which token is wrong.

## Think about (answer in your commit message or to me)
1. Why does the Name case need its own inner loop, while `;` doesn't?
2. What would break if you checked for a letter before checking for `--`? (Hint: is `-` a letter?)
3. Why check `i + 1 < src.length()` before `src.charAt(i + 1)`? (What does Java do if you don't?)
