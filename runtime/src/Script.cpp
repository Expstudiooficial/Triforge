#include "engine/Script.h"
#include "engine/Audio.h"
#include "engine/Input.h"
#include "engine/Particles.h"
#include "engine/Physics.h"
#include "engine/Scene.h"

#include <algorithm>
#include <charconv>
#include <locale>
#include <sstream>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace engine {
namespace {

// ---- Limits (documented in Script.h) ---------------------------------------
constexpr std::size_t kMaxSourceBytes = 1u << 20;
constexpr std::size_t kMaxStringBytes = 1u << 20;
constexpr int kMaxCallDepth = 256;
constexpr int kMaxParseDepth = 256;
constexpr std::size_t kMaxSpawnsPerCall = 4096;
constexpr std::size_t kMaxSoundsPerCall = 256;
constexpr int kDefaultBudget = 100000;
constexpr double kPiD = 3.14159265358979323846;

struct ScriptError {
    int line = 1;
    std::string message;
};
[[noreturn]] void fail(int line, std::string message) {
    throw ScriptError{line, std::move(message)};
}

// ---- Values -----------------------------------------------------------------
struct FunctionDef {
    std::string name;
    std::vector<std::string> params;
    const struct Stmt* body = nullptr; // Block stmt owned by ScriptState AST
    int line = 1;
};

struct Value {
    enum class Type { Nil, Number, String, Bool, Function };
    Type type = Type::Nil;
    double number = 0;
    bool boolean = false;
    std::string str;
    std::shared_ptr<FunctionDef> function;

    static Value nil() { return {}; }
    static Value num(double v) { Value x; x.type = Type::Number; x.number = v; return x; }
    static Value string(std::string v) {
        Value x; x.type = Type::String; x.str = std::move(v); return x;
    }
    static Value booleanOf(bool v) { Value x; x.type = Type::Bool; x.boolean = v; return x; }
    static Value fn(std::shared_ptr<FunctionDef> f) {
        Value x; x.type = Type::Function; x.function = std::move(f); return x;
    }
};

const char* typeName(Value::Type t) {
    switch (t) {
        case Value::Type::Nil: return "nil";
        case Value::Type::Number: return "number";
        case Value::Type::String: return "string";
        case Value::Type::Bool: return "bool";
        case Value::Type::Function: return "function";
    }
    return "nil";
}

bool truthy(const Value& v) {
    switch (v.type) {
        case Value::Type::Nil: return false;
        case Value::Type::Bool: return v.boolean;
        case Value::Type::Number: return v.number != 0.0;
        case Value::Type::String: return !v.str.empty();
        case Value::Type::Function: return true;
    }
    return false;
}

std::string formatNumber(double v) {
    if (std::isnan(v)) return "nan";
    if (std::isinf(v)) return v > 0 ? "inf" : "-inf";
    if (v == std::trunc(v) && std::abs(v) < 1e15) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(v));
        return buf;
    }
    char buf[64];
    auto res = std::to_chars(buf, buf + sizeof(buf), v);
    if (res.ec == std::errc()) return std::string(buf, res.ptr);
    std::snprintf(buf, sizeof(buf), "%.10g", v);
    return buf;
}

std::string stringify(const Value& v) {
    switch (v.type) {
        case Value::Type::Nil: return "nil";
        case Value::Type::Bool: return v.boolean ? "true" : "false";
        case Value::Type::Number: return formatNumber(v.number);
        case Value::Type::String: return v.str;
        case Value::Type::Function:
            return "<fn " + (v.function ? v.function->name : std::string("?")) + ">";
    }
    return "nil";
}

bool valuesEqual(const Value& a, const Value& b) {
    if (a.type != b.type) return false;
    switch (a.type) {
        case Value::Type::Nil: return true;
        case Value::Type::Bool: return a.boolean == b.boolean;
        case Value::Type::Number: return a.number == b.number;
        case Value::Type::String: return a.str == b.str;
        case Value::Type::Function: return a.function == b.function;
    }
    return false;
}

// ---- Lexer ------------------------------------------------------------------
enum class Tok {
    Eof, Number, String, Ident,
    Let, Var, Fn, If, Else, While, For, Break, Continue, Return,
    True, False, Nil,
    Plus, Minus, Star, Slash, Percent,
    EqEq, NotEq, Less, LessEq, Greater, GreaterEq,
    AndAnd, OrOr, Bang, Assign,
    PlusEq, MinusEq, StarEq, SlashEq, PlusPlus, MinusMinus,
    LParen, RParen, LBrace, RBrace, Semicolon, Comma
};

struct Token {
    Tok kind = Tok::Eof;
    std::string text;   // identifier / string literal value
    double number = 0;  // number literal value
    int line = 1;
};

bool isIdentStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool isIdentChar(char c) { return isIdentStart(c) || (c >= '0' && c <= '9'); }
bool isDigit(char c) { return c >= '0' && c <= '9'; }

std::vector<Token> lex(const std::string& src) {
    std::vector<Token> out;
    std::size_t i = 0;
    int line = 1;
    auto peek = [&](std::size_t off = 0) -> char {
        return i + off < src.size() ? src[i + off] : '\0';
    };
    while (i < src.size()) {
        char c = src[i];
        if (c == '\n') { ++line; ++i; continue; }
        if (c == ' ' || c == '\t' || c == '\r') { ++i; continue; }
        if (c == '/' && peek(1) == '/') {
            while (i < src.size() && src[i] != '\n') ++i;
            continue;
        }
        if (c == '/' && peek(1) == '*') {
            int startLine = line;
            i += 2;
            bool closed = false;
            while (i < src.size()) {
                if (src[i] == '\n') ++line;
                if (src[i] == '*' && peek(1) == '/') { i += 2; closed = true; break; }
                ++i;
            }
            if (!closed) fail(startLine, "unterminated block comment");
            continue;
        }
        Token tok;
        tok.line = line;
        if (isDigit(c) || (c == '.' && isDigit(peek(1)))) {
            std::size_t start = i;
            while (isDigit(peek())) ++i;
            if (peek() == '.') { ++i; while (isDigit(peek())) ++i; }
            if (peek() == 'e' || peek() == 'E') {
                std::size_t j = i + 1;
                if (j < src.size() && (src[j] == '+' || src[j] == '-')) ++j;
                if (j < src.size() && isDigit(src[j])) {
                    i = j;
                    while (isDigit(peek())) ++i;
                }
            }
            std::string text = src.substr(start, i - start);
            double value = 0;
            // Android NDK libc++ does not implement floating-point from_chars.
            // Classic locale keeps script decimal syntax independent of the OS locale.
            std::istringstream number(text);
            number.imbue(std::locale::classic());
            number >> std::noskipws >> value;
            if (!number || number.peek() != std::char_traits<char>::eof() || !std::isfinite(value))
                fail(line, "invalid number '" + text + "'");
            tok.kind = Tok::Number;
            tok.number = value;
            out.push_back(std::move(tok));
            continue;
        }
        if (c == '"') {
            ++i;
            std::string value;
            bool closed = false;
            while (i < src.size()) {
                char ch = src[i++];
                if (ch == '"') { closed = true; break; }
                if (ch == '\n') fail(tok.line, "unterminated string literal");
                if (ch == '\\') {
                    if (i >= src.size()) break;
                    char esc = src[i++];
                    switch (esc) {
                        case 'n': value += '\n'; break;
                        case 't': value += '\t'; break;
                        case 'r': value += '\r'; break;
                        case '0': value += '\0'; break;
                        case '\\': value += '\\'; break;
                        case '"': value += '"'; break;
                        default: fail(tok.line, std::string("unknown escape '\\") + esc + "'");
                    }
                } else {
                    value += ch;
                }
                if (value.size() > kMaxStringBytes) fail(tok.line, "string literal too large");
            }
            if (!closed) fail(tok.line, "unterminated string literal");
            tok.kind = Tok::String;
            tok.text = std::move(value);
            out.push_back(std::move(tok));
            continue;
        }
        if (isIdentStart(c)) {
            std::size_t start = i;
            while (isIdentChar(peek())) ++i;
            std::string word = src.substr(start, i - start);
            static const std::pair<const char*, Tok> kKeywords[] = {
                {"let", Tok::Let}, {"var", Tok::Var}, {"fn", Tok::Fn},
                {"if", Tok::If}, {"else", Tok::Else}, {"while", Tok::While},
                {"for", Tok::For}, {"break", Tok::Break},
                {"continue", Tok::Continue}, {"return", Tok::Return},
                {"true", Tok::True}, {"false", Tok::False}, {"nil", Tok::Nil},
            };
            tok.kind = Tok::Ident;
            for (const auto& [word2, kind] : kKeywords) {
                if (word == word2) { tok.kind = kind; break; }
            }
            tok.text = std::move(word);
            out.push_back(std::move(tok));
            continue;
        }
        ++i; // consume c; peek() is now the following character
        auto two = [&](char second, Tok kind) -> bool {
            if (peek() == second) { ++i; tok.kind = kind; out.push_back(tok); return true; }
            return false;
        };
        switch (c) {
            case '+':
                if (two('+', Tok::PlusPlus) || two('=', Tok::PlusEq)) continue;
                tok.kind = Tok::Plus; break;
            case '-':
                if (two('-', Tok::MinusMinus) || two('=', Tok::MinusEq)) continue;
                tok.kind = Tok::Minus; break;
            case '*':
                if (two('=', Tok::StarEq)) continue;
                tok.kind = Tok::Star; break;
            case '/':
                if (two('=', Tok::SlashEq)) continue;
                tok.kind = Tok::Slash; break;
            case '%': tok.kind = Tok::Percent; break;
            case '=':
                if (two('=', Tok::EqEq)) continue;
                tok.kind = Tok::Assign; break;
            case '!':
                if (two('=', Tok::NotEq)) continue;
                tok.kind = Tok::Bang; break;
            case '<':
                if (two('=', Tok::LessEq)) continue;
                tok.kind = Tok::Less; break;
            case '>':
                if (two('=', Tok::GreaterEq)) continue;
                tok.kind = Tok::Greater; break;
            case '&':
                if (two('&', Tok::AndAnd)) continue;
                fail(line, "unexpected '&' (use '&&')");
            case '|':
                if (two('|', Tok::OrOr)) continue;
                fail(line, "unexpected '|' (use '||')");
            case '(': tok.kind = Tok::LParen; break;
            case ')': tok.kind = Tok::RParen; break;
            case '{': tok.kind = Tok::LBrace; break;
            case '}': tok.kind = Tok::RBrace; break;
            case ';': tok.kind = Tok::Semicolon; break;
            case ',': tok.kind = Tok::Comma; break;
            default:
                fail(line, std::string("unexpected character '") + c + "'");
        }
        out.push_back(std::move(tok));
    }
    Token eof;
    eof.kind = Tok::Eof;
    eof.line = line;
    out.push_back(std::move(eof));
    return out;
}

// ---- AST --------------------------------------------------------------------
struct Expr {
    enum class Kind { Number, String, Bool, Nil, Var, Unary, Binary, Logic,
                      Assign, IncDec, Call };
    Kind kind = Kind::Nil;
    int line = 1;
    double number = 0;
    bool boolean = false;
    std::string text; // string literal / variable name / operator spelling
    bool prefix = false; // IncDec only
    std::vector<std::unique_ptr<Expr>> kids; // operands; Call: [callee, args...]
};

struct Stmt {
    enum class Kind { ExprStmt, VarDecl, Block, If, While, For,
                      Break, Continue, Return, FnDecl, Empty };
    Kind kind = Kind::Empty;
    int line = 1;
    std::string name;                    // VarDecl / FnDecl
    std::vector<std::string> params;     // FnDecl
    std::unique_ptr<Expr> expr;          // value / condition (may be null)
    std::unique_ptr<Stmt> init;          // For init (may be null)
    std::unique_ptr<Stmt> step;          // For step (may be null)
    std::vector<std::unique_ptr<Stmt>> body;     // Block / If-then / loop body(1)
    std::vector<std::unique_ptr<Stmt>> elseBody; // If-else (0 or 1)
};

// ---- Parser -----------------------------------------------------------------
class Parser {
public:
    explicit Parser(std::vector<Token> tokens) : tokens_(std::move(tokens)) {}

    std::vector<std::unique_ptr<Stmt>> parseProgram() {
        std::vector<std::unique_ptr<Stmt>> program;
        while (!check(Tok::Eof)) program.push_back(parseStatement());
        return program;
    }

private:
    std::vector<Token> tokens_;
    std::size_t pos_ = 0;
    int loopDepth_ = 0;
    int depth_ = 0;

    const Token& peek() const { return tokens_[pos_]; }
    const Token& previous() const { return tokens_[pos_ - 1]; }
    bool check(Tok k) const { return peek().kind == k; }
    bool match(Tok k) {
        if (!check(k)) return false;
        ++pos_;
        return true;
    }
    const Token& advance() {
        if (pos_ + 1 < tokens_.size()) ++pos_;
        return previous();
    }
    const Token& expect(Tok k, const char* what) {
        if (check(k)) return advance();
        fail(peek().line, std::string("expected ") + what);
    }
    struct DepthGuard {
        Parser& p;
        explicit DepthGuard(Parser& parser, int line) : p(parser) {
            if (++p.depth_ > kMaxParseDepth) fail(line, "expression/statement nesting too deep");
        }
        ~DepthGuard() { --p.depth_; }
    };

    std::unique_ptr<Stmt> makeStmt(Stmt::Kind kind, int line) {
        auto s = std::make_unique<Stmt>();
        s->kind = kind;
        s->line = line;
        return s;
    }
    std::unique_ptr<Expr> makeExpr(Expr::Kind kind, int line) {
        auto e = std::make_unique<Expr>();
        e->kind = kind;
        e->line = line;
        return e;
    }

    std::unique_ptr<Stmt> parseBlock() {
        int line = expect(Tok::LBrace, "'{'").line;
        auto block = makeStmt(Stmt::Kind::Block, line);
        while (!check(Tok::RBrace) && !check(Tok::Eof))
            block->body.push_back(parseStatement());
        expect(Tok::RBrace, "'}' to close block");
        return block;
    }

    std::unique_ptr<Stmt> parseVarDecl(bool needSemicolon) {
        int line = advance().line; // let / var
        std::string name = expect(Tok::Ident, "variable name after 'let'/'var'").text;
        auto stmt = makeStmt(Stmt::Kind::VarDecl, line);
        stmt->name = std::move(name);
        if (match(Tok::Assign)) stmt->expr = parseExpression();
        if (needSemicolon) expect(Tok::Semicolon, "';' after variable declaration");
        return stmt;
    }

    std::unique_ptr<Stmt> parseFnDecl() {
        int line = advance().line; // fn
        std::string name = expect(Tok::Ident, "function name after 'fn'").text;
        expect(Tok::LParen, "'(' after function name");
        auto stmt = makeStmt(Stmt::Kind::FnDecl, line);
        stmt->name = std::move(name);
        if (!check(Tok::RParen)) {
            do {
                std::string param = expect(Tok::Ident, "parameter name").text;
                for (const std::string& seen : stmt->params)
                    if (seen == param)
                        fail(line, "duplicate parameter '" + param + "'");
                stmt->params.push_back(std::move(param));
            } while (match(Tok::Comma));
        }
        expect(Tok::RParen, "')' after parameters");
        int savedLoops = loopDepth_;
        loopDepth_ = 0; // break/continue may not cross a function boundary
        stmt->body.push_back(parseBlock());
        loopDepth_ = savedLoops;
        return stmt;
    }

    std::unique_ptr<Stmt> parseStatement() {
        DepthGuard guard(*this, peek().line);
        int line = peek().line;
        if (check(Tok::LBrace)) return parseBlock();
        if (check(Tok::Let) || check(Tok::Var)) return parseVarDecl(true);
        if (check(Tok::Fn)) return parseFnDecl();
        if (match(Tok::Semicolon)) return makeStmt(Stmt::Kind::Empty, line);
        if (match(Tok::If)) {
            auto stmt = makeStmt(Stmt::Kind::If, line);
            expect(Tok::LParen, "'(' after 'if'");
            stmt->expr = parseExpression();
            expect(Tok::RParen, "')' after if condition");
            stmt->body.push_back(parseStatement());
            if (match(Tok::Else)) stmt->elseBody.push_back(parseStatement());
            return stmt;
        }
        if (match(Tok::While)) {
            auto stmt = makeStmt(Stmt::Kind::While, line);
            expect(Tok::LParen, "'(' after 'while'");
            stmt->expr = parseExpression();
            expect(Tok::RParen, "')' after while condition");
            ++loopDepth_;
            stmt->body.push_back(parseStatement());
            --loopDepth_;
            return stmt;
        }
        if (match(Tok::For)) {
            auto stmt = makeStmt(Stmt::Kind::For, line);
            expect(Tok::LParen, "'(' after 'for'");
            if (check(Tok::Let) || check(Tok::Var)) {
                stmt->init = parseVarDecl(false);
            } else if (!check(Tok::Semicolon)) {
                auto init = makeStmt(Stmt::Kind::ExprStmt, peek().line);
                init->expr = parseExpression();
                stmt->init = std::move(init);
            }
            expect(Tok::Semicolon, "';' after for-loop initializer");
            if (!check(Tok::Semicolon)) stmt->expr = parseExpression();
            expect(Tok::Semicolon, "';' after for-loop condition");
            if (!check(Tok::RParen)) {
                auto step = makeStmt(Stmt::Kind::ExprStmt, peek().line);
                step->expr = parseExpression();
                stmt->step = std::move(step);
            }
            expect(Tok::RParen, "')' after for-loop clauses");
            ++loopDepth_;
            stmt->body.push_back(parseStatement());
            --loopDepth_;
            return stmt;
        }
        if (match(Tok::Break)) {
            if (loopDepth_ == 0) fail(line, "'break' outside of a loop");
            expect(Tok::Semicolon, "';' after 'break'");
            return makeStmt(Stmt::Kind::Break, line);
        }
        if (match(Tok::Continue)) {
            if (loopDepth_ == 0) fail(line, "'continue' outside of a loop");
            expect(Tok::Semicolon, "';' after 'continue'");
            return makeStmt(Stmt::Kind::Continue, line);
        }
        if (match(Tok::Return)) {
            auto stmt = makeStmt(Stmt::Kind::Return, line);
            if (!check(Tok::Semicolon)) stmt->expr = parseExpression();
            expect(Tok::Semicolon, "';' after return value");
            return stmt;
        }
        auto stmt = makeStmt(Stmt::Kind::ExprStmt, line);
        stmt->expr = parseExpression();
        expect(Tok::Semicolon, "';' after expression");
        return stmt;
    }

    std::unique_ptr<Expr> parseExpression() { return parseAssignment(); }

    std::unique_ptr<Expr> parseAssignment() {
        DepthGuard guard(*this, peek().line);
        auto expr = parseLogicOr();
        Tok k = peek().kind;
        if (k == Tok::Assign || k == Tok::PlusEq || k == Tok::MinusEq ||
            k == Tok::StarEq || k == Tok::SlashEq) {
            int line = advance().line;
            if (expr->kind != Expr::Kind::Var)
                fail(line, "invalid assignment target (only variables can be assigned)");
            auto assign = makeExpr(Expr::Kind::Assign, line);
            assign->text = expr->text;
            assign->boolean = (k != Tok::Assign); // compound assignment flag
            auto value = parseAssignment();
            if (k == Tok::Assign) {
                assign->kids.push_back(std::move(value));
            } else {
                // x op= e  ==>  x = x op e   (x read once, before e runs is
                // not guaranteed; e is evaluated after reading x here only
                // in the sense that both are operands of the binary node,
                // evaluated left to right)
                auto binary = makeExpr(Expr::Kind::Binary, line);
                binary->text = (k == Tok::PlusEq) ? "+" : (k == Tok::MinusEq) ? "-"
                               : (k == Tok::StarEq) ? "*" : "/";
                auto read = makeExpr(Expr::Kind::Var, line);
                read->text = assign->text;
                binary->kids.push_back(std::move(read));
                binary->kids.push_back(std::move(value));
                assign->kids.push_back(std::move(binary));
            }
            return assign;
        }
        return expr;
    }

    std::unique_ptr<Expr> parseLogicOr() {
        auto expr = parseLogicAnd();
        while (check(Tok::OrOr)) {
            int line = advance().line;
            auto node = makeExpr(Expr::Kind::Logic, line);
            node->text = "||";
            node->kids.push_back(std::move(expr));
            node->kids.push_back(parseLogicAnd());
            expr = std::move(node);
        }
        return expr;
    }
    std::unique_ptr<Expr> parseLogicAnd() {
        auto expr = parseEquality();
        while (check(Tok::AndAnd)) {
            int line = advance().line;
            auto node = makeExpr(Expr::Kind::Logic, line);
            node->text = "&&";
            node->kids.push_back(std::move(expr));
            node->kids.push_back(parseEquality());
            expr = std::move(node);
        }
        return expr;
    }
    std::unique_ptr<Expr> parseEquality() {
        auto expr = parseComparison();
        while (check(Tok::EqEq) || check(Tok::NotEq)) {
            Tok op = advance().kind;
            int line = previous().line;
            auto node = makeExpr(Expr::Kind::Binary, line);
            node->text = (op == Tok::EqEq) ? "==" : "!=";
            node->kids.push_back(std::move(expr));
            node->kids.push_back(parseComparison());
            expr = std::move(node);
        }
        return expr;
    }
    std::unique_ptr<Expr> parseComparison() {
        auto expr = parseTerm();
        while (check(Tok::Less) || check(Tok::LessEq) ||
               check(Tok::Greater) || check(Tok::GreaterEq)) {
            Tok op = advance().kind;
            int line = previous().line;
            auto node = makeExpr(Expr::Kind::Binary, line);
            node->text = (op == Tok::Less) ? "<" : (op == Tok::LessEq) ? "<="
                         : (op == Tok::Greater) ? ">" : ">=";
            node->kids.push_back(std::move(expr));
            node->kids.push_back(parseTerm());
            expr = std::move(node);
        }
        return expr;
    }
    std::unique_ptr<Expr> parseTerm() {
        auto expr = parseFactor();
        while (check(Tok::Plus) || check(Tok::Minus)) {
            Tok op = advance().kind;
            int line = previous().line;
            auto node = makeExpr(Expr::Kind::Binary, line);
            node->text = (op == Tok::Plus) ? "+" : "-";
            node->kids.push_back(std::move(expr));
            node->kids.push_back(parseFactor());
            expr = std::move(node);
        }
        return expr;
    }
    std::unique_ptr<Expr> parseFactor() {
        auto expr = parseUnary();
        while (check(Tok::Star) || check(Tok::Slash) || check(Tok::Percent)) {
            Tok op = advance().kind;
            int line = previous().line;
            auto node = makeExpr(Expr::Kind::Binary, line);
            node->text = (op == Tok::Star) ? "*" : (op == Tok::Slash) ? "/" : "%";
            node->kids.push_back(std::move(expr));
            node->kids.push_back(parseUnary());
            expr = std::move(node);
        }
        return expr;
    }
    std::unique_ptr<Expr> parseUnary() {
        DepthGuard guard(*this, peek().line);
        int line = peek().line;
        if (match(Tok::Minus) || match(Tok::Bang)) {
            Tok op = previous().kind;
            auto node = makeExpr(Expr::Kind::Unary, line);
            node->text = (op == Tok::Minus) ? "-" : "!";
            node->kids.push_back(parseUnary());
            return node;
        }
        if (match(Tok::PlusPlus) || match(Tok::MinusMinus)) {
            Tok op = previous().kind;
            auto operand = parseUnary();
            if (operand->kind != Expr::Kind::Var)
                fail(line, "prefix '++'/'--' requires a variable");
            auto node = makeExpr(Expr::Kind::IncDec, line);
            node->text = operand->text;
            node->number = (op == Tok::PlusPlus) ? 1.0 : -1.0;
            node->prefix = true;
            return node;
        }
        return parsePostfix();
    }
    std::unique_ptr<Expr> parsePostfix() {
        auto expr = parsePrimary();
        while (true) {
            if (check(Tok::LParen)) {
                int line = advance().line;
                auto call = makeExpr(Expr::Kind::Call, line);
                call->kids.push_back(std::move(expr));
                if (!check(Tok::RParen)) {
                    do { call->kids.push_back(parseExpression()); }
                    while (match(Tok::Comma));
                }
                expect(Tok::RParen, "')' after arguments");
                expr = std::move(call);
            } else if (check(Tok::PlusPlus) || check(Tok::MinusMinus)) {
                Tok op = advance().kind;
                int line = previous().line;
                if (expr->kind != Expr::Kind::Var)
                    fail(line, "postfix '++'/'--' requires a variable");
                auto node = makeExpr(Expr::Kind::IncDec, line);
                node->text = expr->text;
                node->number = (op == Tok::PlusPlus) ? 1.0 : -1.0;
                node->prefix = false;
                expr = std::move(node);
            } else {
                break;
            }
        }
        return expr;
    }
    std::unique_ptr<Expr> parsePrimary() {
        DepthGuard guard(*this, peek().line);
        int line = peek().line;
        if (match(Tok::Number)) {
            auto e = makeExpr(Expr::Kind::Number, line);
            e->number = previous().number;
            return e;
        }
        if (match(Tok::String)) {
            auto e = makeExpr(Expr::Kind::String, line);
            e->text = previous().text;
            return e;
        }
        if (match(Tok::True)) {
            auto e = makeExpr(Expr::Kind::Bool, line);
            e->boolean = true;
            return e;
        }
        if (match(Tok::False)) {
            auto e = makeExpr(Expr::Kind::Bool, line);
            e->boolean = false;
            return e;
        }
        if (match(Tok::Nil)) return makeExpr(Expr::Kind::Nil, line);
        if (match(Tok::Ident)) {
            auto e = makeExpr(Expr::Kind::Var, line);
            e->text = previous().text;
            return e;
        }
        if (match(Tok::LParen)) {
            auto e = parseExpression();
            expect(Tok::RParen, "')' after expression");
            return e;
        }
        fail(line, "expected an expression");
    }
};

// ---- Environments + per-script state ----------------------------------------
struct Env {
    std::shared_ptr<Env> parent;
    std::unordered_map<std::string, Value> vars;
    explicit Env(std::shared_ptr<Env> p = nullptr) : parent(std::move(p)) {}

    Value* find(const std::string& name) {
        for (Env* e = this; e != nullptr; e = e->parent.get()) {
            auto it = e->vars.find(name);
            if (it != e->vars.end()) return &it->second;
        }
        return nullptr;
    }
};

struct ScriptState {
    std::string source;
    bool compiled = false;
    bool topLevelDone = false;
    std::vector<std::unique_ptr<Stmt>> program;
    std::unordered_map<std::string, std::shared_ptr<FunctionDef>> functions;
    std::shared_ptr<Env> globals = std::make_shared<Env>();
    std::uint64_t rngState = 0x9E3779B97F4A7C15ull;
    // playSound clip cache: (audio engine, freq Hz rounded, length ms) -> id
    std::map<std::tuple<const AudioEngine*, int, int>, int> clipCache;
};

struct ReturnSignal { Value value; };
struct BreakSignal {};
struct ContinueSignal {};

// ---- Interpreter (one instance per top-level/callback invocation) -----------
class Interpreter {
public:
    Interpreter(Scene& scene, Entity self, ScriptState& state,
                const ScriptHost& host, ScriptStats& stats, int budget)
        : scene_(scene), self_(self), state_(state), host_(host),
          stats_(stats), budget_(budget > 0 ? budget : kDefaultBudget) {}

    std::size_t instructionsUsed() const { return used_; }

    void runTopLevel() {
        try {
            for (const auto& stmt : state_.program) {
                if (stmt->kind == Stmt::Kind::FnDecl) continue; // hoisted
                exec(*stmt, state_.globals);
            }
        } catch (const ReturnSignal&) {
            // `return;` at top level simply stops the top-level code.
        }
    }

    // Invoke a user function value; caller checked it exists.
    Value callFunction(const std::shared_ptr<FunctionDef>& fn,
                       std::vector<Value> args, int line) {
        if (args.size() != fn->params.size())
            fail(line, "function '" + fn->name + "' expects " +
                       std::to_string(fn->params.size()) + " argument(s), got " +
                       std::to_string(args.size()));
        if (depth_ >= kMaxCallDepth)
            fail(line, "maximum call depth exceeded (recursion too deep)");
        auto env = std::make_shared<Env>(state_.globals);
        for (std::size_t i = 0; i < args.size(); ++i)
            env->vars[fn->params[i]] = std::move(args[i]);
        ++depth_;
        struct DepthPop { int& d; ~DepthPop() { --d; } } pop{depth_};
        try {
            // Body block statements run directly in the function env so
            // params and top-of-body declarations share one scope.
            for (const auto& stmt : fn->body->body) exec(*stmt, env);
        } catch (const ReturnSignal& ret) {
            return ret.value;
        }
        return Value::nil();
    }

private:
    Scene& scene_;
    Entity self_;
    ScriptState& state_;
    ScriptHost host_;
    ScriptStats& stats_;
    int budget_;
    std::size_t used_ = 0;
    int depth_ = 0;
    std::size_t spawnsThisCall_ = 0;
    std::size_t soundsThisCall_ = 0;

    void charge(int line) {
        if (++used_ > static_cast<std::size_t>(budget_))
            fail(line, "instruction budget exceeded (" +
                       std::to_string(budget_) + " per callback)");
    }

    // -- statements --
    void exec(const Stmt& stmt, const std::shared_ptr<Env>& env) {
        charge(stmt.line);
        switch (stmt.kind) {
            case Stmt::Kind::Empty:
                return;
            case Stmt::Kind::ExprStmt:
                (void)eval(*stmt.expr, env);
                return;
            case Stmt::Kind::VarDecl: {
                Value value = stmt.expr ? eval(*stmt.expr, env) : Value::nil();
                if (!env->vars.emplace(stmt.name, std::move(value)).second)
                    fail(stmt.line, "variable '" + stmt.name +
                                    "' is already declared in this scope");
                return;
            }
            case Stmt::Kind::Block: {
                auto child = std::make_shared<Env>(env);
                for (const auto& inner : stmt.body) exec(*inner, child);
                return;
            }
            case Stmt::Kind::If:
                if (truthy(eval(*stmt.expr, env))) {
                    execScoped(*stmt.body[0], env);
                } else if (!stmt.elseBody.empty()) {
                    execScoped(*stmt.elseBody[0], env);
                }
                return;
            case Stmt::Kind::While:
                while (truthy(eval(*stmt.expr, env))) {
                    try {
                        execScoped(*stmt.body[0], env);
                    } catch (const BreakSignal&) {
                        break;
                    } catch (const ContinueSignal&) {
                    }
                }
                return;
            case Stmt::Kind::For: {
                auto loopEnv = std::make_shared<Env>(env);
                if (stmt.init) exec(*stmt.init, loopEnv);
                while (!stmt.expr || truthy(eval(*stmt.expr, loopEnv))) {
                    try {
                        execScoped(*stmt.body[0], loopEnv);
                    } catch (const BreakSignal&) {
                        break;
                    } catch (const ContinueSignal&) {
                    }
                    if (stmt.step) exec(*stmt.step, loopEnv);
                }
                return;
            }
            case Stmt::Kind::Break:
                throw BreakSignal{};
            case Stmt::Kind::Continue:
                throw ContinueSignal{};
            case Stmt::Kind::Return:
                throw ReturnSignal{stmt.expr ? eval(*stmt.expr, env) : Value::nil()};
            case Stmt::Kind::FnDecl:
                registerFunction(stmt);
                return;
        }
    }

    // Loop/if bodies get a fresh child scope per execution so declarations
    // in a single-statement body do not leak or collide across iterations.
    // (A Block body adds one more harmless scope of its own.)
    void execScoped(const Stmt& stmt, const std::shared_ptr<Env>& env) {
        if (stmt.kind == Stmt::Kind::Block) {
            exec(stmt, env);
        } else {
            exec(stmt, std::make_shared<Env>(env));
        }
    }

    void registerFunction(const Stmt& stmt) {
        auto def = std::make_shared<FunctionDef>();
        def->name = stmt.name;
        def->params = stmt.params;
        def->body = stmt.body[0].get();
        def->line = stmt.line;
        state_.functions[stmt.name] = std::move(def); // later decl wins
    }

    // -- expressions --
    double requireNumber(const Value& v, int line, const std::string& what) {
        if (v.type != Value::Type::Number)
            fail(line, what + " requires a number, got " + typeName(v.type));
        return v.number;
    }

    Value eval(const Expr& expr, const std::shared_ptr<Env>& env) {
        charge(expr.line);
        switch (expr.kind) {
            case Expr::Kind::Number: return Value::num(expr.number);
            case Expr::Kind::String: return Value::string(expr.text);
            case Expr::Kind::Bool: return Value::booleanOf(expr.boolean);
            case Expr::Kind::Nil: return Value::nil();
            case Expr::Kind::Var: {
                if (Value* v = env->find(expr.text)) return *v;
                auto it = state_.functions.find(expr.text);
                if (it != state_.functions.end()) return Value::fn(it->second);
                fail(expr.line, "undefined variable '" + expr.text + "'");
            }
            case Expr::Kind::Unary: {
                Value v = eval(*expr.kids[0], env);
                if (expr.text == "!")
                    return Value::booleanOf(!truthy(v));
                return Value::num(-requireNumber(v, expr.line, "unary '-'"));
            }
            case Expr::Kind::Logic: {
                bool left = truthy(eval(*expr.kids[0], env));
                if (expr.text == "&&" && !left) return Value::booleanOf(false);
                if (expr.text == "||" && left) return Value::booleanOf(true);
                return Value::booleanOf(truthy(eval(*expr.kids[1], env)));
            }
            case Expr::Kind::Binary:
                return evalBinary(expr, env);
            case Expr::Kind::Assign: {
                Value value = eval(*expr.kids[0], env);
                Value* slot = env->find(expr.text);
                if (slot == nullptr)
                    fail(expr.line, "assignment to undeclared variable '" +
                                    expr.text + "' (declare it with let/var first)");
                *slot = value;
                return value;
            }
            case Expr::Kind::IncDec: {
                Value* slot = env->find(expr.text);
                if (slot == nullptr)
                    fail(expr.line, "undefined variable '" + expr.text + "'");
                double old = requireNumber(*slot, expr.line,
                                           "'++'/'--' on '" + expr.text + "'");
                slot->number = old + expr.number;
                return Value::num(expr.prefix ? slot->number : old);
            }
            case Expr::Kind::Call:
                return evalCall(expr, env);
        }
        return Value::nil();
    }

    Value evalBinary(const Expr& expr, const std::shared_ptr<Env>& env) {
        const std::string& op = expr.text;
        Value left = eval(*expr.kids[0], env);
        Value right = eval(*expr.kids[1], env);
        if (op == "==") return Value::booleanOf(valuesEqual(left, right));
        if (op == "!=") return Value::booleanOf(!valuesEqual(left, right));
        if (op == "+" && (left.type == Value::Type::String ||
                          right.type == Value::Type::String)) {
            std::string joined = stringify(left) + stringify(right);
            if (joined.size() > kMaxStringBytes)
                fail(expr.line, "string too large (limit 1 MiB)");
            return Value::string(std::move(joined));
        }
        if (op == "<" || op == "<=" || op == ">" || op == ">=") {
            int cmp;
            if (left.type == Value::Type::Number && right.type == Value::Type::Number) {
                cmp = (left.number < right.number) ? -1
                      : (left.number > right.number) ? 1 : 0;
            } else if (left.type == Value::Type::String &&
                       right.type == Value::Type::String) {
                cmp = left.str.compare(right.str);
            } else {
                fail(expr.line, "cannot compare " + std::string(typeName(left.type)) +
                                " with " + typeName(right.type) + " using '" + op + "'");
            }
            bool result = (op == "<") ? cmp < 0 : (op == "<=") ? cmp <= 0
                          : (op == ">") ? cmp > 0 : cmp >= 0;
            return Value::booleanOf(result);
        }
        double a = requireNumber(left, expr.line, "operator '" + op + "'");
        double b = requireNumber(right, expr.line, "operator '" + op + "'");
        if (op == "+") return Value::num(a + b);
        if (op == "-") return Value::num(a - b);
        if (op == "*") return Value::num(a * b);
        if (op == "/") {
            if (b == 0.0) fail(expr.line, "division by zero");
            return Value::num(a / b);
        }
        if (op == "%") {
            if (b == 0.0) fail(expr.line, "modulo by zero");
            return Value::num(std::fmod(a, b));
        }
        fail(expr.line, "unknown operator '" + op + "'");
    }

    Value evalCall(const Expr& expr, const std::shared_ptr<Env>& env) {
        const Expr& callee = *expr.kids[0];
        // Host bindings are resolved by name only when no variable or user
        // function shadows them.
        if (callee.kind == Expr::Kind::Var && env->find(callee.text) == nullptr &&
            state_.functions.find(callee.text) == state_.functions.end()) {
            std::vector<Value> args;
            args.reserve(expr.kids.size() - 1);
            for (std::size_t i = 1; i < expr.kids.size(); ++i)
                args.push_back(eval(*expr.kids[i], env));
            return callHost(callee.text, args, expr.line);
        }
        Value fn = eval(callee, env);
        if (fn.type != Value::Type::Function)
            fail(expr.line, "attempt to call a " + std::string(typeName(fn.type)) +
                            " value (not a function)");
        std::vector<Value> args;
        args.reserve(expr.kids.size() - 1);
        for (std::size_t i = 1; i < expr.kids.size(); ++i)
            args.push_back(eval(*expr.kids[i], env));
        return callFunction(fn.function, std::move(args), expr.line);
    }

    // Host bindings; defined below.
    Value callHost(const std::string& name, std::vector<Value>& args, int line);
    void requireArgCount(const std::string& name, const std::vector<Value>& args,
                         std::size_t expected, int line) {
        if (args.size() != expected)
            fail(line, name + "() expects " + std::to_string(expected) +
                       " argument(s), got " + std::to_string(args.size()));
    }
    double argNumber(const std::string& name, const Value& v, int line) {
        return requireNumber(v, line, name + "() argument");
    }
    Entity argEntity(const std::string& name, const Value& v, int line) {
        double n = argNumber(name, v, line);
        if (n < 0 || n > 4294967295.0 || n != std::trunc(n))
            fail(line, name + "() expects an entity id, got " + formatNumber(n));
        return static_cast<Entity>(n);
    }
    Transform* transformOf(Entity e, bool create) {
        if (!scene_.registry().alive(e)) return nullptr;
        Transform* t = scene_.registry().get<Transform>(e);
        if (t == nullptr && create)
            t = &scene_.registry().add<Transform>(e, Transform{});
        return t;
    }
    double nextRandom() { // xorshift64*, uniform [0, 1)
        std::uint64_t x = state_.rngState;
        x ^= x >> 12;
        x ^= x << 25;
        x ^= x >> 27;
        state_.rngState = x;
        std::uint64_t bits = x * 0x2545F4914F6CDD1Dull;
        return static_cast<double>(bits >> 11) * (1.0 / 9007199254740992.0);
    }
};

// ---- Host bindings ------------------------------------------------------------
Value Interpreter::callHost(const std::string& name, std::vector<Value>& args, int line) {
    auto num1 = [&](const char* fn) {
        requireArgCount(fn, args, 1, line);
        return argNumber(fn, args[0], line);
    };
    auto num2 = [&](const char* fn) {
        requireArgCount(fn, args, 2, line);
        return std::pair<double, double>{argNumber(fn, args[0], line),
                                         argNumber(fn, args[1], line)};
    };

    if (name == "print" || name == "log") {
        if (host_.log != nullptr) {
            std::string text;
            for (std::size_t i = 0; i < args.size(); ++i) {
                if (i > 0) text += ' ';
                text += stringify(args[i]);
            }
            host_.log->push_back(std::move(text));
        }
        return Value::nil();
    }
    if (name == "time") { requireArgCount(name, args, 0, line); return Value::num(host_.time); }
    if (name == "dt") { requireArgCount(name, args, 0, line); return Value::num(host_.dt); }
    if (name == "self") { requireArgCount(name, args, 0, line); return Value::num(self_); }

    if (name == "getX" || name == "getY" || name == "getZ") {
        requireArgCount(name, args, 0, line);
        const Transform* t = transformOf(self_, false);
        if (t == nullptr) return Value::num(0);
        return Value::num(name == "getX" ? t->position.x
                          : name == "getY" ? t->position.y : t->position.z);
    }
    if (name == "setPos" || name == "move") {
        requireArgCount(name, args, 3, line);
        Vec3 v{static_cast<float>(argNumber(name, args[0], line)),
               static_cast<float>(argNumber(name, args[1], line)),
               static_cast<float>(argNumber(name, args[2], line))};
        if (Transform* t = transformOf(self_, true)) {
            if (name == "setPos") t->position = v;
            else t->position += v;
        }
        return Value::nil();
    }
    if (name == "rotateY") {
        double degrees = num1("rotateY");
        if (Transform* t = transformOf(self_, true)) {
            Quaternion yaw = Quaternion::axisAngle(
                Vec3{0, 1, 0}, radians(static_cast<float>(degrees)));
            t->rotation = (yaw * t->rotation).normalized();
        }
        return Value::nil();
    }
    if (name == "getRotY") {
        requireArgCount(name, args, 0, line);
        const Transform* t = transformOf(self_, false);
        if (t == nullptr) return Value::num(0);
        Vec3 forward = t->rotation.normalized().rotate(Vec3{0, 0, -1});
        double degrees = std::atan2(-forward.x, -forward.z) * 180.0 / kPiD;
        // Round off float-quaternion noise so rotateY(90) reads back as 90.
        return Value::num(std::round(degrees * 10000.0) / 10000.0);
    }
    if (name == "getEntityX" || name == "getEntityY" || name == "getEntityZ") {
        requireArgCount(name, args, 1, line);
        const Transform* t = transformOf(argEntity(name, args[0], line), false);
        if (t == nullptr) return Value::num(0);
        return Value::num(name == "getEntityX" ? t->position.x
                          : name == "getEntityY" ? t->position.y : t->position.z);
    }
    if (name == "setEntityPos") {
        requireArgCount(name, args, 4, line);
        Entity e = argEntity(name, args[0], line);
        Vec3 v{static_cast<float>(argNumber(name, args[1], line)),
               static_cast<float>(argNumber(name, args[2], line)),
               static_cast<float>(argNumber(name, args[3], line))};
        if (Transform* t = transformOf(e, true)) t->position = v;
        return Value::nil();
    }

    if (name == "input") {
        requireArgCount(name, args, 1, line);
        if (args[0].type != Value::Type::String)
            fail(line, "input() expects an action name string, got " +
                       std::string(typeName(args[0].type)));
        const std::string& action = args[0].str;
        Action mapped;
        if (action == "forward") mapped = Action::MoveForward;
        else if (action == "back") mapped = Action::MoveBack;
        else if (action == "left") mapped = Action::MoveLeft;
        else if (action == "right") mapped = Action::MoveRight;
        else if (action == "up") mapped = Action::MoveUp;
        else if (action == "down") mapped = Action::MoveDown;
        else if (action == "sprint") mapped = Action::Sprint;
        else if (action == "jump") mapped = Action::Jump;
        else if (action == "fire") mapped = Action::Fire;
        else if (action == "orbit") mapped = Action::Orbit;
        else fail(line, "unknown input action '" + action + "'");
        bool down = host_.input != nullptr && host_.input->actionDown(mapped);
        return Value::num(down ? 1 : 0);
    }
    if (name == "axisX" || name == "axisY" || name == "axisZ") {
        requireArgCount(name, args, 0, line);
        if (host_.input == nullptr) return Value::num(0);
        if (name == "axisX")
            return Value::num(host_.input->axis(Action::MoveRight, Action::MoveLeft));
        if (name == "axisY")
            return Value::num(host_.input->axis(Action::MoveUp, Action::MoveDown));
        // Forward is -Z, so forward input yields -1.
        return Value::num(host_.input->axis(Action::MoveBack, Action::MoveForward));
    }

    if (name == "spawn") {
        requireArgCount(name, args, 3, line);
        Vec3 v{static_cast<float>(argNumber(name, args[0], line)),
               static_cast<float>(argNumber(name, args[1], line)),
               static_cast<float>(argNumber(name, args[2], line))};
        if (++spawnsThisCall_ > kMaxSpawnsPerCall)
            fail(line, "spawn() limit exceeded (4096 per callback)");
        Entity e = scene_.createEntity(v);
        ++stats_.entitiesSpawned;
        return Value::num(e);
    }
    if (name == "destroy") {
        requireArgCount(name, args, 1, line);
        Entity e = argEntity(name, args[0], line);
        if (!scene_.registry().alive(e)) return Value::num(0);
        scene_.registry().destroy(e);
        return Value::num(1);
    }
    if (name == "exists") {
        requireArgCount(name, args, 1, line);
        return Value::num(scene_.registry().alive(argEntity(name, args[0], line)) ? 1 : 0);
    }
    if (name == "impulse" || name == "impulseEntity") {
        std::size_t base = (name == "impulse") ? 0 : 1;
        requireArgCount(name, args, base + 3, line);
        Entity e = (base == 0) ? self_ : argEntity(name, args[0], line);
        Vec3 v{static_cast<float>(argNumber(name, args[base], line)),
               static_cast<float>(argNumber(name, args[base + 1], line)),
               static_cast<float>(argNumber(name, args[base + 2], line))};
        if (!scene_.registry().alive(e)) return Value::num(0);
        RigidBody* body = scene_.registry().get<RigidBody>(e);
        if (body == nullptr) // documented: created with defaults if absent
            body = &scene_.registry().add<RigidBody>(e, RigidBody{});
        body->applyImpulse(v);
        return Value::num(1);
    }
    if (name == "burst") {
        double count = num1("burst");
        if (host_.particles == nullptr) return Value::num(0);
        double clamped = std::clamp(std::floor(count), 0.0, 100000.0);
        Vec3 pos{};
        if (const Transform* t = transformOf(self_, false)) pos = t->position;
        host_.particles->burst(self_, pos, makeSparksEmitter(),
                               static_cast<std::size_t>(clamped));
        return Value::num(clamped);
    }
    if (name == "playSound") {
        auto [freq, seconds] = num2("playSound");
        if (freq <= 0) fail(line, "playSound() frequency must be > 0");
        if (seconds <= 0) fail(line, "playSound() seconds must be > 0");
        freq = std::min(freq, 20000.0);
        seconds = std::min(seconds, 10.0);
        if (++soundsThisCall_ > kMaxSoundsPerCall)
            fail(line, "playSound() limit exceeded (256 per callback)");
        ++stats_.soundsPlayed; // counts the request even without host audio
        if (host_.audio == nullptr) return Value::num(0);
        auto key = std::make_tuple(static_cast<const AudioEngine*>(host_.audio),
                                   static_cast<int>(std::lround(freq)),
                                   static_cast<int>(std::lround(seconds * 1000.0)));
        auto it = state_.clipCache.find(key);
        int clipId;
        if (it != state_.clipCache.end()) {
            clipId = it->second;
        } else {
            clipId = host_.audio->addClip(
                makeTone(freq, seconds, host_.audio->sampleRate()));
            if (clipId < 0) return Value::num(0);
            state_.clipCache[key] = clipId;
        }
        return Value::num(host_.audio->play(clipId) >= 0 ? 1 : 0);
    }

    if (name == "sin") return Value::num(std::sin(num1("sin")));
    if (name == "cos") return Value::num(std::cos(num1("cos")));
    if (name == "tan") return Value::num(std::tan(num1("tan")));
    if (name == "sqrt") {
        double v = num1("sqrt");
        if (v < 0) fail(line, "sqrt() of a negative number");
        return Value::num(std::sqrt(v));
    }
    if (name == "abs") return Value::num(std::abs(num1("abs")));
    if (name == "floor") return Value::num(std::floor(num1("floor")));
    if (name == "ceil") return Value::num(std::ceil(num1("ceil")));
    if (name == "min") { auto [a, b] = num2("min"); return Value::num(std::min(a, b)); }
    if (name == "max") { auto [a, b] = num2("max"); return Value::num(std::max(a, b)); }
    if (name == "pow") { auto [a, b] = num2("pow"); return Value::num(std::pow(a, b)); }
    if (name == "atan2") { auto [y, x] = num2("atan2"); return Value::num(std::atan2(y, x)); }
    if (name == "clamp") {
        requireArgCount(name, args, 3, line);
        double v = argNumber(name, args[0], line);
        double lo = argNumber(name, args[1], line);
        double hi = argNumber(name, args[2], line);
        return Value::num(std::clamp(v, std::min(lo, hi), std::max(lo, hi)));
    }
    if (name == "lerp") {
        requireArgCount(name, args, 3, line);
        double a = argNumber(name, args[0], line);
        double b = argNumber(name, args[1], line);
        double t = argNumber(name, args[2], line);
        return Value::num(a + (b - a) * t);
    }
    if (name == "str") {
        requireArgCount(name, args, 1, line);
        return Value::string(stringify(args[0]));
    }
    if (name == "len") {
        requireArgCount(name, args, 1, line);
        if (args[0].type != Value::Type::String)
            fail(line, "len() expects a string, got " +
                       std::string(typeName(args[0].type)));
        return Value::num(static_cast<double>(args[0].str.size()));
    }
    if (name == "type") {
        requireArgCount(name, args, 1, line);
        return Value::string(typeName(args[0].type));
    }
    if (name == "rand") {
        requireArgCount(name, args, 0, line);
        return Value::num(nextRandom());
    }
    if (name == "randRange") {
        auto [a, b] = num2("randRange");
        return Value::num(a + nextRandom() * (b - a));
    }

    fail(line, "undefined function '" + name + "'");
}

// ---- ScriptSystem -------------------------------------------------------------
std::string formatError(const std::string& name, const ScriptError& error) {
    std::string text;
    if (!name.empty()) text += "[" + name + "] ";
    text += "line " + std::to_string(error.line) + ": " + error.message;
    return text;
}

// Fetch (creating/resetting as needed) the compiled state for a component.
// Changing `source` since the state was built resets everything so the new
// source recompiles and re-runs top-level/onStart on the next invocation.
std::shared_ptr<ScriptState> stateFor(ScriptComponent& comp, Entity entity) {
    auto state = std::static_pointer_cast<ScriptState>(comp.state);
    if (state != nullptr && state->source == comp.source) return state;
    state = std::make_shared<ScriptState>();
    state->source = comp.source;
    std::uint64_t seed = 0x9E3779B97F4A7C15ull ^
        (static_cast<std::uint64_t>(entity) + 1ull) * 0xBF58476D1CE4E5B9ull;
    state->rngState = seed != 0 ? seed : 0x9E3779B97F4A7C15ull;
    state->globals->vars["PI"] = Value::num(kPiD);
    state->globals->vars["TAU"] = Value::num(2.0 * kPiD);
    comp.state = state;
    comp.started = false;
    comp.failed = false;
    comp.lastError.clear();
    return state;
}

void compileIfNeeded(ScriptState& state) {
    if (state.compiled) return;
    if (state.source.size() > kMaxSourceBytes)
        fail(1, "script source too large (limit 1 MiB)");
    Parser parser(lex(state.source));
    state.program = parser.parseProgram();
    // Hoist top-level function declarations so order does not matter and
    // mutual recursion works; a later declaration replaces an earlier one.
    for (const auto& stmt : state.program) {
        if (stmt->kind != Stmt::Kind::FnDecl) continue;
        auto def = std::make_shared<FunctionDef>();
        def->name = stmt->name;
        def->params = stmt->params;
        def->body = stmt->body[0].get();
        def->line = stmt->line;
        state.functions[stmt->name] = std::move(def);
    }
    state.compiled = true;
}

void markFailed(Scene& scene, Entity entity, const std::string& name,
                const ScriptError& error) {
    // The script may have destroyed its own entity before erroring; then
    // there is no component left to mark.
    if (ScriptComponent* comp = scene.registry().get<ScriptComponent>(entity)) {
        comp->failed = true;
        comp->lastError = formatError(name, error);
    }
}

template <typename Body>
void runInvocation(Scene& scene, Entity entity, ScriptState& state,
                   const ScriptHost& host, ScriptStats& stats, int budget,
                   Body&& body) {
    Interpreter interp(scene, entity, state, host, stats, budget);
    try {
        body(interp);
    } catch (...) {
        stats.instructionsUsed += interp.instructionsUsed();
        throw;
    }
    stats.instructionsUsed += interp.instructionsUsed();
}

// Compile + top-level (once) + onStart (once). Returns false when the script
// is absent, already failed, errored, or destroyed itself while starting.
bool ensureStarted(Scene& scene, Entity entity, const ScriptHost& host,
                   ScriptStats& stats) {
    ScriptComponent* comp = scene.registry().get<ScriptComponent>(entity);
    if (comp == nullptr) return false;
    std::shared_ptr<ScriptState> state = stateFor(*comp, entity);
    if (comp->failed) return false;
    const int budget = comp->instructionBudget;
    const std::string name = comp->name;
    try {
        compileIfNeeded(*state);
        if (!state->topLevelDone) {
            runInvocation(scene, entity, *state, host, stats, budget,
                          [](Interpreter& interp) { interp.runTopLevel(); });
            state->topLevelDone = true;
        }
        comp = scene.registry().get<ScriptComponent>(entity);
        if (comp == nullptr) return false; // destroyed itself at top level
        if (!comp->started) {
            auto it = state->functions.find("onStart");
            if (it != state->functions.end()) {
                ++stats.callbacksRun;
                std::shared_ptr<FunctionDef> fn = it->second;
                runInvocation(scene, entity, *state, host, stats, budget,
                              [&](Interpreter& interp) {
                                  (void)interp.callFunction(fn, {}, fn->line);
                              });
            }
            comp = scene.registry().get<ScriptComponent>(entity);
            if (comp == nullptr) return false; // destroyed itself in onStart
            comp->started = true;
        }
        return true;
    } catch (const ScriptError& error) {
        ++stats.errors;
        markFailed(scene, entity, name, error);
        return false;
    }
}

enum class CallbackResult { NoCallback, Ok, Error, Gone };

CallbackResult invokeCallback(Scene& scene, Entity entity, const char* fnName,
                              std::vector<Value> args, const ScriptHost& host,
                              ScriptStats& stats) {
    ScriptComponent* comp = scene.registry().get<ScriptComponent>(entity);
    if (comp == nullptr) return CallbackResult::Gone;
    std::shared_ptr<ScriptState> state = stateFor(*comp, entity);
    auto it = state->functions.find(fnName);
    if (it == state->functions.end()) return CallbackResult::NoCallback;
    const int budget = comp->instructionBudget;
    const std::string name = comp->name;
    std::shared_ptr<FunctionDef> fn = it->second;
    ++stats.callbacksRun;
    try {
        runInvocation(scene, entity, *state, host, stats, budget,
                      [&](Interpreter& interp) {
                          (void)interp.callFunction(fn, std::move(args), fn->line);
                      });
        return CallbackResult::Ok;
    } catch (const ScriptError& error) {
        ++stats.errors;
        markFailed(scene, entity, name, error);
        return CallbackResult::Error;
    }
}

} // namespace

ScriptStats ScriptSystem::update(Scene& scene, const ScriptHost& host) {
    ScriptStats stats;
    // Snapshot + sort for deterministic ascending-entity processing. Scripts
    // may spawn/destroy entities while running; membership is re-checked
    // per entity, and newly spawned entities have no script component.
    std::vector<Entity> ids = scene.registry().entities();
    std::sort(ids.begin(), ids.end());
    for (Entity entity : ids) {
        ScriptComponent* comp = scene.registry().get<ScriptComponent>(entity);
        if (comp == nullptr) continue;
        (void)stateFor(*comp, entity); // source change clears a latched failure
        if (comp->failed) continue;
        ++stats.scriptsRun;
        if (!ensureStarted(scene, entity, host, stats)) continue;
        (void)invokeCallback(scene, entity, "onUpdate",
                             {Value::num(host.dt)}, host, stats);
    }
    lastStats_ = stats;
    return stats;
}

bool ScriptSystem::callCollision(Scene& scene, Entity self, Entity other,
                                 const ScriptHost& host) {
    ScriptStats stats;
    bool ok = false;
    ScriptComponent* comp = scene.registry().get<ScriptComponent>(self);
    if (comp != nullptr) {
        (void)stateFor(*comp, self);
        if (!comp->failed) {
            stats.scriptsRun = 1;
            if (ensureStarted(scene, self, host, stats)) {
                ok = invokeCallback(scene, self, "onCollision",
                                    {Value::num(other)}, host, stats) ==
                     CallbackResult::Ok;
            }
        }
    }
    lastStats_ = stats;
    return ok;
}

} // namespace engine
