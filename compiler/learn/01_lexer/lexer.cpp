// lexer.cpp -- lesson 1. YOUR CODE GOES HERE.
//
// Walk through src one character at a time with an index i.
// At each position, look at src[i] and decide what starts here:
//
//   whitespace (' ', '\t', '\r', '\n')  -> skip it. On '\n', line++.
//   "--"                                 -> comment: skip to the end of the line.
//   a letter                             -> Name: keep taking letters, digits and '_'.
//                                           Store it lowercased (VHDL ignores case).
//   '  then 0 or 1  then '               -> Char, text "0" or "1".
//   "<="                                 -> Assign  (look at src[i+1] too!)
//   ; : ( ) ,                            -> Semi Colon LParen RParen Comma
//   anything else                        -> Error token with that one character,
//                                           then keep going.
// At the very end, push one End token.
//
// Handy C++:
//   src.size()            number of characters
//   src[i]                character at i (a char)
//   std::isalpha(c), std::isdigit(c), std::isspace(c)   from <cctype>
//                         (pass (unsigned char)c to be safe)
//   (char)std::tolower(c) lowercase one char
//   std::string s; s += c;            append a char
//   out.push_back({Tok::Name, s, line});   add a token
//   Before reading src[i+1], check i + 1 < src.size().
#include "token.h"
#include <cctype>

std::vector<Token> lex(const std::string& src)
{
    std::vector<Token> out;
    size_t i = 0;
    int line = 1;

    while (i < src.size()) {
        char c = src[i];

        // TODO: your cases here. Every path must move i forward,
        //       or the loop never ends.

        (void)c;  // remove this line once you use c
        i++;      // placeholder so the stub terminates: replace with your logic
    }

    out.push_back({Tok::End, "", line});
    return out;
}
