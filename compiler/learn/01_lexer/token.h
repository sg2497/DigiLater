// token.h -- lesson 1: the lexer's output.  (Given: don't change.)
#pragma once
#include <string>
#include <vector>

// Every kind of token our VHDL subset has.
enum class Tok {
    Name,    // identifier or keyword, stored lowercase: entity, a, xor, std_logic
    Char,    // character literal '0' or '1'       text = "0" or "1"
    Assign,  // <=
    Semi,    // ;
    Colon,   // :
    LParen,  // (
    RParen,  // )
    Comma,   // ,
    End,     // end of input (always the last token)
    Error    // a character the lexer doesn't know; text = that character
};

struct Token {
    Tok         kind;
    std::string text;   // the characters it came from (lowercased for Name)
    int         line;   // line number, starting at 1 (for error messages)
};

// YOU WRITE THIS (lexer.cpp): turn the whole source text into tokens.
std::vector<Token> lex(const std::string& src);

// Given (test_lexer.cpp): name of a kind, for printing.
const char* tokName(Tok k);
