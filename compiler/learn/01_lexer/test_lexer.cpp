// test_lexer.cpp -- lesson 1 tests. (Given: don't change.)
// Build:  g++ -std=c++17 -Wall test_lexer.cpp lexer.cpp -o test_lexer
// Run:    ./test_lexer            (Windows: test_lexer.exe)
#include "token.h"
#include <cstdio>
#include <fstream>
#include <sstream>

const char* tokName(Tok k)
{
    switch (k) {
    case Tok::Name:   return "Name";
    case Tok::Char:   return "Char";
    case Tok::Assign: return "Assign";
    case Tok::Semi:   return "Semi";
    case Tok::Colon:  return "Colon";
    case Tok::LParen: return "LParen";
    case Tok::RParen: return "RParen";
    case Tok::Comma:  return "Comma";
    case Tok::End:    return "End";
    case Tok::Error:  return "Error";
    }
    return "?";
}

// One token as text: Name(sum)  Assign  Char(1)  Error(#)
static std::string show(const Token& t)
{
    std::string s = tokName(t.kind);
    if (t.kind == Tok::Name || t.kind == Tok::Char || t.kind == Tok::Error)
        s += "(" + t.text + ")";
    return s;
}

static std::string showAll(const std::vector<Token>& ts)
{
    std::string s;
    for (const Token& t : ts) { if (!s.empty()) s += " "; s += show(t); }
    return s;
}

static int failures = 0;

static void check(const char* name, const std::string& src, const std::string& want)
{
    std::string got = showAll(lex(src));
    if (got == want) {
        std::printf("PASS  %s\n", name);
    } else {
        failures++;
        std::printf("FAIL  %s\n  want: %s\n  got:  %s\n", name, want.c_str(), got.c_str());
    }
}

static void checkLine(const char* name, const std::string& src, int index, int wantLine)
{
    std::vector<Token> ts = lex(src);
    int got = (index < (int)ts.size()) ? ts[index].line : -1;
    if (got == wantLine) std::printf("PASS  %s\n", name);
    else { failures++; std::printf("FAIL  %s\n  want line %d, got %d\n", name, wantLine, got); }
}

int main()
{
    // 1. small pieces, one idea each
    check("empty input",      "",              "End");
    check("one name",         "sum",           "Name(sum) End");
    check("spaces/newlines",  "  a \n\t b ",   "Name(a) Name(b) End");
    check("lowercase",        "Cout XOR B",    "Name(cout) Name(xor) Name(b) End");
    check("digits, _",        "q_1 en2",       "Name(q_1) Name(en2) End");
    check("assign",           "y<=a;",         "Name(y) Assign Name(a) Semi End");
    check("punctuation",      "( a , b ) :",   "LParen Name(a) Comma Name(b) RParen Colon End");
    check("char literals",    "x <= '1'; y <= '0';",
          "Name(x) Assign Char(1) Semi Name(y) Assign Char(0) Semi End");
    check("comment",          "a -- ignore me ; <=\nb", "Name(a) Name(b) End");
    check("comment at end",   "a -- no newline after", "Name(a) End");
    check("unknown char",     "a # b",         "Name(a) Error(#) Name(b) End");
    check("lone <",           "a < b",         "Name(a) Error(<) Name(b) End");
    checkLine("line numbers", "a\n\n-- c\nb", 1, 4);   // token 1 (b) is on line 4

    // 2. the real file
    std::ifstream f("full_adder.vhd");
    if (!f) { std::printf("FAIL  could not open full_adder.vhd (run from this folder)\n"); return 1; }
    std::stringstream ss; ss << f.rdbuf();
    check("full_adder.vhd", ss.str(),
        "Name(entity) Name(full_adder) Name(is) "
        "Name(port) LParen Name(a) Comma Name(b) Comma Name(cin) Colon Name(in) Name(std_logic) Semi "
        "Name(sum) Comma Name(cout) Colon Name(out) Name(std_logic) RParen Semi "
        "Name(end) Name(full_adder) Semi "
        "Name(architecture) Name(rtl) Name(of) Name(full_adder) Name(is) "
        "Name(signal) Name(x) Colon Name(std_logic) Semi "
        "Name(begin) "
        "Name(x) Assign Name(a) Name(xor) Name(b) Semi "
        "Name(sum) Assign Name(x) Name(xor) Name(cin) Semi "
        "Name(cout) Assign LParen Name(a) Name(and) Name(b) RParen Name(or) "
        "LParen Name(cin) Name(and) Name(x) RParen Semi "
        "Name(end) Name(rtl) Semi End");

    std::printf("\n%s (%d failed)\n", failures ? "NOT YET" : "ALL PASS", failures);
    return failures ? 1 : 0;
}
