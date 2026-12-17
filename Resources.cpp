#include <iostream>
#include <string>
#include <vector>
#include <cstdlib>
#include <cctype>

using namespace std;

string toUpper(const string& s) {
    string res = s;
    for (size_t i = 0; i < res.size(); ++i)
        res[i] = static_cast<char>(toupper(static_cast<unsigned char>(res[i])));
    return res;
}

bool endsWith(const string& str, const string& suffix) {
    if (str.size() < suffix.size()) return false;
    return toUpper(str.substr(str.size() - suffix.size())) == toUpper(suffix);
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        cout << "Resources.exe - 32-bit Resource Compiler (TDM-GCC 4.8.1 pe-i386)\n";
        cout << "Usage: Resources.exe <input.rc|res> [-o output.res|o] [any windres flags]\n";
        return 1;
    }

    string inputFile;
    string outputFile;
    vector<string> flags;

    for (int i = 1; i < argc; ++i) {
        string arg = argv[i];
        if (arg == "-o" && i + 1 < argc) {
            outputFile = argv[++i];
        } else if (endsWith(arg, ".rc") || endsWith(arg, ".res")) {
            inputFile = arg;
        } else {
            flags.push_back(arg);
        }
    }

    if (inputFile.empty()) {
        cerr << "[Resources Error] No .rc or .res input file specified.\n";
        return 1;
    }

    if (outputFile.empty()) {
        size_t dot = inputFile.find_last_of('.');
        outputFile = (dot != string::npos ? inputFile.substr(0, dot) : inputFile) + ".res";
    }

    // Определяем выходной формат по расширению (-O res или -O coff)
    string outFormat = endsWith(outputFile, ".o") || endsWith(outputFile, ".obj") ? "coff" : "res";

    string cmd = "windres.exe --target=pe-i386 -O " + outFormat + " \"" + inputFile + "\" -o \"" + outputFile + "\"";
    for (size_t i = 0; i < flags.size(); ++i) {
        cmd += " " + flags[i];
    }

    cout << "[Resources] Compiling 32-bit resource: " << inputFile << " -> " << outputFile << "\n";
    int res = system(cmd.c_str());
    if (res != 0) {
        cerr << "[Resources Error] Failed with exit code " << res << "\n";
        return res;
    }

    cout << "[Resources] Done.\n";
    return 0;
}