#include <cstdint>
#include <stack>
#include <fstream>
#include <sstream>
#include <iostream>
#include <algorithm>
#include <string>
#include <vector>
#include <map>

#include "cformat/structure.h"
#include "cformat/types.h"
#include "etl/index.hpp"

namespace ant
{
    ocf::vec<ocf::str> command_history; // command history container
    ocf::vec<ocf::u8> ds; // main memory container
    std::stack<ocf::u8> ss; // main stack memory container
    size_t command_counter = 0;
    size_t ptr = 0;
    etl::index return_index = 0;
    // Target line of a pending `j label`. While it is invalid, no jump is pending.
    etl::index jump_index = [] { etl::index i; i.unvalidate(); return i; }();
    bool is_loop = false;

    // ---- program / jump state ----------------------------------------
    std::map<ocf::str, etl::index> labels;     // label name -> line index in command_history
    inline bool jump_pending() { return jump_index.valid(); }
    const size_t max_cells = 1 << 24;          // safety cap for `[n]`

    // Helper function to ensure memory capacity before accessing memory[ptr]
    void ensure_memory_capacity(size_t index)
    {
        while (ds.size() <= index)
            ds.push_back(0);
    }

    // ---- small parsing helpers ----------------------------------------
    inline bool is_digit(char c) { return c >= '0' && c <= '9'; }
    inline bool is_ident(char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || is_digit(c);
    }
    inline char peek(const ocf::str& s, size_t i) { return i < s.size() ? s[i] : '\0'; }

    // Parses up to 3 digits starting at s[i]. On return `i` points at the first
    // character that was NOT consumed.
    ocf::u8 parse_u8(const ocf::str& s, size_t& i)
    {
        size_t v = 0;
        int len = 3;
        while (i < s.size() && is_digit(s[i]) && len > 0)
        {
            v = v * 10 + (size_t)(s[i] - '0');
            i++;
            len--;
        }
        if (v > 255)
        {
            std::cout << "warning: value exceeds ocf::u8 range (0-255). Value will be truncated.\n";
            v = 255;
        }
        return (ocf::u8)v;
    }

    inline bool is_literal_start(char c) { return c == '"' || c == '$' || c == '\''; }

    // Returns the index of the LAST character of the literal that starts at s[i]
    // ("string", $comment$ or 'c'), so scanners never look inside literals.
    size_t skip_literal(const ocf::str& s, size_t i)
    {
        const char c = s[i];
        if (c == '"')
        {
            i++;
            while (i < s.size() && s[i] != '"')
            {
                if (s[i] == '\\') i++;
                i++;
            }
            return i;
        }
        if (c == '$')
        {
            i++;
            while (i < s.size() && s[i] != '$') i++;
            return i;
        }
        // character literal: 'x'  or  '\x'
        size_t k = i + 1;
        if (peek(s, k) == '\\') k++;
        k++;
        return (peek(s, k) == '\'') ? k : k - 1;
    }

    // Finds the ':' that belongs to the current `?` (nested `?` consume their own ':').
    size_t find_else(const ocf::str& s)
    {
        int nested = 0;
        for (size_t i = 0; i < s.size(); i++)
        {
            if (is_literal_start(s[i])) { i = skip_literal(s, i); continue; }
            if (s[i] == '?') nested++;
            else if (s[i] == ':')
            {
                if (nested == 0) return i;
                nested--;
            }
        }
        return ocf::str::npos;
    }

    // Condition syntax (spaces ignored):
    //   (empty)   value != 0          !      value == 0
    //   ==N  =N   !=N   <N   >N   <=N   >=N
    // Prefix with `s` to test the top of the stack instead of the current cell.
    bool eval_condition(const ocf::str& raw, bool& ok)
    {
        ok = true;
        ocf::str t;
        for (char ch : raw)
            if (ch != ' ' && ch != '\t' && ch != '\r') t += ch;

        size_t p = 0;
        int v = 0;
        if (peek(t, p) == 's')
        {
            p++;
            if (ss.empty()) std::cout << "warning: stack is empty, condition uses 0.\n";
            else v = ss.top();
        }
        else v = ds[ptr];

        ocf::str op;
        while (p < t.size() && ocf::str("=!<>").find(t[p]) != ocf::str::npos)
            op += t[p++];

        if (op.empty() && p == t.size()) return v != 0;
        if (op == "!" && p == t.size()) return v == 0;

        if (!is_digit(peek(t, p))) { ok = false; }
        int n = 0;
        while (is_digit(peek(t, p))) { n = n * 10 + (t[p] - '0'); p++; }
        if (p != t.size()) ok = false;

        if (ok)
        {
            if (op == "==" || op == "=") return v == n;
            if (op == "!=") return v != n;
            if (op == "<")  return v <  n;
            if (op == ">")  return v >  n;
            if (op == "<=") return v <= n;
            if (op == ">=") return v >= n;
        }
        ok = false;
        std::cout << "warning: invalid condition '" << raw << "'.\n";
        return false;
    }

    // A label is `:name` at the start of a line.
    void register_label(const ocf::str& line, size_t line_no)
    {
        size_t i = 0;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) i++;
        if (peek(line, i) != ':') return;
        i++;
        ocf::str name;
        while (is_ident(peek(line, i))) name += line[i++];
        if (name.empty()) return;
        if (labels.count(name))
            std::cout << "warning: label '" << name << "' redefined.\n";
        labels[name] = line_no;
    }
}

#if defined(_WIN32) || defined(_WIN64)
    #define HOST_CALL(value) (void)(value)
#else 
    #define HOST_CALL(value) (void)(value)
#endif

// Executes ONE line. Stops early if a jump was requested (`j label`).
void antlang_run_line(const ocf::str& command)
{
    const size_t len = command.length();
    for (size_t i = 0; i < len; i++)
    {
        if (ant::jump_pending()) return;
        // Ensure memory is allocated for current pointer position
        ant::ensure_memory_capacity(ant::ptr);
        const char c = command[i];

        switch (c)
        {
        case '>':
            ant::ptr++;
            ant::ensure_memory_capacity(ant::ptr);
            break;
        case '<':
            if (ant::ptr == 0) std::cout << "warning: can't decrement the data pointer by one.\n";
            else ant::ptr--;
            break;
        case '+':
            if (ant::ds[ant::ptr] == 255)
                std::cout << "warning: can't increment the value at the current memory cell above 255.\n";
            else ant::ds[ant::ptr]++;
            break;
        case '-':
            if (ant::ds[ant::ptr] == 0)
                std::cout << "warning: can't decrement the value at the current memory cell below zero.\n";
            else ant::ds[ant::ptr]--;
            break;
        case '.':
            if (ant::peek(command, i + 1) == 's')
            {
                i++;
                if (ant::ss.empty()) std::cout << "warning: stack is empty.\n";
                else std::cout << (char)ant::ss.top();
            }
            else std::cout << (char)ant::ds[ant::ptr];
            break;
        case ',':
            if (ant::peek(command, i + 1) == 's')
            {
                i++;
                ant::ss.push(0);
                std::cin >> ant::ss.top();
            }
            else std::cin >> ant::ds[ant::ptr];
            break;
        case '!':
            ant::ds[ant::ptr] = !ant::ds[ant::ptr];
            break;
        case ';':
            return; // ignore the rest of the line
        case ':': // label definition `:name` (no-op at run time)
            i++;
            while (ant::is_ident(ant::peek(command, i))) i++;
            i--;
            break;
        case ' ': case '\t': case '\r':
            break;
        case '&':
        {
            i++;
            ocf::u8 v = ant::parse_u8(command, i);
            i--;
            ant::ds[ant::ptr] &= v;
            break;
        }
        case '|':
        {
            i++;
            ocf::u8 v = ant::parse_u8(command, i);
            i--;
            ant::ds[ant::ptr] |= v;
            break;
        }
        case '=':
        {
            i++;
            ocf::u8 v = ant::parse_u8(command, i);
            i--;
            ant::ds[ant::ptr] = v;
            break;
        }
        case '%':
            std::cout
            << "data segment size: "
            << ant::ds.size() << char_new_line
            << "stack segment size: "
            << ant::ss.size() << char_new_line
            << "current pointer position: "
            << ant::ptr << char_new_line;
            break;
        case '$': // comment, syntax: $comment$
            i = ant::skip_literal(command, i);
            break;
        case '`': // push to the stack segment. syntax: `128`
        {
            i++;
            ocf::u8 v = ant::parse_u8(command, i);
            if (ant::peek(command, i) != '`') i--; // no closing backtick
            ant::ss.push(v);
            break;
        }
        case '@': // pop from the stack segment
            if (ant::ss.empty()) std::cout << "warning: can't pop, the stack is empty.\n";
            else ant::ss.pop();
            break;
        case '*': // print as number
        {
            unsigned value;
            if (ant::peek(command, i + 1) == 's')
            {
                i++;
                if (ant::ss.empty())
                {
                    std::cout << "warning: stack is empty.\n";
                    break;
                }
                value = ant::ss.top();
            }
            else value = ant::ds[ant::ptr];
            std::cout << value;
            break;
        }
        case '[': // set pointer to a specific memory location. syntax: [128]
        {
            i++;
            size_t v = 0;
            while (i < len && ant::is_digit(command[i]))
            {
                if (v <= ant::max_cells) v = v * 10 + (size_t)(command[i] - '0');
                i++;
            }
            if (v > ant::max_cells)
            {
                std::cout << "warning: pointer position too large, clamped.\n";
                v = ant::max_cells;
            }
            if (ant::peek(command, i) != ']') i--; // no closing bracket
            ant::ptr = v;
            ant::ensure_memory_capacity(ant::ptr);
            break;
        }
        case '#':
        {
            i++;
            size_t v = 0;
            while (i < len && ant::is_digit(command[i]))
            {
                v = v * 10 + (size_t)(command[i] - '0');
                i++;
            }
            i--;
            HOST_CALL(v);
            break;
        }
        case '\'': // character literal: 'a'  '\n'
        {
            i++;
            if (i >= len) break;
            char v = command[i];
            if (v == '\\' && i + 1 < len)
            {
                i++;
                switch (command[i])
                {
                    case 'n': v = '\n'; break;
                    case 't': v = '\t'; break;
                    case 'r': v = '\r'; break;
                    case '0': v = '\0'; break;
                    default:  v = command[i]; break; // \\  \'  or unknown escape
                }
            }
            ant::ds[ant::ptr] = (ocf::u8)v;
            if (ant::peek(command, i + 1) == '\'') i++; // skip closing quote
            break;
        }
        case '\"': // string literal, written from the current cell onward
        {
            i++;
            ocf::str temp;
            while (i < len && command[i] != '\"')
            {
                if (command[i] == '\\' && i + 1 < len)
                {
                    i++;
                    switch (command[i])
                    {
                        case 'n': temp += '\n'; break;
                        case 't': temp += '\t'; break;
                        case 'r': temp += '\r'; break;
                        case '0': temp += '\0'; break;
                        default:  temp += command[i]; break;
                    }
                }
                else temp += command[i];
                i++;
            }
            // Allocate memory range for the entire string length
            ant::ensure_memory_capacity(ant::ptr + temp.size());
            for (char ch : temp)
            {
                ant::ds[ant::ptr] = (ocf::u8)ch;
                ant::ptr++;
            }
            // Current ptr stays at the end of inserted string
            break;
        }
        case '?': // conditional:  ? condition ~ instruction : else instruction
        {
            const ocf::str rest = command.substr(i + 1);
            const size_t tilde = rest.find('~');
            if (tilde == ocf::str::npos)
            {
                std::cout << "warning: '?' without '~'.\n";
                return;
            }
            bool ok = true;
            const bool cond = ant::eval_condition(rest.substr(0, tilde), ok);
            if (!ok) return;

            const ocf::str after = rest.substr(tilde + 1);
            const size_t e = ant::find_else(after);
            ocf::str branch;
            if (cond) branch = after.substr(0, e);                       // e == npos -> whole text
            else if (e != ocf::str::npos) branch = after.substr(e + 1);

            antlang_run_line(branch); // the branch may itself contain `?` or `j`
            return;                   // the whole line belonged to the conditional
        }
        case 'j': // jump:  j label
        {
            i++;
            while (i < len && (command[i] == ' ' || command[i] == '\t')) i++;
            ocf::str name;
            while (ant::is_ident(ant::peek(command, i))) name += command[i++];
            if (name.empty())
            {
                std::cout << "warning: 'j' needs a label name.\n";
                return;
            }
            auto it = ant::labels.find(name);
            if (it == ant::labels.end())
            {
                std::cout << "warning: unknown label '" << name << "'.\n";
                return;
            }
            ant::jump_index.make_valid(it->second.get());
            return;
        }
        default:
            if (ant::is_digit(c))
                ant::ds[ant::ptr] = (ocf::u8)(c - '0');
            break;
        }
    }
}

// Kept for compatibility with the old entry point.
void antlang_execute_command(const ocf::str& command)
{
    antlang_run_line(command);
}

// Runs the loaded program starting at line `pc`, following jumps.
void antlang_run_program(size_t pc)
{
    while (pc < ant::command_history.size())
    {
        antlang_run_line(ant::command_history[pc]);
        if (ant::jump_pending())
        {
            pc = ant::jump_index.get();
            ant::jump_index.unvalidate();
        }
        else pc++;
    }
}

main_command
{ // Main command equal to main(int argc, char* argv[])
    ocf::str initCommand = argc > 1 ? argv[1] : "--cli";
    // .\ant --cli <- will call the command line interface
    // .\ant --run <file> <- will run the file
    if(initCommand == "--cli") {
        while (true)
        {
            ocf::str command;
            std::cout << "ant[" << ant::command_counter << "] $ ";
            // Use getline to allow spaces within strings (e.g. "Hello World")
            if(!std::getline(std::cin, command))
                break;
            if(command == "clear")
            {
                ant::ds.clear();
                ant::ss = std::stack<ocf::u8>();
                ant::ptr = 0; // Reset pointer position
                goto clear_label;
            }
            if(command == "exit") return 0;
            if(command == "ccc") // clear command counter
            {
                ant::command_counter = 0;
                goto ccc_label;
            }
            ant::command_history.push_back(command);
            ant::register_label(command, ant::command_history.size() - 1);
            antlang_run_program(ant::command_history.size() - 1);
        clear_label:
            ant::command_counter++;
        ccc_label:
            command.clear();
        }
    }
    else if(initCommand == "--run") {
        if (argc < 3) {
            std::cerr << "Usage: ant --run <file>\n";
            return 1;
        }

        std::ifstream file(argv[2]);
        if (!file.is_open()) {
            std::cerr << "Could not open file: " << argv[2] << "\n";
            return 1;
        }

        // Load the whole file first so labels can be jumped to (forward or backward).
        ocf::str line;
        while (std::getline(file, line)) {
            ant::command_history.push_back(line);
            ant::register_label(line, ant::command_history.size() - 1);
        }
        antlang_run_program(0);
        ant::command_counter = ant::command_history.size();
    }
    else {
        std::cerr << "Unknown command: " << initCommand << "\n";
        return 1;
    }

    return 0;
}