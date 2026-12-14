// vhdl2circ.cpp
// Compiles a small VHDL subset into circuit tables (circuits.c) for the
// KL05 FPGA logic emulator.
//
//   vhdl2circ [-o circuits.c] design1.vhd [design2.vhd ...]
//
// For every design.vhd, design.pins (same folder, same base name) is read
// if it exists and gives the GPIO pin for each port bit.
//
// Supported VHDL (phase 1, combinational):
//   library/use clauses (ignored)
//   entity NAME is port ( names : in|out TYPE ; ... ); end ...;
//   TYPE = std_logic | std_ulogic | bit
//        | std_logic_vector (H downto L) | std_logic_vector (L to H)
//   architecture A of NAME is
//       signal names : TYPE [:= ...];
//   begin
//       target <= expr;
//       target <= expr when cond else expr when cond else expr;
//   end ...;
//   target = name | name(i) | name(h downto l) | name(l to h)
//   expr   : and or xor nand nor not, ( ), & (concatenation),
//            '0' '1' "0101", name, name(i), slices
//   cond   : expr = expr | expr /= expr | 1-bit expr, combined with
//            and/or/not and parentheses
//
// Pipeline: parse -> 2-input gate netlist (constant folding, sharing)
//           -> levelize (ASAP) -> add pass-through buffers
//           -> pack lanes (<= 32 per layer) -> route groups / masks
//           -> self-check (netlist vs. layered evaluation) -> C output
//
// Build:  g++ -std=c++17 -O2 -o vhdl2circ vhdl2circ.cpp
//         (MSVC: cl /EHsc /std:c++17 /O2 vhdl2circ.cpp)

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace std;

//======================================================================
// Errors
//======================================================================
struct CompileError : runtime_error {
    explicit CompileError(const string &m) : runtime_error(m) {}
};

static string g_file;  // current file, for messages

[[noreturn]] static void fail(int line, const string &msg) {
    ostringstream os;
    os << g_file;
    if (line > 0) os << ":" << line;
    os << ": error: " << msg;
    throw CompileError(os.str());
}

static string lower(string s) {
    for (auto &c : s) c = (char)tolower((unsigned char)c);
    return s;
}

//======================================================================
// Lexer
//======================================================================
enum class Tok { Ident, Char, String, Number, Sym, End };

struct Token {
    Tok kind;
    string text;  // identifiers lower-cased; symbols as written
    int line;
};

static vector<Token> lex(const string &src) {
    vector<Token> out;
    size_t i = 0;
    int line = 1;
    auto peek = [&](size_t k) { return i + k < src.size() ? src[i + k] : '\0'; };
    while (i < src.size()) {
        char c = src[i];
        if (c == '\n') { line++; i++; continue; }
        if (isspace((unsigned char)c)) { i++; continue; }
        if (c == '-' && peek(1) == '-') {  // comment
            while (i < src.size() && src[i] != '\n') i++;
            continue;
        }
        if (isalpha((unsigned char)c)) {
            size_t j = i;
            while (j < src.size() && (isalnum((unsigned char)src[j]) || src[j] == '_')) j++;
            out.push_back({Tok::Ident, lower(src.substr(i, j - i)), line});
            i = j;
            continue;
        }
        if (isdigit((unsigned char)c)) {
            size_t j = i;
            while (j < src.size() && isdigit((unsigned char)src[j])) j++;
            out.push_back({Tok::Number, src.substr(i, j - i), line});
            i = j;
            continue;
        }
        // character literal 'x' (but not attribute tick)
        if (c == '\'' && peek(2) == '\'') {
            out.push_back({Tok::Char, string(1, peek(1)), line});
            i += 3;
            continue;
        }
        if (c == '"') {
            size_t j = i + 1;
            while (j < src.size() && src[j] != '"') j++;
            if (j >= src.size()) fail(line, "unterminated string literal");
            out.push_back({Tok::String, src.substr(i + 1, j - i - 1), line});
            i = j + 1;
            continue;
        }
        string two = src.substr(i, 2);
        if (two == "<=" || two == "/=" || two == "=>" || two == ":=" ) {
            out.push_back({Tok::Sym, two, line});
            i += 2;
            continue;
        }
        if (string("();:,=&.").find(c) != string::npos) {
            out.push_back({Tok::Sym, string(1, c), line});
            i++;
            continue;
        }
        fail(line, string("unexpected character '") + c + "'");
    }
    out.push_back({Tok::End, "", line});
    return out;
}

//======================================================================
// AST
//======================================================================
struct Expr;
using ExprP = shared_ptr<Expr>;

enum class EK { Name, Index, Slice, CharLit, StrLit, Unary, Binary, Concat, Cmp };

struct Expr {
    EK kind;
    int line = 0;
    string name;        // Name/Index/Slice; op for Unary/Binary/Cmp
    int i1 = 0, i2 = 0; // Index: i1; Slice: i1 (left), i2 (right)
    bool downto = true; // Slice direction
    string lit;         // literal bits, left to right
    ExprP a, b;
};

struct Range {
    bool vec = false;
    int left = 0, right = 0;  // as written
    bool downto = true;
    int width() const { return vec ? abs(left - right) + 1 : 1; }
    // position (0 = leftmost) of index idx, or -1
    int pos(int idx) const {
        if (!vec) return idx == 0 ? 0 : -1;
        int p = downto ? left - idx : idx - left;
        return (p >= 0 && p < width()) ? p : -1;
    }
    int indexAt(int p) const { return !vec ? 0 : (downto ? left - p : left + p); }
};

struct Target {
    string name;
    int line = 0;
    enum { Whole, Index, Slice } kind = Whole;
    int i1 = 0, i2 = 0;
    bool downto = true;
};

struct Assign {
    Target target;
    vector<pair<ExprP, ExprP>> conds;  // (value, condition) for when/else
    ExprP elseValue;                   // final value (or plain RHS)
    int line = 0;
};

struct Port {
    string name;
    bool isIn;
    Range range;
    int line;
};

struct Design {
    string entity;
    vector<Port> ports;
    map<string, Range> signals;  // internal signals
    vector<Assign> assigns;
};

//======================================================================
// Parser
//======================================================================
class Parser {
public:
    explicit Parser(vector<Token> t) : toks(move(t)) {}

    Design parse() {
        Design d;
        bool haveEntity = false, haveArch = false;
        while (!at(Tok::End)) {
            if (isKw("library") || isKw("use")) { skipTo(";"); continue; }
            if (isKw("entity")) { parseEntity(d); haveEntity = true; continue; }
            if (isKw("architecture")) {
                if (!haveEntity) fail(cur().line, "architecture before entity");
                parseArchitecture(d);
                haveArch = true;
                continue;
            }
            fail(cur().line, "expected entity or architecture, found '" + cur().text + "'");
        }
        if (!haveEntity) fail(0, "no entity found");
        if (!haveArch) fail(0, "no architecture found");
        return d;
    }

private:
    vector<Token> toks;
    size_t p = 0;

    const Token &cur() const { return toks[p]; }
    bool at(Tok k) const { return cur().kind == k; }
    bool isKw(const char *kw) const { return cur().kind == Tok::Ident && cur().text == kw; }
    bool isSym(const char *s) const { return cur().kind == Tok::Sym && cur().text == s; }
    Token next() { return toks[p++]; }

    void expectKw(const char *kw) {
        if (!isKw(kw)) fail(cur().line, string("expected '") + kw + "', found '" + cur().text + "'");
        p++;
    }
    void expectSym(const char *s) {
        if (!isSym(s)) fail(cur().line, string("expected '") + s + "', found '" + cur().text + "'");
        p++;
    }
    string ident() {
        if (!at(Tok::Ident)) fail(cur().line, "expected a name, found '" + cur().text + "'");
        return next().text;
    }
    int number() {
        if (!at(Tok::Number)) fail(cur().line, "expected a number, found '" + cur().text + "'");
        return stoi(next().text);
    }
    void skipTo(const char *s) {
        while (!at(Tok::End) && !isSym(s)) p++;
        if (at(Tok::End)) fail(cur().line, string("missing '") + s + "'");
        p++;
    }
    // end [kw] [name] ;
    void parseEnd(const char *kw) {
        expectKw("end");
        if (isKw(kw)) p++;
        if (at(Tok::Ident)) p++;
        expectSym(";");
    }

    Range parseType() {
        Range r;
        string t = ident();
        if (t == "std_logic" || t == "std_ulogic" || t == "bit") return r;
        if (t == "std_logic_vector" || t == "std_ulogic_vector" || t == "bit_vector") {
            expectSym("(");
            r.vec = true;
            r.left = number();
            if (isKw("downto")) { p++; r.downto = true; }
            else if (isKw("to")) { p++; r.downto = false; }
            else fail(cur().line, "expected 'downto' or 'to'");
            r.right = number();
            expectSym(")");
            if (r.downto ? r.left < r.right : r.left > r.right)
                fail(cur().line, "null range");
            return r;
        }
        fail(cur().line, "unsupported type '" + t + "' (use std_logic or std_logic_vector)");
    }

    void parseEntity(Design &d) {
        expectKw("entity");
        d.entity = ident();
        expectKw("is");
        if (isKw("generic")) fail(cur().line, "generics are not supported yet");
        expectKw("port");
        expectSym("(");
        for (;;) {
            int line = cur().line;
            vector<string> names{ident()};
            while (isSym(",")) { p++; names.push_back(ident()); }
            expectSym(":");
            bool isIn;
            if (isKw("in")) isIn = true;
            else if (isKw("out")) isIn = false;
            else fail(cur().line, "port mode must be 'in' or 'out'");
            p++;
            Range r = parseType();
            for (auto &n : names) d.ports.push_back({n, isIn, r, line});
            if (isSym(";")) { p++; continue; }
            break;
        }
        expectSym(")");
        expectSym(";");
        parseEnd("entity");
    }

    void parseArchitecture(Design &d) {
        expectKw("architecture");
        ident();
        expectKw("of");
        string ent = ident();
        if (ent != d.entity) fail(cur().line, "architecture is for '" + ent + "', entity is '" + d.entity + "'");
        expectKw("is");
        while (!isKw("begin")) {
            if (isKw("signal")) {
                p++;
                vector<string> names{ident()};
                while (isSym(",")) { p++; names.push_back(ident()); }
                expectSym(":");
                Range r = parseType();
                if (isSym(":=")) skipTo(";");  // initial value ignored
                else expectSym(";");
                for (auto &n : names) {
                    if (d.signals.count(n)) fail(cur().line, "signal '" + n + "' declared twice");
                    d.signals[n] = r;
                }
                continue;
            }
            if (isKw("constant") || isKw("component") || isKw("type"))
                fail(cur().line, "'" + cur().text + "' declarations are not supported yet");
            fail(cur().line, "unexpected '" + cur().text + "' in architecture declarations");
        }
        expectKw("begin");
        while (!isKw("end")) {
            if (isKw("process"))
                fail(cur().line, "process blocks are not supported yet (phase 2: clocked logic)");
            if (isKw("with"))
                fail(cur().line, "with/select is not supported yet; use when/else");
            d.assigns.push_back(parseAssign());
        }
        parseEnd("architecture");
    }

    Assign parseAssign() {
        Assign a;
        a.line = cur().line;
        // optional label
        if (at(Tok::Ident) && toks[p + 1].kind == Tok::Sym && toks[p + 1].text == ":") p += 2;
        a.target.line = cur().line;
        a.target.name = ident();
        if (isSym("(")) {
            p++;
            a.target.i1 = number();
            if (isKw("downto") || isKw("to")) {
                a.target.kind = Target::Slice;
                a.target.downto = isKw("downto");
                p++;
                a.target.i2 = number();
            } else {
                a.target.kind = Target::Index;
            }
            expectSym(")");
        }
        expectSym("<=");
        ExprP v = parseExpr();
        while (isKw("when")) {
            p++;
            ExprP c = parseExpr();
            a.conds.push_back({v, c});
            if (!isKw("else")) fail(cur().line, "'when' without 'else' would need a latch; add a final 'else'");
            p++;
            v = parseExpr();
        }
        a.elseValue = v;
        expectSym(";");
        return a;
    }

    // expr := relation { logop relation }   (VHDL: no mixing of different ops)
    ExprP parseExpr() {
        ExprP left = parseRelation();
        string op;
        while (isKw("and") || isKw("or") || isKw("xor") || isKw("nand") || isKw("nor") || isKw("xnor")) {
            string o = cur().text;
            int line = cur().line;
            if (!op.empty() && o != op)
                fail(line, "mixing '" + op + "' and '" + o + "' needs parentheses (VHDL rule)");
            if (!op.empty() && (o == "nand" || o == "nor"))
                fail(line, "'" + o + "' cannot be chained without parentheses (VHDL rule)");
            op = o;
            p++;
            auto e = make_shared<Expr>();
            e->kind = EK::Binary;
            e->name = o;
            e->line = line;
            e->a = left;
            e->b = parseRelation();
            left = e;
        }
        return left;
    }

    ExprP parseRelation() {
        ExprP left = parseConcat();
        if (isSym("=") || isSym("/=")) {
            auto e = make_shared<Expr>();
            e->kind = EK::Cmp;
            e->line = cur().line;
            e->name = next().text;
            e->a = left;
            e->b = parseConcat();
            return e;
        }
        return left;
    }

    ExprP parseConcat() {
        ExprP left = parseFactor();
        while (isSym("&")) {
            auto e = make_shared<Expr>();
            e->kind = EK::Concat;
            e->line = cur().line;
            p++;
            e->a = left;
            e->b = parseFactor();
            left = e;
        }
        return left;
    }

    ExprP parseFactor() {
        if (isKw("not")) {
            auto e = make_shared<Expr>();
            e->kind = EK::Unary;
            e->line = cur().line;
            e->name = "not";
            p++;
            e->a = parseFactor();
            return e;
        }
        return parsePrimary();
    }

    ExprP parsePrimary() {
        auto e = make_shared<Expr>();
        e->line = cur().line;
        if (isSym("(")) {
            p++;
            ExprP inner = parseExpr();
            expectSym(")");
            return inner;
        }
        if (at(Tok::Char)) {
            string c = next().text;
            if (c != "0" && c != "1") fail(e->line, "only '0' and '1' are supported");
            e->kind = EK::CharLit;
            e->lit = c;
            return e;
        }
        if (at(Tok::String)) {
            string s = next().text;
            for (char c : s)
                if (c != '0' && c != '1') fail(e->line, "bit string must contain only 0 and 1");
            if (s.empty()) fail(e->line, "empty bit string");
            e->kind = EK::StrLit;
            e->lit = s;
            return e;
        }
        if (at(Tok::Ident)) {
            string n = ident();
            if (n == "rising_edge" || n == "falling_edge")
                fail(e->line, "clock edges are not supported yet (phase 2)");
            e->name = n;
            e->kind = EK::Name;
            if (isSym("(")) {
                p++;
                e->i1 = number();
                if (isKw("downto") || isKw("to")) {
                    e->kind = EK::Slice;
                    e->downto = isKw("downto");
                    p++;
                    e->i2 = number();
                } else {
                    e->kind = EK::Index;
                }
                expectSym(")");
            }
            return e;
        }
        fail(e->line, "unexpected '" + cur().text + "' in expression");
    }
};

//======================================================================
// Gate netlist
//======================================================================
enum class Op { In, C0, C1, And, Or, Xor, Nand, Nor, Not };

struct Node {
    Op op;
    int a = -1, b = -1;
    int input = -1;  // for In: input bit number (InputWord lane)
};

class Netlist {
public:
    vector<Node> nodes;

    Netlist() {
        nodes.push_back({Op::C0});
        nodes.push_back({Op::C1});
    }
    static constexpr int ZERO = 0, ONE = 1;

    int input(int bit) {
        auto key = make_tuple((int)Op::In, bit, -1);
        auto it = memo.find(key);
        if (it != memo.end()) return it->second;
        Node n{Op::In};
        n.input = bit;
        nodes.push_back(n);
        return memo[key] = (int)nodes.size() - 1;
    }

    bool isConst(int x) const { return x == ZERO || x == ONE; }

    int mkNot(int x) {
        const Node &n = nodes[x];
        switch (n.op) {
        case Op::C0: return ONE;
        case Op::C1: return ZERO;
        case Op::Not: return n.a;
        case Op::And: return mk(Op::Nand, n.a, n.b);
        case Op::Or: return mk(Op::Nor, n.a, n.b);
        case Op::Nand: return mk(Op::And, n.a, n.b);
        case Op::Nor: return mk(Op::Or, n.a, n.b);
        default: return raw(Op::Not, x, -1);
        }
    }

    int mk(Op op, int a, int b) {
        if (op == Op::Not) return mkNot(a);
        if (a > b) swap(a, b);  // all binary ops here are commutative
        bool ca = isConst(a);
        // constant folding (after swap, a constant is always 'a')
        if (ca && isConst(b)) {
            int va = a == ONE, vb = b == ONE, r = 0;
            switch (op) {
            case Op::And: r = va & vb; break;
            case Op::Or: r = va | vb; break;
            case Op::Xor: r = va ^ vb; break;
            case Op::Nand: r = !(va & vb); break;
            case Op::Nor: r = !(va | vb); break;
            default: break;
            }
            return r ? ONE : ZERO;
        }
        if (ca) {
            bool one = a == ONE;
            switch (op) {
            case Op::And: return one ? b : ZERO;
            case Op::Or: return one ? ONE : b;
            case Op::Xor: return one ? mkNot(b) : b;
            case Op::Nand: return one ? mkNot(b) : ONE;
            case Op::Nor: return one ? ZERO : mkNot(b);
            default: break;
            }
        }
        if (a == b) {
            switch (op) {
            case Op::And: case Op::Or: return a;
            case Op::Xor: return ZERO;
            case Op::Nand: case Op::Nor: return mkNot(a);
            default: break;
            }
        }
        return raw(op, a, b);
    }

    // evaluate all nodes for one input word
    vector<uint8_t> eval(uint32_t inWord) const {
        vector<uint8_t> v(nodes.size());
        for (size_t i = 0; i < nodes.size(); i++) {
            const Node &n = nodes[i];
            uint8_t A = n.a >= 0 ? v[n.a] : 0, B = n.b >= 0 ? v[n.b] : 0;
            switch (n.op) {
            case Op::In: v[i] = (inWord >> n.input) & 1u; break;
            case Op::C0: v[i] = 0; break;
            case Op::C1: v[i] = 1; break;
            case Op::And: v[i] = A & B; break;
            case Op::Or: v[i] = A | B; break;
            case Op::Xor: v[i] = A ^ B; break;
            case Op::Nand: v[i] = !(A & B); break;
            case Op::Nor: v[i] = !(A | B); break;
            case Op::Not: v[i] = !A; break;
            }
        }
        return v;
    }

private:
    map<tuple<int, int, int>, int> memo;
    int raw(Op op, int a, int b) {
        auto key = make_tuple((int)op, a, b);
        auto it = memo.find(key);
        if (it != memo.end()) return it->second;
        Node n{op};
        n.a = a;
        n.b = b;
        nodes.push_back(n);
        return memo[key] = (int)nodes.size() - 1;
    }
};

//======================================================================
// Elaboration: AST -> netlist
//======================================================================
using Bits = vector<int>;  // node ids, left to right

struct PortBit {
    string label;  // e.g. "a" or "s(3)"
    string port;
    int index;
    int lane;      // lane in InputWord (in) or OutputWord (out)
};

class Elaborator {
public:
    Elaborator(const Design &d, Netlist &n) : D(d), N(n) {}

    vector<PortBit> inBits, outBits;
    vector<int> outNodes;  // node per outBits entry

    void run() {
        // ports and names
        for (auto &pt : D.ports) {
            if (D.signals.count(pt.name)) fail(pt.line, "'" + pt.name + "' is both a port and a signal");
            if (ranges.count(pt.name)) fail(pt.line, "port '" + pt.name + "' declared twice");
            ranges[pt.name] = pt.range;
            isInput[pt.name] = pt.isIn;
        }
        for (auto &s : D.signals) {
            ranges[s.first] = s.second;
            isInput[s.first] = false;
        }
        // input lanes: ports in declaration order, each from its rightmost
        // (least significant) bit upward
        int lane = 0;
        for (auto &pt : D.ports) {
            if (!pt.isIn) continue;
            int w = pt.range.width();
            for (int q = w - 1; q >= 0; q--) {
                int idx = pt.range.indexAt(q);
                if (lane >= 32) fail(pt.line, "more than 32 input bits");
                inBits.push_back({label(pt.name, pt.range, idx), pt.name, idx, lane});
                inputNode[{pt.name, q}] = N.input(lane);
                lane++;
            }
        }
        // drivers
        for (size_t ai = 0; ai < D.assigns.size(); ai++) {
            const Assign &a = D.assigns[ai];
            const Target &t = a.target;
            if (!ranges.count(t.name)) fail(t.line, "unknown name '" + t.name + "'");
            if (isInput[t.name]) fail(t.line, "cannot assign to input port '" + t.name + "'");
            vector<int> poss = targetPositions(t);
            for (size_t k = 0; k < poss.size(); k++) {
                auto key = make_pair(t.name, poss[k]);
                if (driver.count(key))
                    fail(t.line, "'" + label(t.name, ranges[t.name], ranges[t.name].indexAt(poss[k])) +
                                     "' has more than one driver");
                driver[key] = {(int)ai, (int)k};
            }
        }
        // outputs
        lane = 0;
        for (auto &pt : D.ports) {
            if (pt.isIn) continue;
            int w = pt.range.width();
            for (int q = w - 1; q >= 0; q--) {
                int idx = pt.range.indexAt(q);
                if (lane >= 32) fail(pt.line, "more than 32 output bits");
                outBits.push_back({label(pt.name, pt.range, idx), pt.name, idx, lane++});
                outNodes.push_back(bit(pt.name, q, pt.line));
            }
        }
        // warn about unused signals
        for (auto &s : D.signals)
            for (int q = 0; q < s.second.width(); q++)
                if (!driver.count({s.first, q}))
                    cerr << g_file << ": warning: signal bit '"
                         << label(s.first, s.second, s.second.indexAt(q)) << "' has no driver\n";
    }

    static string label(const string &n, const Range &r, int idx) {
        return r.vec ? n + "(" + to_string(idx) + ")" : n;
    }

private:
    const Design &D;
    Netlist &N;
    map<string, Range> ranges;
    map<string, bool> isInput;
    map<pair<string, int>, int> inputNode;               // (name,pos) -> node
    map<pair<string, int>, pair<int, int>> driver;       // (name,pos) -> (assign,pos in RHS)
    map<int, Bits> assignValue;                          // evaluated assigns
    set<int> inProgress;

    vector<int> targetPositions(const Target &t) {
        const Range &r = ranges[t.name];
        vector<int> out;
        if (t.kind == Target::Whole) {
            for (int q = 0; q < r.width(); q++) out.push_back(q);
        } else if (t.kind == Target::Index) {
            int q = r.pos(t.i1);
            if (q < 0) fail(t.line, "index " + to_string(t.i1) + " out of range for '" + t.name + "'");
            out.push_back(q);
        } else {
            sliceCheck(r, t.name, t.i1, t.i2, t.downto, t.line);
            int step = t.downto ? -1 : 1;
            for (int i = t.i1;; i += step) {
                out.push_back(r.pos(i));
                if (i == t.i2) break;
            }
        }
        return out;
    }

    void sliceCheck(const Range &r, const string &n, int i1, int i2, bool downto, int line) {
        if (!r.vec) fail(line, "'" + n + "' is not a vector");
        if (downto != r.downto) fail(line, "slice direction of '" + n + "' must match its declaration");
        if (r.pos(i1) < 0 || r.pos(i2) < 0 || (downto ? i1 < i2 : i1 > i2))
            fail(line, "slice out of range for '" + n + "'");
    }

    int bit(const string &name, int pos, int line) {
        auto in = inputNode.find({name, pos});
        if (in != inputNode.end()) return in->second;
        auto dr = driver.find({name, pos});
        if (dr == driver.end())
            fail(line, "'" + label(name, ranges[name], ranges[name].indexAt(pos)) + "' is read but never assigned");
        int ai = dr->second.first;
        return assignBits(ai)[dr->second.second];
    }

    const Bits &assignBits(int ai) {
        auto it = assignValue.find(ai);
        if (it != assignValue.end()) return it->second;
        const Assign &a = D.assigns[ai];
        if (inProgress.count(ai))
            fail(a.line, "combinational loop through '" + a.target.name +
                             "' (feedback needs a register: phase 2)");
        inProgress.insert(ai);
        size_t w = targetPositions(a.target).size();
        Bits v = eval(a.elseValue);
        checkWidth(v, w, a.line);
        for (int k = (int)a.conds.size() - 1; k >= 0; k--) {
            Bits val = eval(a.conds[k].first);
            checkWidth(val, w, a.line);
            int c = cond(a.conds[k].second);
            for (size_t j = 0; j < w; j++) v[j] = mux(c, val[j], v[j]);
        }
        inProgress.erase(ai);
        return assignValue[ai] = v;
    }

    void checkWidth(const Bits &v, size_t w, int line) {
        if (v.size() != w)
            fail(line, "width mismatch: target has " + to_string(w) + " bits, value has " + to_string(v.size()));
    }

    // c ? x : y
    int mux(int c, int x, int y) {
        if (x == y) return x;
        return N.mk(Op::Or, N.mk(Op::And, c, x), N.mk(Op::And, N.mkNot(c), y));
    }

    int cond(const ExprP &e) {
        Bits b = eval(e);
        if (b.size() != 1) fail(e->line, "condition must be 1 bit");
        return b[0];
    }

    Bits eval(const ExprP &e) {
        switch (e->kind) {
        case EK::CharLit:
            return {e->lit == "1" ? Netlist::ONE : Netlist::ZERO};
        case EK::StrLit: {
            Bits b;
            for (char c : e->lit) b.push_back(c == '1' ? Netlist::ONE : Netlist::ZERO);
            return b;
        }
        case EK::Name: {
            if (!ranges.count(e->name)) fail(e->line, "unknown name '" + e->name + "'");
            Bits b;
            for (int q = 0; q < ranges[e->name].width(); q++) b.push_back(bit(e->name, q, e->line));
            return b;
        }
        case EK::Index: {
            if (!ranges.count(e->name)) fail(e->line, "unknown name '" + e->name + "'");
            int q = ranges[e->name].pos(e->i1);
            if (q < 0 || !ranges[e->name].vec)
                fail(e->line, "bad index " + to_string(e->i1) + " for '" + e->name + "'");
            return {bit(e->name, q, e->line)};
        }
        case EK::Slice: {
            if (!ranges.count(e->name)) fail(e->line, "unknown name '" + e->name + "'");
            const Range &r = ranges[e->name];
            sliceCheck(r, e->name, e->i1, e->i2, e->downto, e->line);
            Bits b;
            int step = e->downto ? -1 : 1;
            for (int i = e->i1;; i += step) {
                b.push_back(bit(e->name, r.pos(i), e->line));
                if (i == e->i2) break;
            }
            return b;
        }
        case EK::Concat: {
            Bits a = eval(e->a), b = eval(e->b);
            a.insert(a.end(), b.begin(), b.end());
            return a;
        }
        case EK::Unary: {
            Bits a = eval(e->a);
            for (auto &x : a) x = N.mkNot(x);
            return a;
        }
        case EK::Binary: {
            Bits a = eval(e->a), b = eval(e->b);
            if (a.size() != b.size())
                fail(e->line, "'" + e->name + "' operands have different widths (" + to_string(a.size()) +
                                  " and " + to_string(b.size()) + ")");
            Bits r(a.size());
            for (size_t i = 0; i < a.size(); i++) {
                const string &o = e->name;
                if (o == "and") r[i] = N.mk(Op::And, a[i], b[i]);
                else if (o == "or") r[i] = N.mk(Op::Or, a[i], b[i]);
                else if (o == "xor") r[i] = N.mk(Op::Xor, a[i], b[i]);
                else if (o == "nand") r[i] = N.mk(Op::Nand, a[i], b[i]);
                else if (o == "nor") r[i] = N.mk(Op::Nor, a[i], b[i]);
                else r[i] = N.mkNot(N.mk(Op::Xor, a[i], b[i]));  // xnor
            }
            return r;
        }
        case EK::Cmp: {
            Bits a = eval(e->a), b = eval(e->b);
            if (a.size() != b.size())
                fail(e->line, "comparison of different widths (" + to_string(a.size()) + " and " +
                                  to_string(b.size()) + ")");
            int eq = Netlist::ONE;
            for (size_t i = 0; i < a.size(); i++)
                eq = N.mk(Op::And, eq, N.mkNot(N.mk(Op::Xor, a[i], b[i])));
            return {e->name == "=" ? eq : N.mkNot(eq)};
        }
        }
        fail(e->line, "internal: bad expression");
    }
};

//======================================================================
// Scheduling: layers, buffers, lanes, routes
//======================================================================
enum class LOp { And = 0, Or = 1, Xor = 2, Nor = 3, Nand = 4 };

struct Item {          // one lane of one layer
    LOp op;
    int srcA = -1, srcB = -1;   // lane in previous word, -1 = tied
    int tieA = 0, tieB = 0;     // value when tied
    int value;                  // node id this lane carries
    bool buffer = false;
};

struct Layer {
    vector<Item> items;              // indexed by lane
    uint32_t opMask[5] = {0, 0, 0, 0, 0};
    vector<pair<uint32_t, int>> routeA, routeB;  // (mask, shift)
    uint32_t tieMaskA = 0, tieValA = 0, tieMaskB = 0, tieValB = 0;
};

struct Schedule {
    vector<Layer> layers;
    vector<int> outLane;   // per output bit: lane in OutputWord
};

static Schedule schedule(const Netlist &N, const vector<int> &outNodes, const vector<PortBit> &inBits) {
    const auto &nodes = N.nodes;
    size_t nn = nodes.size();

    // reachable nodes from outputs
    vector<char> used(nn, 0);
    function<void(int)> mark = [&](int x) {
        if (x < 0 || used[x]) return;
        used[x] = 1;
        mark(nodes[x].a);
        mark(nodes[x].b);
    };
    for (int o : outNodes) mark(o);

    // ASAP level: inputs 0, gates 1 + max(operands); constants have no level
    vector<int> level(nn, 0);
    int D = 0;
    for (size_t i = 0; i < nn; i++) {
        if (!used[i]) continue;
        const Node &n = nodes[i];
        if (n.op == Op::In || n.op == Op::C0 || n.op == Op::C1) { level[i] = 0; continue; }
        int l = level[n.a];
        if (n.b >= 0) l = max(l, level[n.b]);
        level[i] = l + 1;
        D = max(D, level[i]);
    }
    bool constOut = false;
    for (int o : outNodes) if (N.isConst(o)) constOut = true;
    // outputs need at least one layer (pure wires / constants)
    if (D == 0) D = 1;

    // word index where each value must still be present
    vector<int> need(nn, -1);
    for (size_t i = 0; i < nn; i++) {
        if (!used[i]) continue;
        const Node &n = nodes[i];
        if (n.op == Op::In || n.op == Op::C0 || n.op == Op::C1) continue;
        for (int src : {n.a, n.b})
            if (src >= 0 && !N.isConst(src)) need[src] = max(need[src], level[i] - 1);
    }
    for (int o : outNodes)
        if (!N.isConst(o)) need[o] = max(need[o], D);
    (void)constOut;

    // word contents: word w holds values v with level[v] <= w <= need[v]
    // where level = computed in layer level[v] (word level[v]); inputs in word 0
    Schedule S;
    S.layers.resize(D);
    vector<map<int, int>> laneOf(D + 1);  // word -> value -> lane
    for (auto &ib : inBits) {
        int node = -1;
        for (size_t i = 0; i < nn; i++)
            if (nodes[i].op == Op::In && nodes[i].input == ib.lane) node = (int)i;
        if (node >= 0) laneOf[0][node] = ib.lane;
    }

    for (int w = 1; w <= D; w++) {
        Layer &L = S.layers[w - 1];
        vector<int> owner(32, -1);   // lane -> value
        auto place = [&](int value, int preferred) -> int {
            if (preferred >= 0 && preferred < 32 && owner[preferred] < 0) {
                owner[preferred] = value;
                return preferred;
            }
            for (int l = 0; l < 32; l++)
                if (owner[l] < 0) { owner[l] = value; return l; }
            ostringstream os;
            os << "layer " << (w - 1) << " needs more than 32 lanes (gates + pass-throughs); "
               << "split the design or wait for automatic layer splitting";
            fail(0, os.str());
        };

        // values present in this word, in a stable order
        vector<int> present;
        if (w == D) {
            // outputs first, in output-bit order, so OutputWord lane = output bit number
            for (int o : outNodes)
                if (find(present.begin(), present.end(), o) == present.end()) present.push_back(o);
        }
        for (size_t i = 0; i < nn; i++) {
            if (!used[i] || N.isConst((int)i)) continue;
            int lv = nodes[i].op == Op::In ? 0 : level[i];
            if (lv <= w && w <= need[i] && find(present.begin(), present.end(), (int)i) == present.end())
                present.push_back((int)i);
        }

        // build items
        map<int, Item> itemOf;
        for (int v : present) {
            Item it;
            it.value = v;
            const Node &n = nodes[v];
            bool isGate = n.op != Op::In && n.op != Op::C0 && n.op != Op::C1 && level[v] == w;
            if (N.isConst(v)) {               // constant output
                it.op = LOp::And;
                it.tieA = it.tieB = (v == Netlist::ONE);
            } else if (!isGate) {             // pass-through buffer
                it.op = LOp::And;
                it.buffer = true;
                it.srcA = it.srcB = laneOf[w - 1].at(v);
            } else {
                int a = n.a, b = n.b;
                switch (n.op) {
                case Op::And: it.op = LOp::And; break;
                case Op::Or: it.op = LOp::Or; break;
                case Op::Xor: it.op = LOp::Xor; break;
                case Op::Nand: it.op = LOp::Nand; break;
                case Op::Nor: it.op = LOp::Nor; break;
                case Op::Not: it.op = LOp::Nand; b = a; break;  // NOT x = x NAND x
                default: fail(0, "internal: bad gate");
                }
                it.srcA = laneOf[w - 1].at(a);
                it.srcB = laneOf[w - 1].at(b);
            }
            itemOf[v] = it;
        }
        // constant output values present only in the last word
        if (w == D)
            for (int o : outNodes)
                if (N.isConst(o) && !itemOf.count(o)) {
                    Item it;
                    it.value = o;
                    it.op = LOp::And;
                    it.tieA = it.tieB = (o == Netlist::ONE);
                    itemOf[o] = it;
                }

        // lanes: outputs in order (last word), then keep sources' lanes (shift 0)
        vector<int> order;
        if (w == D)
            for (int o : outNodes)
                if (find(order.begin(), order.end(), o) == order.end()) order.push_back(o);
        for (int v : present)
            if (find(order.begin(), order.end(), v) == order.end()) order.push_back(v);

        L.items.assign(32, Item{});
        vector<char> filled(32, 0);
        for (size_t k = 0; k < order.size(); k++) {
            int v = order[k];
            Item &it = itemOf[v];
            int pref = (w == D && k < outNodes.size()) ? -1 : it.srcA;
            if (w == D) {
                // output lanes: position of first occurrence in outNodes
                auto pos = find(outNodes.begin(), outNodes.end(), v);
                if (pos != outNodes.end()) pref = (int)(pos - outNodes.begin());
            }
            int lane = place(v, pref);
            laneOf[w][v] = lane;
            L.items[lane] = it;
            filled[lane] = 1;
        }

        // masks, ties, routes
        map<int, uint32_t> shA, shB;
        for (int lane = 0; lane < 32; lane++) {
            if (!filled[lane]) continue;
            const Item &it = L.items[lane];
            uint32_t bitm = 1u << lane;
            L.opMask[(int)it.op] |= bitm;
            if (it.srcA < 0) { L.tieMaskA |= bitm; if (it.tieA) L.tieValA |= bitm; }
            else shA[lane - it.srcA] |= 1u << it.srcA;
            if (it.srcB < 0) { L.tieMaskB |= bitm; if (it.tieB) L.tieValB |= bitm; }
            else shB[lane - it.srcB] |= 1u << it.srcB;
        }
        for (auto &kv : shA) L.routeA.push_back({kv.second, kv.first});
        for (auto &kv : shB) L.routeB.push_back({kv.second, kv.first});
        // unused lanes produce 0: no op mask bit set
    }

    for (int o : outNodes) S.outLane.push_back(laneOf[D].at(o));
    return S;
}

//======================================================================
// Layered evaluation exactly like RouteLayer1 + SolveLayer2
//======================================================================
static uint32_t routeWord(uint32_t src, const vector<pair<uint32_t, int>> &r) {
    uint32_t o = 0;
    for (auto &g : r) {
        uint32_t v = src & g.first;
        o |= g.second >= 0 ? (v << g.second) : (v >> (-g.second));
    }
    return o;
}

static uint32_t runLayers(const Schedule &S, uint32_t in) {
    uint32_t w = in;
    for (auto &L : S.layers) {
        uint32_t A = routeWord(w, L.routeA), B = routeWord(w, L.routeB);
        A = (A & ~L.tieMaskA) | (L.tieValA & L.tieMaskA);
        B = (B & ~L.tieMaskB) | (L.tieValB & L.tieMaskB);
        uint32_t r = 0;
        r |= (A & B) & L.opMask[0];
        r |= (A | B) & L.opMask[1];
        r |= (A ^ B) & L.opMask[2];
        r |= ~(A | B) & L.opMask[3];
        r |= ~(A & B) & L.opMask[4];
        w = r;
    }
    return w;
}

static void selfCheck(const Netlist &N, const vector<int> &outNodes, const Schedule &S, int nIn) {
    vector<uint32_t> tests;
    if (nIn <= 16) {
        for (uint32_t x = 0; x < (1u << nIn); x++) tests.push_back(x);
    } else {
        uint32_t s = 12345;
        uint32_t mask = nIn >= 32 ? 0xFFFFFFFFu : ((1u << nIn) - 1u);
        for (int k = 0; k < 4096; k++) {
            s = s * 1664525u + 1013904223u;
            tests.push_back(s & mask);
        }
    }
    for (uint32_t x : tests) {
        auto v = N.eval(x);
        uint32_t want = 0;
        for (size_t k = 0; k < outNodes.size(); k++)
            if (v[outNodes[k]]) want |= 1u << S.outLane[k];
        uint32_t got = runLayers(S, x);
        uint32_t outMask = 0;
        for (int l : S.outLane) outMask |= 1u << l;
        if ((got & outMask) != want) {
            ostringstream os;
            os << "internal: self-check failed for input 0x" << hex << x << " (want 0x" << want
               << ", got 0x" << got << ")";
            fail(0, os.str());
        }
    }
}

//======================================================================
// Pin file
//======================================================================
struct PinSpec {
    string port;  // "a" or "s(3)"
    char portLetter;
    int pin;
    bool isIn;
    bool pullup = false, activeLow = false;
    int line;
};

static vector<PinSpec> readPins(const string &path) {
    vector<PinSpec> out;
    ifstream f(path);
    if (!f) return out;
    string saved = g_file;
    g_file = path;
    string line;
    int ln = 0;
    while (getline(f, line)) {
        ln++;
        auto h = line.find('#');
        if (h != string::npos) line = line.substr(0, h);
        auto dd = line.find("--");
        if (dd != string::npos) line = line.substr(0, dd);
        istringstream is(line);
        vector<string> w;
        string t;
        while (is >> t) w.push_back(lower(t));
        if (w.empty()) continue;
        if (w.size() < 3) fail(ln, "expected: <port> <PTxN> <in|out> [pullup] [activelow]");
        PinSpec p;
        p.port = w[0];
        p.line = ln;
        const string &pin = w[1];
        if (pin.size() < 4 || pin.substr(0, 2) != "pt" || (pin[2] != 'a' && pin[2] != 'b'))
            fail(ln, "pin must look like PTA5 or PTB10");
        p.portLetter = (char)toupper(pin[2]);
        try { p.pin = stoi(pin.substr(3)); } catch (...) { fail(ln, "bad pin number"); }
        if (p.pin < 0 || p.pin > 31) fail(ln, "pin number must be 0..31");
        if (w[2] == "in") p.isIn = true;
        else if (w[2] == "out") p.isIn = false;
        else fail(ln, "direction must be 'in' or 'out'");
        for (size_t k = 3; k < w.size(); k++) {
            if (w[k] == "pullup") p.pullup = true;
            else if (w[k] == "activelow" || w[k] == "active_low") p.activeLow = true;
            else fail(ln, "unknown option '" + w[k] + "' (pullup, activelow)");
        }
        if (p.portLetter == 'B' && (p.pin == 1 || p.pin == 2))
            fail(ln, "PTB1/PTB2 are UART0 (console)");
        if (p.portLetter == 'A' && (p.pin == 0 || p.pin == 2))
            fail(ln, "PTA0/PTA2 are SWD (debugger)");
        out.push_back(p);
    }
    g_file = saved;
    return out;
}

//======================================================================
// C output
//======================================================================
static string cname(const string &s) {
    string o;
    bool up = true;
    for (char c : s) {
        if (c == '_') { up = true; continue; }
        o += up ? (char)toupper((unsigned char)c) : c;
        up = false;
    }
    return o;
}

static string hex32(uint32_t v) {
    char b[16];
    snprintf(b, sizeof b, "0x%08X", v);
    return b;
}

static const char *opName(LOp o) {
    static const char *n[] = {"AND", "OR", "XOR", "NOR", "NAND"};
    return n[(int)o];
}

struct Compiled {
    string srcPath;
    Design design;
    Netlist net;
    vector<PortBit> inBits, outBits;
    vector<int> outNodes;
    Schedule sched;
    vector<PinSpec> pins;
    string pinsPath;
};

static string describe(const Netlist &N, int v, const map<int, string> &names, int depth = 0) {
    auto it = names.find(v);
    if (it != names.end()) return it->second;
    if (v == Netlist::ZERO) return "'0'";
    if (v == Netlist::ONE) return "'1'";
    const Node &n = N.nodes[v];
    if (depth > 2) return "n" + to_string(v);
    auto sub = [&](int x) { return describe(N, x, names, depth + 1); };
    switch (n.op) {
    case Op::Not: return "not " + sub(n.a);
    case Op::And: return "(" + sub(n.a) + " and " + sub(n.b) + ")";
    case Op::Or: return "(" + sub(n.a) + " or " + sub(n.b) + ")";
    case Op::Xor: return "(" + sub(n.a) + " xor " + sub(n.b) + ")";
    case Op::Nand: return "(" + sub(n.a) + " nand " + sub(n.b) + ")";
    case Op::Nor: return "(" + sub(n.a) + " nor " + sub(n.b) + ")";
    default: return "n" + to_string(v);
    }
}

static void emitCircuit(ostream &o, Compiled &c) {
    string P = cname(c.design.entity);
    const Schedule &S = c.sched;
    map<int, string> names;
    for (auto &ib : c.inBits) {
        for (size_t i = 0; i < c.net.nodes.size(); i++)
            if (c.net.nodes[i].op == Op::In && c.net.nodes[i].input == ib.lane) names[(int)i] = ib.label;
    }

    o << "/*====================================================================\n";
    o << " * " << c.design.entity << "  (from " << c.srcPath << ")\n";
    o << " *   " << S.layers.size() << " layer(s)\n";
    o << " *   InputWord lanes : ";
    for (auto &b : c.inBits) o << b.lane << "=" << b.label << " ";
    o << "\n *   OutputWord lanes: ";
    for (size_t k = 0; k < c.outBits.size(); k++) o << S.outLane[k] << "=" << c.outBits[k].label << " ";
    o << "\n *\n";
    for (size_t li = 0; li < S.layers.size(); li++) {
        const Layer &L = S.layers[li];
        o << " *   layer " << li << ":";
        int shown = 0;
        for (int lane = 0; lane < 32; lane++) {
            bool on = false;
            for (int k = 0; k < 5; k++) if (L.opMask[k] >> lane & 1u) on = true;
            if (!on) continue;
            const Item &it = L.items[lane];
            if (shown++ % 3 == 0) o << "\n *     ";
            o << "[" << lane << "] ";
            if (it.buffer) o << "pass " << describe(c.net, it.value, names);
            else if (it.srcA < 0) o << "const " << it.tieA;
            else o << opName(it.op) << " " << describe(c.net, it.value, names);
            o << "   ";
        }
        o << "\n";
    }
    o << " *====================================================================*/\n";

    // pins
    o << "static const GpioPin " << P << "Pins[] = {\n";
    o << "    /* lane  port    pin  flags */\n";
    vector<string> used;
    auto findBit = [&](const string &port, bool isIn) -> const PortBit * {
        auto &v = isIn ? c.inBits : c.outBits;
        for (auto &b : v) if (b.label == port) return &b;
        return nullptr;
    };
    int pinCount = 0;
    for (auto &p : c.pins) {
        const PortBit *b = findBit(p.port, p.isIn);
        if (!b) {
            if (findBit(p.port, !p.isIn)) {
                g_file = c.pinsPath;
                fail(p.line, "'" + p.port + "' is an " + string(p.isIn ? "output" : "input") + " port");
            }
            g_file = c.pinsPath;
            fail(p.line, "no port bit named '" + p.port + "' in entity " + c.design.entity +
                             " (vector bits are written like s(3))");
        }
        if (find(used.begin(), used.end(), p.port) != used.end()) {
            g_file = c.pinsPath;
            fail(p.line, "'" + p.port + "' given a pin twice");
        }
        used.push_back(p.port);
        int lane = b->lane;
        if (!p.isIn) {
            for (size_t k = 0; k < c.outBits.size(); k++)
                if (c.outBits[k].label == p.port) lane = S.outLane[k];
        }
        string flags = p.isIn ? "GPIO_IN " : "GPIO_OUT";
        if (p.pullup) flags += " | GPIO_PULLUP";
        if (p.activeLow) flags += " | GPIO_ACTIVE_LOW";
        char line[160];
        snprintf(line, sizeof line, "    { %2d,    PORT_%c, %2d,  %s },  /* %s */\n", lane, p.portLetter, p.pin,
                 flags.c_str(), p.port.c_str());
        o << line;
        pinCount++;
    }
    if (pinCount == 0) o << "    { 0, PORT_A, 0, GPIO_IN }  /* placeholder: no pins file */\n";
    o << "};\n";
    for (auto &b : c.inBits)
        if (find(used.begin(), used.end(), b.label) == used.end())
            cerr << c.srcPath << ": note: input '" << b.label << "' has no pin (set it with the console 'i')\n";
    for (auto &b : c.outBits)
        if (find(used.begin(), used.end(), b.label) == used.end())
            cerr << c.srcPath << ": note: output '" << b.label << "' has no pin (see it with the console 's')\n";

    // routes
    for (size_t li = 0; li < S.layers.size(); li++) {
        const Layer &L = S.layers[li];
        for (int ab = 0; ab < 2; ab++) {
            auto &r = ab ? L.routeB : L.routeA;
            if (r.empty()) continue;
            o << "static const RouteGroup " << P << "L" << li << (ab ? "B" : "A") << "[] = {";
            for (size_t k = 0; k < r.size(); k++)
                o << (k ? ", " : " ") << "{" << hex32(r[k].first) << ", " << r[k].second << "}";
            o << " };\n";
        }
    }

    // layers
    o << "static const Layer " << P << "Layers[] = {\n";
    for (size_t li = 0; li < S.layers.size(); li++) {
        const Layer &L = S.layers[li];
        o << "    {   /* layer " << li << " */\n";
        o << "        /* AND        OR          XOR         NOR         NAND */\n";
        o << "        { " << hex32(L.opMask[0]) << ", " << hex32(L.opMask[1]) << ", " << hex32(L.opMask[2])
          << ", " << hex32(L.opMask[3]) << ", " << hex32(L.opMask[4]) << " },\n";
        string ra = P + "L" + to_string(li) + "A", rb = P + "L" + to_string(li) + "B";
        if (L.routeA.empty()) o << "        0, 0,\n";
        else o << "        " << ra << ", COUNT_OF(" << ra << "),\n";
        if (L.routeB.empty()) o << "        0, 0,\n";
        else o << "        " << rb << ", COUNT_OF(" << rb << "),\n";
        o << "        " << hex32(L.tieMaskA) << ", " << hex32(L.tieValA) << ",   /* tie A */\n";
        o << "        " << hex32(L.tieMaskB) << ", " << hex32(L.tieValB) << "    /* tie B */\n";
        o << "    }" << (li + 1 < S.layers.size() ? "," : "") << "\n";
    }
    o << "};\n\n";

    o << "const Circuit " << P << "Circuit = {\n";
    o << "    \"" << c.design.entity << "\",\n";
    o << "    " << P << "Pins,   " << (pinCount ? "COUNT_OF(" + P + "Pins)" : string("0")) << ",\n";
    o << "    " << P << "Layers, COUNT_OF(" << P << "Layers)\n";
    o << "};\n\n";
}

//======================================================================
// Driver
//======================================================================
static string readFile(const string &p) {
    ifstream f(p, ios::binary);
    if (!f) throw CompileError(p + ": error: cannot open file");
    stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static string pinsPathFor(const string &vhd) {
    auto dot = vhd.find_last_of('.');
    auto slash = vhd.find_last_of("/\\");
    string base = (dot != string::npos && (slash == string::npos || dot > slash)) ? vhd.substr(0, dot) : vhd;
    return base + ".pins";
}

int main(int argc, char **argv) {
    string outPath = "circuits.c";
    vector<string> inputs;
    for (int i = 1; i < argc; i++) {
        string a = argv[i];
        if (a == "-o" && i + 1 < argc) outPath = argv[++i];
        else if (a == "-h" || a == "--help") {
            cout << "usage: vhdl2circ [-o circuits.c] design.vhd [more.vhd ...]\n"
                    "  pins are read from design.pins next to each design.vhd\n";
            return 0;
        } else inputs.push_back(a);
    }
    if (inputs.empty()) {
        cerr << "usage: vhdl2circ [-o circuits.c] design.vhd [more.vhd ...]\n";
        return 2;
    }

    vector<unique_ptr<Compiled>> all;
    try {
        set<string> names;
        for (auto &path : inputs) {
            g_file = path;
            auto c = make_unique<Compiled>();
            c->srcPath = path;
            c->design = Parser(lex(readFile(path))).parse();
            if (names.count(cname(c->design.entity)))
                fail(0, "two designs named '" + c->design.entity + "'");
            names.insert(cname(c->design.entity));
            Elaborator el(c->design, c->net);
            el.run();
            c->inBits = el.inBits;
            c->outBits = el.outBits;
            c->outNodes = el.outNodes;
            if (c->outNodes.empty()) fail(0, "entity has no outputs");
            c->sched = schedule(c->net, c->outNodes, c->inBits);
            selfCheck(c->net, c->outNodes, c->sched, (int)c->inBits.size());
            c->pinsPath = pinsPathFor(path);
            c->pins = readPins(c->pinsPath);
            if (c->pins.empty())
                cerr << path << ": note: no pins file (" << c->pinsPath << "), circuit has no GPIO\n";
            all.push_back(move(c));
        }

        ostringstream o;
        o << "/*********************************************************************\n"
             " * circuits.c  --  GENERATED by vhdl2circ, do not edit by hand.\n"
             " * Edit the .vhd / .pins files and run vhdl2circ again.\n"
             " *\n"
             " * Sources:\n";
        for (auto &c : all) o << " *   " << c->srcPath << (c->pins.empty() ? "" : " + " + c->pinsPath) << "\n";
        o << " *********************************************************************/\n"
             "#include \"circuits.h\"\n\n"
             "#define COUNT_OF(x) (sizeof(x) / sizeof((x)[0]))\n\n";
        for (auto &c : all) emitCircuit(o, *c);
        o << "/* Console 'c' cycles through these; the first one runs at reset. */\n";
        o << "const Circuit *const CircuitList[] = {\n";
        for (size_t k = 0; k < all.size(); k++)
            o << "    &" << cname(all[k]->design.entity) << "Circuit" << (k + 1 < all.size() ? "," : "") << "\n";
        o << "};\nconst uint32_t CircuitCount = COUNT_OF(CircuitList);\n";

        ofstream f(outPath, ios::binary);
        if (!f) throw CompileError(outPath + ": error: cannot write file");
        f << o.str();

        for (auto &c : all) {
            size_t gates = 0, bufs = 0;
            for (auto &L : c->sched.layers)
                for (int lane = 0; lane < 32; lane++) {
                    bool on = false;
                    for (int k = 0; k < 5; k++) if (L.opMask[k] >> lane & 1u) on = true;
                    if (!on) continue;
                    if (L.items[lane].buffer) bufs++; else gates++;
                }
            cout << c->srcPath << ": " << c->design.entity << ": " << c->inBits.size() << " in, "
                 << c->outBits.size() << " out, " << c->sched.layers.size() << " layers, " << gates
                 << " gates, " << bufs << " pass-throughs, self-check OK\n";
        }
        cout << "wrote " << outPath << "\n";
    } catch (const CompileError &e) {
        cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
