#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <string>
#include <cctype>
#include <algorithm>
#include <cstdlib>

using namespace std;

enum TokenType {
    TOK_EOF, TOK_IDENT, TOK_NUMBER, TOK_STRING,
    TOK_ASSIGN, TOK_EQ, TOK_NEQ, TOK_LT, TOK_GT, TOK_LE, TOK_GE,
    TOK_PLUS, TOK_MINUS, TOK_MUL, TOK_DIV_REAL,
    TOK_SEMI, TOK_COLON, TOK_COMMA, TOK_DOT,
    TOK_LPAREN, TOK_RPAREN, TOK_LBRACKET, TOK_RBRACKET,
    TOK_DIRECTIVE
};

struct Token {
    TokenType type;
    string text;
    string upper;
    int line;
};

typedef vector<Token> TokenList;
typedef vector<string> StringList;

string toUpper(const string& s) {
    string res = s;
    for (size_t i = 0; i < res.size(); ++i) {
        unsigned char uc = (unsigned char)res[i];
        res[i] = (char)toupper(uc);
    }
    return res;
}
class Lexer {
    string src;
    size_t pos;
    int line;
public:
    Lexer(const string& source) : src(source), pos(0), line(1) {}

    TokenList tokenize() {
        TokenList tokens;
        while (pos < src.size()) {
            char c = src[pos];
            unsigned char uc = (unsigned char)c;

            if (c == '\n') { line++; pos++; continue; }
            if (isspace(uc)) { pos++; continue; }

            if (c == '/' && pos + 1 < src.size() && src[pos + 1] == '/') {
                while (pos < src.size() && src[pos] != '\n') pos++;
                continue;
            }

            if (c == '{') {
                pos++;
                bool isDir = (pos < src.size() && src[pos] == '$');
                string content;
                while (pos < src.size() && src[pos] != '}') {
                    if (src[pos] == '\n') line++;
                    content += src[pos++];
                }
                if (pos >= src.size()) {
                    cerr << "[Syntax Error] Line " << line << ": Unclosed '{' comment.\n";
                    exit(1);
                }
                pos++;
                if (isDir) {
                    Token t = {TOK_DIRECTIVE, content, toUpper(content), line};
                    tokens.push_back(t);
                }
                continue;
            }

            if (c == '(' && pos + 1 < src.size() && src[pos + 1] == '*') {
                pos += 2;
                while (pos + 1 < src.size() && !(src[pos] == '*' && src[pos + 1] == ')')) {
                    if (src[pos] == '\n') line++;
                    pos++;
                }
                if (pos + 1 >= src.size()) {
                    cerr << "[Syntax Error] Line " << line << ": Unclosed '(*' comment.\n";
                    exit(1);
                }
                pos += 2;
                continue;
            }

            if (c == '\'') {
                pos++;
                string strVal;
                while (pos < src.size()) {
                    if (src[pos] == '\'') {
                        if (pos + 1 < src.size() && src[pos + 1] == '\'') {
                            strVal += '\'';
                            pos += 2;
                        } else {
                            pos++;
                            break;
                        }
                    } else {
                        if (src[pos] == '\n') {
                            cerr << "[Syntax Error] Line " << line << ": Unterminated string literal.\n";
                            exit(1);
                        }
                        strVal += src[pos++];
                    }
                }
                Token t = {TOK_STRING, strVal, strVal, line};
                tokens.push_back(t);
                continue;
            }
            if (isalpha(uc) || c == '_') {
                string id;
                while (pos < src.size() && (isalnum((unsigned char)src[pos]) || src[pos] == '_')) {
                    id += src[pos++];
                }
                Token t = {TOK_IDENT, id, toUpper(id), line};
                tokens.push_back(t);
                continue;
            }

            if (isdigit(uc)) {
                string num;
                while (pos < src.size() && (isdigit((unsigned char)src[pos]) || src[pos] == '.')) {
                    if (src[pos] == '.' && pos + 1 < src.size() && src[pos + 1] == '.') break;
                    num += src[pos++];
                }
                Token t = {TOK_NUMBER, num, num, line};
                tokens.push_back(t);
                continue;
            }

            if (c == ':' && pos + 1 < src.size() && src[pos + 1] == '=') {
                Token t = {TOK_ASSIGN, ":=", ":=", line};
                tokens.push_back(t); pos += 2; continue;
            }
            if (c == '<' && pos + 1 < src.size() && src[pos + 1] == '>') {
                Token t = {TOK_NEQ, "<>", "<>", line};
                tokens.push_back(t); pos += 2; continue;
            }
            if (c == '<' && pos + 1 < src.size() && src[pos + 1] == '=') {
                Token t = {TOK_LE, "<=", "<=", line};
                tokens.push_back(t); pos += 2; continue;
            }
            if (c == '>' && pos + 1 < src.size() && src[pos + 1] == '=') {
                Token t = {TOK_GE, ">=", ">=", line};
                tokens.push_back(t); pos += 2; continue;
            }

            pos++;
            Token t = {TOK_EOF, string(1, c), string(1, c), line};
            switch (c) {
                case '=': t.type = TOK_EQ; break;
                case '<': t.type = TOK_LT; break;
                case '>': t.type = TOK_GT; break;
                case '+': t.type = TOK_PLUS; break;
                case '-': t.type = TOK_MINUS; break;
                case '*': t.type = TOK_MUL; break;
                case '/': t.type = TOK_DIV_REAL; break;
                case ';': t.type = TOK_SEMI; break;
                case ':': t.type = TOK_COLON; break;
                case ',': t.type = TOK_COMMA; break;
                case '.': t.type = TOK_DOT; break;
                case '(': t.type = TOK_LPAREN; break;
                case ')': t.type = TOK_RPAREN; break;
                case '[': t.type = TOK_LBRACKET; break;
                case ']': t.type = TOK_RBRACKET; break;
                default:
                    cerr << "[Lexical Error] Line " << line << ": Unexpected character '" << c << "'\n";
                    exit(1);
            }
            tokens.push_back(t);
        }
        Token eofTok = {TOK_EOF, "", "", line};
        tokens.push_back(eofTok);
        return tokens;
    }
};
class DelphiCompiler {
    TokenList tokens;
    size_t idx;
    stringstream outHeader;
    stringstream outBody;
    bool isGuiApp;
    StringList embeddedResources;

    Token& peek(int offset = 0) {
        if (idx + offset >= tokens.size()) return tokens.back();
        return tokens[idx + offset];
    }

    Token consume() {
        return tokens[idx++];
    }

    void error(const string& msg) {
        cerr << "[Delphi Compiler Error] Line " << peek().line << ": " << msg
             << " (found '" << peek().text << "')\n";
        exit(1);
    }

    void expect(TokenType type, const string& expectedDesc) {
        if (peek().type != type) error("Expected " + expectedDesc);
        consume();
    }

    void expectKeyword(const string& kw) {
        if (peek().type != TOK_IDENT || peek().upper != kw)
            error("Expected keyword '" + kw + "'");
        consume();
    }

    bool matchKeyword(const string& kw) {
        if (peek().type == TOK_IDENT && peek().upper == kw) {
            consume();
            return true;
        }
        return false;
    }

    string mapDelphiType(const string& dType) {
        string u = toUpper(dType);
        if (u == "INTEGER" || u == "LONGINT") return "int";
        if (u == "CARDINAL" || u == "DWORD" || u == "LONGWORD") return "unsigned int";
        if (u == "INT64") return "long long";
        if (u == "BYTE") return "unsigned char";
        if (u == "WORD") return "unsigned short";
        if (u == "SMALLINT") return "short";
        if (u == "BOOLEAN" || u == "BOOL") return "bool";
        if (u == "DOUBLE" || u == "EXTENDED" || u == "REAL") return "double";
        if (u == "SINGLE") return "float";
        if (u == "CHAR" || u == "ANSICHAR") return "char";
        if (u == "STRING" || u == "ANSISTRING") return "std::string";
        if (u == "POINTER") return "void*";
        if (u == "HWND") return "HWND";
        return dType;
    }

    string escapeCppString(const string& s) {
        string res = "\"";
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '\\') res += "\\\\";
            else if (s[i] == '"') res += "\\\"";
            else res += s[i];
        }
        res += "\"";
        return res;
    }
    string parseExpression() {
        string left = parseSimpleExpr();
        while (peek().type == TOK_EQ || peek().type == TOK_NEQ ||
               peek().type == TOK_LT || peek().type == TOK_GT ||
               peek().type == TOK_LE || peek().type == TOK_GE) {
            Token op = consume();
            string cppOp = op.text;
            if (op.type == TOK_EQ) cppOp = "==";
            else if (op.type == TOK_NEQ) cppOp = "!=";
            left = "(" + left + " " + cppOp + " " + parseSimpleExpr() + ")";
        }
        return left;
    }

    string parseSimpleExpr() {
        string left = parseTerm();
        while (peek().type == TOK_PLUS || peek().type == TOK_MINUS ||
               (peek().type == TOK_IDENT && (peek().upper == "OR" || peek().upper == "XOR"))) {
            Token op = consume();
            string cppOp = op.text;
            if (op.upper == "OR") cppOp = "||";
            else if (op.upper == "XOR") cppOp = "^";
            left = "(" + left + " " + cppOp + " " + parseTerm() + ")";
        }
        return left;
    }

    string parseTerm() {
        string left = parseFactor();
        while (peek().type == TOK_MUL || peek().type == TOK_DIV_REAL ||
               (peek().type == TOK_IDENT && (peek().upper == "DIV" || peek().upper == "MOD" || peek().upper == "AND"))) {
            Token op = consume();
            string cppOp = op.text;
            if (op.upper == "DIV") cppOp = "/";
            else if (op.upper == "MOD") cppOp = "%";
            else if (op.upper == "AND") cppOp = "&&";
            left = "(" + left + " " + cppOp + " " + parseFactor() + ")";
        }
        return left;
    }

    string parseFactor() {
        if (peek().type == TOK_NUMBER) return consume().text;
        if (peek().type == TOK_STRING) return "std::string(" + escapeCppString(consume().text) + ")";
        if (peek().type == TOK_MINUS) {
            consume();
            return "(-" + parseFactor() + ")";
        }
        if (peek().type == TOK_IDENT && peek().upper == "NOT") {
            consume();
            return "(!" + parseFactor() + ")";
        }
        if (peek().type == TOK_LPAREN) {
            consume();
            string e = parseExpression();
            expect(TOK_RPAREN, "')'");
            return "(" + e + ")";
        }
        if (peek().type == TOK_IDENT) {
            Token id = consume();
            if (id.upper == "TRUE") return "true";
            if (id.upper == "FALSE") return "false";
            if (id.upper == "NIL") return "NULL";

            if (peek().type == TOK_LPAREN) {
                consume();
                StringList args;
                if (peek().type != TOK_RPAREN) {
                    args.push_back(parseExpression());
                    while (peek().type == TOK_COMMA) {
                        consume();
                        args.push_back(parseExpression());
                    }
                }
                expect(TOK_RPAREN, "')'");
                if (id.upper == "INTTOSTR" && !args.empty()) return "_delphi_IntToStr(" + args[0] + ")";
                if (id.upper == "STRTOINT" && !args.empty()) return "_delphi_StrToInt(" + args[0] + ")";
                if (id.upper == "LENGTH" && !args.empty()) return "(int)(" + args[0] + ".length())";

                string call = id.text + "(";
                for (size_t i = 0; i < args.size(); ++i) {
                    if (i > 0) call += ", ";
                    call += args[i];
                }
                call += ")";
                return call;
            }
            return id.text;
        }
        error("Invalid expression");
        return "";
    }
    void parseDeclarations(stringstream& target, const string& indent) {
        while (peek().type == TOK_IDENT &&
               (peek().upper == "VAR" || peek().upper == "CONST" || peek().upper == "USES")) {
            if (matchKeyword("USES")) {
                while (peek().type == TOK_IDENT) {
                    string unit = consume().upper;
                    if (unit == "WINDOWS") isGuiApp = true;
                    if (peek().type == TOK_COMMA) consume();
                    else break;
                }
                expect(TOK_SEMI, "';' after uses clause");
            }
            else if (matchKeyword("CONST")) {
                while (peek().type == TOK_IDENT &&
                       peek().upper != "VAR" && peek().upper != "BEGIN" &&
                       peek().upper != "PROCEDURE" && peek().upper != "FUNCTION" && peek().upper != "CONST") {
                    string name = consume().text;
                    expect(TOK_EQ, "'=' in const declaration");
                    string val = parseExpression();
                    expect(TOK_SEMI, "';'");
                    target << indent << "const auto " << name << " = " << val << ";\n";
                }
            }
            else if (matchKeyword("VAR")) {
                while (peek().type == TOK_IDENT &&
                       peek().upper != "VAR" && peek().upper != "BEGIN" &&
                       peek().upper != "PROCEDURE" && peek().upper != "FUNCTION" && peek().upper != "CONST") {
                    StringList names;
                    names.push_back(consume().text);
                    while (peek().type == TOK_COMMA) {
                        consume();
                        if (peek().type != TOK_IDENT) error("Expected variable name");
                        names.push_back(consume().text);
                    }
                    expect(TOK_COLON, "':' in variable declaration");
                    if (peek().type != TOK_IDENT) error("Expected type name");
                    string cppType = mapDelphiType(consume().text);
                    expect(TOK_SEMI, "';'");

                    for (size_t i = 0; i < names.size(); ++i) {
                        target << indent << cppType << " " << names[i] << ";\n";
                    }
                }
            }
        }
    }

    void parseStatement(stringstream& target, const string& indent) {
        while (peek().type == TOK_DIRECTIVE) {
            handleDirective(consume());
        }

        if (peek().type == TOK_SEMI) {
            consume();
            return;
        }

        if (matchKeyword("BEGIN")) {
            target << indent << "{\n";
            while (!(peek().type == TOK_IDENT && peek().upper == "END")) {
                if (peek().type == TOK_EOF) error("Unexpected EOF, expected 'end'");
                parseStatement(target, indent + "    ");
                if (peek().type == TOK_SEMI) consume();
            }
            expectKeyword("END");
            target << indent << "}\n";
            return;
        }

        if (matchKeyword("IF")) {
            string cond = parseExpression();
            expectKeyword("THEN");
            target << indent << "if (" << cond << ")\n";
            parseStatement(target, indent + "    ");
            if (matchKeyword("ELSE")) {
                target << indent << "else\n";
                parseStatement(target, indent + "    ");
            }
            return;
        }

        if (matchKeyword("WHILE")) {
            string cond = parseExpression();
            expectKeyword("DO");
            target << indent << "while (" << cond << ")\n";
            parseStatement(target, indent + "    ");
            return;
        }

        if (matchKeyword("FOR")) {
            if (peek().type != TOK_IDENT) error("Expected loop variable");
            string varName = consume().text;
            expect(TOK_ASSIGN, "':='");
            string startVal = parseExpression();
            bool isDown = false;
            if (matchKeyword("TO")) isDown = false;
            else if (matchKeyword("DOWNTO")) isDown = true;
            else error("Expected 'to' or 'downto'");
            string endVal = parseExpression();
            expectKeyword("DO");

            if (!isDown) {
                target << indent << "for (" << varName << " = " << startVal << "; "
                       << varName << " <= " << endVal << "; ++" << varName << ")\n";
            } else {
                target << indent << "for (" << varName << " = " << startVal << "; "
                       << varName << " >= " << endVal << "; --" << varName << ")\n";
            }
            parseStatement(target, indent + "    ");
            return;
        }

        if (matchKeyword("REPEAT")) {
            target << indent << "do {\n";
            while (!(peek().type == TOK_IDENT && peek().upper == "UNTIL")) {
                if (peek().type == TOK_EOF) error("Expected 'until'");
                parseStatement(target, indent + "    ");
                if (peek().type == TOK_SEMI) consume();
            }
            expectKeyword("UNTIL");
            string cond = parseExpression();
            target << indent << "} while (!(" << cond << "));\n";
            return;
        }

        if (peek().type == TOK_IDENT) {
            Token id = consume();

            if (peek().type == TOK_ASSIGN) {
                consume();
                string expr = parseExpression();
                target << indent << id.text << " = " << expr << ";\n";
                return;
            }

            StringList args;
            if (peek().type == TOK_LPAREN) {
                consume();
                if (peek().type != TOK_RPAREN) {
                    args.push_back(parseExpression());
                    while (peek().type == TOK_COMMA) {
                        consume();
                        args.push_back(parseExpression());
                    }
                }
                expect(TOK_RPAREN, "')'");
            }

            if (id.upper == "WRITELN" || id.upper == "WRITE") {
                target << indent << "std::cout";
                for (size_t i = 0; i < args.size(); ++i) target << " << " << args[i];
                if (id.upper == "WRITELN") target << " << std::endl";
                target << ";\n";
                return;
            }
            if (id.upper == "READLN") {
                if (args.empty()) target << indent << "std::cin.get();\n";
                else target << indent << "std::cin >> " << args[0] << ";\n";
                return;
            }
            if (id.upper == "INC" && !args.empty()) {
                target << indent << args[0] << " += " << (args.size() > 1 ? args[1] : "1") << ";\n";
                return;
            }
            if (id.upper == "DEC" && !args.empty()) {
                target << indent << args[0] << " -= " << (args.size() > 1 ? args[1] : "1") << ";\n";
                return;
            }
            if (id.upper == "MESSAGEBOX" && args.size() >= 4) {
                target << indent << "MessageBoxA((HWND)(" << args[0] << "), (" << args[1]
                       << ").c_str(), (" << args[2] << ").c_str(), " << args[3] << ");\n";
                return;
            }
            if (id.upper == "HALT") {
                target << indent << "exit(" << (args.empty() ? "0" : args[0]) << ");\n";
                return;
            }

            target << indent << id.text << "(";
            for (size_t i = 0; i < args.size(); ++i) {
                if (i > 0) target << ", ";
                target << args[i];
            }
            target << ");\n";
            return;
        }

        error("Unexpected statement");
    }
    void parseSubprogram() {
        bool isFunc = matchKeyword("FUNCTION");
        if (!isFunc) expectKeyword("PROCEDURE");

        if (peek().type != TOK_IDENT) error("Expected procedure/function name");
        string name = consume().text;

        string paramsCpp = "";
        if (peek().type == TOK_LPAREN) {
            consume();
            bool firstParam = true;
            while (peek().type != TOK_RPAREN) {
                bool isVarParam = matchKeyword("VAR");
                StringList pNames;
                pNames.push_back(consume().text);
                while (peek().type == TOK_COMMA) {
                    consume();
                    pNames.push_back(consume().text);
                }
                expect(TOK_COLON, "':' in parameter list");
                string pType = mapDelphiType(consume().text);
                if (isVarParam) pType += "&";

                for (size_t i = 0; i < pNames.size(); ++i) {
                    if (!firstParam) paramsCpp += ", ";
                    paramsCpp += pType + " " + pNames[i];
                    firstParam = false;
                }
                if (peek().type == TOK_SEMI) consume();
                else break;
            }
            expect(TOK_RPAREN, "')'");
        }

        string retType = "void";
        if (isFunc) {
            expect(TOK_COLON, "':' and return type for function");
            retType = mapDelphiType(consume().text);
        }
        expect(TOK_SEMI, "';'");

        outBody << retType << " " << name << "(" << paramsCpp << ") {\n";
        if (isFunc) {
            outBody << "    " << retType << " Result = " << retType << "();\n";
        }
        parseDeclarations(outBody, "    ");
        expectKeyword("BEGIN");
        while (!(peek().type == TOK_IDENT && peek().upper == "END")) {
            parseStatement(outBody, "    ");
            if (peek().type == TOK_SEMI) consume();
        }
        expectKeyword("END");
        expect(TOK_SEMI, "';' after subprogram end");
        if (isFunc) {
            outBody << "    return Result;\n";
        }
        outBody << "}\n\n";
    }

    void handleDirective(const Token& tok) {
        if (tok.upper.find("$APPTYPE CONSOLE") != string::npos) isGuiApp = false;
        if (tok.upper.find("$APPTYPE GUI") != string::npos) isGuiApp = true;
        if (tok.upper.find("$R ") == 0) {
            string resFile = tok.text.substr(3);
            while (!resFile.empty() && isspace((unsigned char)resFile[0])) resFile.erase(0, 1);
            while (!resFile.empty() && isspace((unsigned char)resFile[resFile.size() - 1])) resFile.pop_back();
            if (!resFile.empty()) embeddedResources.push_back(resFile);
        }
    }

public:
    DelphiCompiler(const TokenList& toks) : tokens(toks), idx(0), isGuiApp(false) {}

    bool getIsGuiApp() const { return isGuiApp; }
    const StringList& getEmbeddedResources() const { return embeddedResources; }

    string compile() {
        while (peek().type == TOK_DIRECTIVE) handleDirective(consume());

        if (matchKeyword("PROGRAM")) {
            if (peek().type != TOK_IDENT) error("Expected program name");
            consume();
            expect(TOK_SEMI, "';'");
        } else {
            error("Delphi source must start with 'program <Name>;'");
        }

        while (peek().type == TOK_DIRECTIVE) handleDirective(consume());

        parseDeclarations(outBody, "");

        while (peek().type == TOK_IDENT && (peek().upper == "PROCEDURE" || peek().upper == "FUNCTION")) {
            parseSubprogram();
        }

        expectKeyword("BEGIN");
        outBody << "int main() {\n";
        while (!(peek().type == TOK_IDENT && peek().upper == "END")) {
            if (peek().type == TOK_EOF) error("Unexpected end of file before 'end.'");
            parseStatement(outBody, "    ");
            if (peek().type == TOK_SEMI) consume();
        }
        expectKeyword("END");
        expect(TOK_DOT, "'.' at the end of program");
        outBody << "    return 0;\n}\n";

        outHeader << "#include <iostream>\n";
        outHeader << "#include <string>\n";
        outHeader << "#include <sstream>\n";
        outHeader << "#include <cstdlib>\n";
        if (isGuiApp) outHeader << "#include <windows.h>\n";
        outHeader << "\nstd::string _delphi_IntToStr(int v) { std::stringstream ss; ss << v; return ss.str(); }\n";
        outHeader << "int _delphi_StrToInt(const std::string& s) { return std::atoi(s.c_str()); }\n\n";

        return outHeader.str() + outBody.str();
    }
};
bool endsWith(const string& str, const string& suffix) {
    if (str.size() < suffix.size()) return false;
    return toUpper(str.substr(str.size() - suffix.size())) == toUpper(suffix);
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        cout << "Delphi.exe - 32-bit Delphi Compiler & Resource Linker (TDM-GCC 4.8.1)\n";
        cout << "Usage: Delphi.exe <source.dpr|pas> [resource.rc|res] [any GCC/MinGW flags]\n";
        return 1;
    }

    string pasFile;
    string outputExe;
    StringList resourceFiles;
    StringList extraFlags;

    for (int i = 1; i < argc; ++i) {
        string arg = argv[i];
        if (arg == "-o" && i + 1 < argc) {
            outputExe = argv[++i];
        } else if (endsWith(arg, ".dpr") || endsWith(arg, ".pas")) {
            pasFile = arg;
        } else if (endsWith(arg, ".rc") || endsWith(arg, ".res")) {
            resourceFiles.push_back(arg);
        } else {
            extraFlags.push_back(arg);
        }
    }

    if (pasFile.empty()) {
        cerr << "[Error] No Delphi source file (.dpr or .pas) specified!\n";
        return 1;
    }

    ifstream inFile(pasFile.c_str());
    if (!inFile.is_open()) {
        cerr << "[Error] Cannot open file: " << pasFile << "\n";
        return 1;
    }

    stringstream buffer;
    buffer << inFile.rdbuf();
    inFile.close();

    cout << "[1/3] Scanning & checking Delphi syntax: " << pasFile << "...\n";
    Lexer lexer(buffer.str());
    TokenList tokens = lexer.tokenize();

    DelphiCompiler compiler(tokens);
    string cppCode = compiler.compile();
    cout << "[OK] Syntax check passed!\n";

    const StringList& dirRes = compiler.getEmbeddedResources();
    for (size_t i = 0; i < dirRes.size(); ++i) {
        resourceFiles.push_back(dirRes[i]);
    }

    string tempCpp = "_delphi_build_temp.cpp";
    ofstream outCpp(tempCpp.c_str());
    outCpp << cppCode;
    outCpp.close();

    if (outputExe.empty()) {
        size_t dotPos = pasFile.find_last_of('.');
        outputExe = (dotPos != string::npos ? pasFile.substr(0, dotPos) : pasFile) + ".exe";
    }

    StringList resObjFiles;
    if (!resourceFiles.empty()) {
        cout << "[2/3] Compiling resources (32-bit COFF)...\n";
        for (size_t i = 0; i < resourceFiles.size(); ++i) {
            string resSrc = resourceFiles[i];
            stringstream ssObj;
            ssObj << "_delphi_res_" << i << ".o";
            string resObj = ssObj.str();
            string windresCmd = "windres.exe --target=pe-i386 \"" + resSrc + "\" -o \"" + resObj + "\"";
            if (system(windresCmd.c_str()) != 0) {
                cerr << "[Error] Resource compilation failed for: " << resSrc << "\n";
                remove(tempCpp.c_str());
                return 1;
            }
            resObjFiles.push_back(resObj);
        }
    } else {
        cout << "[2/3] No external resources attached, skipping resource step.\n";
    }

    cout << "[3/3] Building 32-bit binary: " << outputExe << "...\n";
    string gccCmd = "g++.exe -m32 -std=c++11 \"" + tempCpp + "\"";

    for (size_t i = 0; i < resObjFiles.size(); ++i) {
        gccCmd += " \"" + resObjFiles[i] + "\"";
    }
    if (compiler.getIsGuiApp()) {
        gccCmd += " -mwindows";
    }
    for (size_t i = 0; i < extraFlags.size(); ++i) {
        gccCmd += " " + extraFlags[i];
    }
    gccCmd += " -o \"" + outputExe + "\"";

    int buildStatus = system(gccCmd.c_str());

    remove(tempCpp.c_str());
    for (size_t i = 0; i < resObjFiles.size(); ++i) {
        remove(resObjFiles[i].c_str());
    }

    if (buildStatus != 0) {
        cerr << "[Error] Backend GCC compilation failed!\n";
        return buildStatus;
    }

    cout << "[Success] Built 32-bit executable: " << outputExe << "\n";
    return 0;
}
