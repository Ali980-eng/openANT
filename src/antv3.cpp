/**
 * @file antv3.cpp
 * @brief Single-file interpreter for the ANT v3 register language.
 *
 * Runtime state is held by Runtime: R1-R8 are 8-bit, R9-R16 16-bit,
 * R17-R32 32-bit, R33-R64 64-bit, I1-I8 hold memory addresses, and memory is
 * byte-addressed. Register writes wrap to the register width; memory writes
 * keep the low byte. Programs are one statement per line and run with
 * `--run <file>` or in `--cli` mode.
 *
 * The implementation is organized into four layers:
 * - Runtime owns register, memory, label, and program-counter state.
 * - Expression evaluates integer expressions using operator precedence.
 * - Source helpers decode literals and locate comments and branch boundaries.
 * - Statement execution applies assignments, calls, and control flow.
 */
#include "cformat/structure.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
using Value = std::uint64_t;

/**
 * @brief Mutable virtual-machine state and operations used by the interpreter.
 *
 * The memory vector is expanded only when addressed. `pc` indexes source
 * lines, while `jump` tells the run loop that execution selected another line.
 */
struct Runtime
{
    std::array<Value, 65> registers{};
    std::array<std::size_t, 9> indices{};
    std::vector<std::uint8_t> memory;
    std::vector<std::string> lines;
    std::vector<std::string> labels;
    std::size_t pc = 0;
    bool jump = false;
    bool running = true;
    int exit_code = 0;
    bool in_block_comment = false;

    static constexpr std::size_t max_memory = 1U << 20;

    /**
     * @brief Grow memory to include an address, initializing new bytes to zero.
     * @throws std::runtime_error if the address is outside the 1 MiB limit.
     */
    void ensure_memory(std::size_t address)
    {
        if (address >= max_memory)
            throw std::runtime_error("memory address exceeds the 1 MiB limit");
        if (memory.size() <= address)
            memory.resize(address + 1, 0);
    }

    static std::string lower(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return text;
    }

    /**
     * @brief Read an R or I register, validating its name and number.
     * @param name Case-insensitive register identifier.
     */
    Value get_register(const std::string& name) const
    {
        const std::string key = lower(name);
        if (key.size() < 2)
            throw std::runtime_error("invalid register '" + name + "'");
        const char kind = key[0];
        std::size_t number = 0;
        for (std::size_t i = 1; i < key.size(); ++i)
        {
            if (!std::isdigit(static_cast<unsigned char>(key[i])))
                throw std::runtime_error("invalid register '" + name + "'");
            number = number * 10 + static_cast<std::size_t>(key[i] - '0');
        }
        if (kind == 'r' && number >= 1 && number <= 64)
            return registers[number];
        if (kind == 'i' && number >= 1 && number <= 8)
            return indices[number];
        throw std::runtime_error("unknown register '" + name + "'");
    }

    /**
     * @brief Write an R or I register, applying its width/address constraints.
     * @param name Case-insensitive register identifier.
     * @param value Unsigned value to store.
     */
    void set_register(const std::string& name, Value value)
    {
        const std::string key = lower(name);
        if (key.size() < 2)
            throw std::runtime_error("invalid register '" + name + "'");
        std::size_t number = 0;
        for (std::size_t i = 1; i < key.size(); ++i)
        {
            if (!std::isdigit(static_cast<unsigned char>(key[i])))
                throw std::runtime_error("invalid register '" + name + "'");
            number = number * 10 + static_cast<std::size_t>(key[i] - '0');
        }
        if (key[0] == 'r' && number >= 1 && number <= 64)
        {
            const unsigned width = number <= 8 ? 8 : number <= 16 ? 16 : number <= 32 ? 32 : 64;
            registers[number] = width == 64 ? value : value & ((Value{1} << width) - 1);
            return;
        }
        if (key[0] == 'i' && number >= 1 && number <= 8)
        {
            if (value >= max_memory)
                throw std::runtime_error("index register address exceeds the memory limit");
            indices[number] = static_cast<std::size_t>(value);
            return;
        }
        throw std::runtime_error("unknown register '" + name + "'");
    }

    Value eval(const std::string& expression);
    void assign(const std::string& target, Value value);
    void execute(const std::string& raw_line);
    void execute_inline(const std::string& text);
    void run();
};

/**
 * @brief Recursive-precedence expression parser.
 *
 * Exponentiation is right-associative; the remaining binary operators
 * associate left-to-right. The parser reads a single expression and reports
 * trailing or malformed text rather than silently ignoring it.
 */
struct Expression
{
    Runtime& runtime;
    const std::string& text;
    std::size_t pos = 0;

    void spaces()
    {
        while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos])))
            ++pos;
    }

    bool take(const std::string& token)
    {
        spaces();
        if (text.compare(pos, token.size(), token) != 0)
            return false;
        pos += token.size();
        return true;
    }

    /**
     * @brief Return the binding strength for a binary operator.
     * @param op Operator token.
     * @return Precedence value, or zero when `op` is not a binary operator.
     */
    static int precedence(const std::string& op)
    {
        if (op == "||") return 1;
        if (op == "&&") return 2;
        if (op == "|") return 3;
        if (op == "^" || op == "`") return 4;
        if (op == "&") return 5;
        if (op == "==" || op == "!=") return 6;
        if (op == "<" || op == ">" || op == "<=" || op == ">=") return 7;
        if (op == "<<" || op == ">>") return 8;
        if (op == "+" || op == "-") return 9;
        if (op == "*" || op == "/" || op == "%") return 10;
        return 0;
    }

    static Value power(Value base, Value exponent)
    {
        Value result = 1;
        while (exponent != 0)
        {
            if ((exponent & 1) != 0)
            {
                if (base != 0 && result > std::numeric_limits<Value>::max() / base)
                    throw std::runtime_error("integer exponentiation overflow");
                result *= base;
            }
            exponent >>= 1;
            if (exponent != 0)
            {
                if (base != 0 && base > std::numeric_limits<Value>::max() / base)
                    throw std::runtime_error("integer exponentiation overflow");
                base *= base;
            }
        }
        return result;
    }

    std::string operation()
    {
        spaces();
        static const char* operators[] = {
            "||", "&&", "==", "!=", "<=", ">=", "<<", ">>",
            "+", "-", "*", "/", "%", "^", "`", "&", "|", "<", ">"
        };
        for (const char* op : operators)
        {
            const std::string candidate(op);
            if (text.compare(pos, candidate.size(), candidate) == 0)
                return candidate;
        }
        return {};
    }

    Value primary()
    {
        spaces();
        if (pos >= text.size())
            throw std::runtime_error("expected a value");
        if (take("("))
        {
            const Value value = binary(1);
            if (!take(")"))
                throw std::runtime_error("missing ')' in expression");
            return value;
        }
        if (take("["))
        {
            const std::size_t start = pos;
            int depth = 1;
            while (pos < text.size() && depth != 0)
            {
                if (text[pos] == '[') ++depth;
                else if (text[pos] == ']') --depth;
                if (depth != 0) ++pos;
            }
            if (depth != 0)
                throw std::runtime_error("missing ']' in memory expression");
            const Value address = runtime.eval(text.substr(start, pos - start));
            ++pos;
            if (address >= Runtime::max_memory)
                throw std::runtime_error("memory address exceeds the 1 MiB limit");
            runtime.ensure_memory(static_cast<std::size_t>(address));
            Value value = runtime.memory[static_cast<std::size_t>(address)];
            spaces();
            if (pos < text.size() && text[pos] == '.')
            {
                ++pos;
                const std::size_t bit = number();
                if (bit > 7)
                    throw std::runtime_error("memory bit index must be between 0 and 7");
                value = (value >> bit) & 1;
            }
            return value;
        }
        if (text[pos] == '\'')
        {
            ++pos;
            if (pos >= text.size())
                throw std::runtime_error("incomplete character literal");
            unsigned char ch = static_cast<unsigned char>(text[pos++]);
            if (ch == '\\')
            {
                if (pos >= text.size())
                    throw std::runtime_error("incomplete character escape");
                ch = static_cast<unsigned char>(text[pos++]);
                switch (ch)
                {
                    case 'n': ch = '\n'; break;
                    case 't': ch = '\t'; break;
                    case 'r': ch = '\r'; break;
                    case 'b': ch = '\b'; break;
                    case 'f': ch = '\f'; break;
                    case 'v': ch = '\v'; break;
                    case '0': ch = '\0'; break;
                    default: break;
                }
            }
            if (pos >= text.size() || text[pos++] != '\'')
                throw std::runtime_error("character literal must contain one character");
            return ch;
        }
        if (std::isdigit(static_cast<unsigned char>(text[pos])))
            return number();
        if (std::isalpha(static_cast<unsigned char>(text[pos])) || text[pos] == '_')
        {
            const std::size_t start = pos++;
            while (pos < text.size() &&
                (std::isalnum(static_cast<unsigned char>(text[pos])) || text[pos] == '_'))
                ++pos;
            Value value = runtime.get_register(text.substr(start, pos - start));
            spaces();
            if (pos < text.size() && text[pos] == '.')
            {
                ++pos;
                const std::size_t bit = number();
                if (bit > 63)
                    throw std::runtime_error("register bit index must be between 0 and 63");
                value = (value >> bit) & 1;
            }
            return value;
        }
        throw std::runtime_error(std::string("unexpected character '") + text[pos] + "' in expression");
    }

    Value number()
    {
        spaces();
        const std::size_t start = pos;
        int base = 10;
        if (pos + 2 <= text.size() && text[pos] == '0' &&
            (text[pos + 1] == 'x' || text[pos + 1] == 'X'))
        {
            pos += 2;
            base = 16;
        }
        const std::size_t digits = pos;
        Value value = 0;
        while (pos < text.size())
        {
            const unsigned char ch = static_cast<unsigned char>(text[pos]);
            int digit = -1;
            if (std::isdigit(ch)) digit = ch - '0';
            else if (base == 16 && std::tolower(ch) >= 'a' && std::tolower(ch) <= 'f')
                digit = std::tolower(ch) - 'a' + 10;
            if (digit < 0 || digit >= base)
                break;
            if (value > (std::numeric_limits<Value>::max() - static_cast<Value>(digit)) /
                    static_cast<Value>(base))
                throw std::runtime_error("integer literal is too large");
            value = value * static_cast<Value>(base) + static_cast<Value>(digit);
            ++pos;
        }
        if (pos == digits)
            throw std::runtime_error("invalid number at position " + std::to_string(start));
        return value;
    }

    Value unary()
    {
        if (take("+")) return unary();
        if (take("-")) return Value{0} - unary();
        if (take("!")) return !unary();
        if (take("~")) return ~unary();
        return primary();
    }

    Value binary(int min_precedence)
    {
        Value left = unary();
        while (true)
        {
            const std::size_t saved = pos;
            const std::string op = operation();
            const int prec = precedence(op);
            if (prec < min_precedence)
            {
                pos = saved;
                break;
            }
            pos += op.size();
            const Value right = binary(op == "^" ? prec : prec + 1);
            if (op == "+") left += right;
            else if (op == "-") left -= right;
            else if (op == "*") left *= right;
            else if (op == "/")
            {
                if (right == 0) throw std::runtime_error("division by zero");
                left /= right;
            }
            else if (op == "%")
            {
                if (right == 0) throw std::runtime_error("remainder by zero");
                left %= right;
            }
            else if (op == "^")
            {
                left = power(left, right);
            }
            else if (op == "&") left &= right;
            else if (op == "|") left |= right;
            else if (op == "`") left ^= right;
            else if (op == "&&") left = (left != 0 && right != 0);
            else if (op == "||") left = (left != 0 || right != 0);
            else if (op == "<<")
            {
                if (right >= 64) throw std::runtime_error("shift amount must be below 64");
                left <<= right;
            }
            else if (op == ">>")
            {
                if (right >= 64) throw std::runtime_error("shift amount must be below 64");
                left >>= right;
            }
            else if (op == "==") left = (left == right);
            else if (op == "!=") left = (left != right);
            else if (op == "<") left = (left < right);
            else if (op == ">") left = (left > right);
            else if (op == "<=") left = (left <= right);
            else if (op == ">=") left = (left >= right);
        }
        return left;
    }
};

/**
 * @brief Parse and evaluate one complete expression.
 * @param expression Source expression.
 * @throws std::runtime_error for invalid syntax or invalid arithmetic.
 */
Value Runtime::eval(const std::string& expression)
{
    Expression parser{*this, expression};
    const Value value = parser.binary(1);
    parser.spaces();
    if (parser.pos != expression.size())
        throw std::runtime_error("unexpected text in expression: '" + expression.substr(parser.pos) + "'");
    return value;
}

/**
 * @brief Store a value in a register, memory byte, or selected bit.
 * @param raw_target Source spelling of the assignment destination.
 * @param value Value to store; destinations apply their own width limits.
 */
void Runtime::assign(const std::string& raw_target, Value value)
{
    std::string target = raw_target;
    target.erase(std::remove_if(target.begin(), target.end(),
        [](unsigned char ch) { return std::isspace(ch); }), target.end());
    if (target.empty())
        throw std::runtime_error("missing assignment target");

    std::size_t bit = std::string::npos;
    const std::size_t dot = target.rfind('.');
    if (dot != std::string::npos)
    {
        const Value parsed_bit = eval(target.substr(dot + 1));
        if (parsed_bit > 63)
            throw std::runtime_error("bit index must be between 0 and 63");
        bit = static_cast<std::size_t>(parsed_bit);
        target.erase(dot);
    }

    if (target.front() == '[' && target.back() == ']')
    {
        const Value address = eval(target.substr(1, target.size() - 2));
        if (address >= max_memory)
            throw std::runtime_error("memory address exceeds the 1 MiB limit");
        ensure_memory(static_cast<std::size_t>(address));
        std::uint8_t& cell = memory[static_cast<std::size_t>(address)];
        if (bit == std::string::npos)
            cell = static_cast<std::uint8_t>(value);
        else
        {
            if (bit > 7) throw std::runtime_error("memory bit index must be between 0 and 7");
            cell = static_cast<std::uint8_t>((cell & ~(1U << bit)) | ((value & 1U) << bit));
        }
        return;
    }

    const std::string name = lower(target);
    if (name.size() > 1 && name[0] == 'i')
    {
        if (bit != std::string::npos)
            throw std::runtime_error("index registers do not support bit assignment");
        set_register(name, value);
        return;
    }
    if (name.size() < 2 || name[0] != 'r')
        throw std::runtime_error("assignment target must be a register or memory location");
    const std::size_t reg = static_cast<std::size_t>(eval(name.substr(1)));
    if (reg < 1 || reg > 64)
        throw std::runtime_error("register number must be between 1 and 64");
    if (bit == std::string::npos)
        set_register("r" + std::to_string(reg), value);
    else
    {
        const unsigned width = reg <= 8 ? 8 : reg <= 16 ? 16 : reg <= 32 ? 32 : 64;
        if (bit >= width) throw std::runtime_error("bit index is outside the register width");
        const Value current = registers[reg];
        set_register("r" + std::to_string(reg),
            (current & ~(Value{1} << bit)) | ((value & 1) << bit));
    }
}

std::string trim(std::string text)
{
    const auto not_space = [](unsigned char ch) { return !std::isspace(ch); };
    const auto first = std::find_if(text.begin(), text.end(), not_space);
    const auto last = std::find_if(text.rbegin(), text.rend(), not_space).base();
    return first < last ? std::string(first, last) : std::string();
}

/**
 * @brief Split comma-separated arguments without splitting nested expressions.
 * @param text Argument-list contents, excluding the surrounding parentheses.
 */
std::vector<std::string> split_arguments(const std::string& text)
{
    std::vector<std::string> args;
    std::size_t start = 0;
    int depth = 0;
    char quote = 0;
    bool escape = false;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const char ch = text[i];
        if (quote)
        {
            if (escape) escape = false;
            else if (ch == '\\') escape = true;
            else if (ch == quote) quote = 0;
        }
        else if (ch == '"' || ch == '\'') quote = ch;
        else if (ch == '(' || ch == '[' || ch == '{') ++depth;
        else if (ch == ')' || ch == ']' || ch == '}') --depth;
        else if (ch == ',' && depth == 0)
        {
            args.push_back(trim(text.substr(start, i - start)));
            start = i + 1;
        }
    }
    if (start < text.size() || !trim(text).empty())
        args.push_back(trim(text.substr(start)));
    return args;
}

/**
 * @brief Decode a double-quoted string and its supported backslash escapes.
 * @param text Complete quoted string literal.
 * @return Decoded bytes in a standard string.
 */
std::string decode_string(const std::string& text)
{
    if (text.size() < 2 || text.front() != '"' || text.back() != '"')
        throw std::runtime_error("expected a quoted string");
    std::string result;
    for (std::size_t i = 1; i + 1 < text.size(); ++i)
    {
        char ch = text[i];
        if (ch == '\\' && i + 2 < text.size())
        {
            ch = text[++i];
            switch (ch)
            {
                case 'n': result += '\n'; break;
                case 't': result += '\t'; break;
                case 'r': result += '\r'; break;
                case 'b': result += '\b'; break;
                case 'f': result += '\f'; break;
                case 'v': result += '\v'; break;
                case '0': result += '\0'; break;
                default: result += ch; break;
            }
        }
        else result += ch;
    }
    return result;
}

/**
 * @brief Find a delimiter outside quotes and nested (), [], or {} groups.
 * @param text Source fragment to scan.
 * @param needle Delimiter character.
 * @param start First position to inspect.
 * @return Delimiter position, or std::string::npos when absent.
 */
std::size_t find_top_level(const std::string& text, char needle, std::size_t start = 0)
{
    int depth = 0;
    char quote = 0;
    bool escape = false;
    for (std::size_t i = start; i < text.size(); ++i)
    {
        const char ch = text[i];
        if (quote)
        {
            if (escape) escape = false;
            else if (ch == '\\') escape = true;
            else if (ch == quote) quote = 0;
            continue;
        }
        if (ch == '"' || ch == '\'') quote = ch;
        else if (ch == '(' || ch == '[' || ch == '{') ++depth;
        else if (ch == ')' || ch == ']' || ch == '}') --depth;
        else if (ch == needle && depth == 0) return i;
    }
    return std::string::npos;
}

std::size_t find_conditional_else(const std::string& text)
{
    int depth = 0;
    int nested_conditions = 0;
    char quote = 0;
    bool escape = false;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const char ch = text[i];
        if (quote)
        {
            if (escape) escape = false;
            else if (ch == '\\') escape = true;
            else if (ch == quote) quote = 0;
            continue;
        }
        if (ch == '"' || ch == '\'') quote = ch;
        else if (ch == '(' || ch == '[' || ch == '{') ++depth;
        else if (ch == ')' || ch == ']' || ch == '}') --depth;
        else if (depth == 0 && ch == '?') ++nested_conditions;
        else if (depth == 0 && ch == ':')
        {
            if (nested_conditions == 0) return i;
            --nested_conditions;
        }
    }
    return std::string::npos;
}

/**
 * @brief Remove paired `$...$` comments while preserving quoted literals.
 * @param text A single source line.
 * @return The line with comment spans removed.
 */
std::string remove_dollar_comments(const std::string& text)
{
    std::string result;
    char quote = 0;
    bool escape = false;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const char ch = text[i];
        if (quote)
        {
            result += ch;
            if (escape) escape = false;
            else if (ch == '\\') escape = true;
            else if (ch == quote) quote = 0;
        }
        else if (ch == '"' || ch == '\'')
        {
            quote = ch;
            result += ch;
        }
        else if (ch == '$')
        {
            const std::size_t end = text.find('$', i + 1);
            if (end == std::string::npos) break;
            i = end;
        }
        else result += ch;
    }
    return result;
}

/**
 * @brief Execute an inline branch or transfer control to its named label.
 * @param text Selected branch source.
 */
void Runtime::execute_inline(const std::string& text)
{
    const std::string code = trim(text);
    if (code.empty()) return;
    if (code.front() == '(' && code.back() == ')')
    {
        const std::string label = lower(trim(code.substr(1, code.size() - 2)));
        for (std::size_t i = 0; i < labels.size(); ++i)
        {
            if (labels[i] == label)
            {
                pc = i;
                jump = true;
                return;
            }
        }
        throw std::runtime_error("unknown label '" + label + "'");
    }
    if (std::all_of(code.begin(), code.end(), [](unsigned char ch)
        { return std::isalnum(ch) || ch == '_'; }))
    {
        const std::string label = lower(code);
        for (std::size_t i = 0; i < labels.size(); ++i)
        {
            if (labels[i] == label)
            {
                pc = i;
                jump = true;
                return;
            }
        }
    }
    execute(code);
}

/**
 * @brief Parse and execute one ANT statement.
 * @param raw_line Statement text, excluding source comments.
 */
void Runtime::execute(const std::string& raw_line)
{
    std::string line = trim(raw_line);
    if (line.empty()) return;

    // A branch is kept inline so its delimiters can be matched without
    // changing the program counter unless the selected branch requests a jump.
    if (line[0] == '?')
    {
        const std::size_t tilde = find_top_level(line, '~', 1);
        if (tilde == std::string::npos)
            throw std::runtime_error("conditional is missing '~'");
        const std::string condition = trim(line.substr(1, tilde - 1));
        const std::string rest = line.substr(tilde + 1);
        std::size_t colon = find_conditional_else(rest);
        const std::string yes = colon == std::string::npos ? rest : rest.substr(0, colon);
        const std::string no = colon == std::string::npos ? "" : rest.substr(colon + 1);
        execute_inline(eval(condition) ? yes : no);
        return;
    }

    if (line[0] == '@')
    {
        const std::size_t open = line.find('(');
        const std::size_t close = line.rfind(')');
        if (open == std::string::npos || close != line.size() - 1 || close < open)
            throw std::runtime_error("ANT call must use @name(arguments)");
        const std::string name = lower(trim(line.substr(1, open - 1)));
        const auto args = split_arguments(line.substr(open + 1, close - open - 1));
        if (name == "print" || name == "println")
        {
            for (const auto& arg : args)
            {
                if (arg.empty()) continue;
                if (arg.front() == '"')
                    std::cout << decode_string(arg);
                else
                    std::cout << eval(arg);
            }
            if (name == "println") std::cout << newLine;
            return;
        }
        if (name == "input")
        {
            if (args.size() != 1) throw std::runtime_error("@input expects one destination");
            Value value = 0;
            if (!(std::cin >> value)) throw std::runtime_error("failed to read numeric input");
            assign(args[0], value);
            return;
        }
        if (name == "exit")
        {
            if (args.size() > 1) throw std::runtime_error("@exit expects zero or one argument");
            if (!args.empty()) exit_code = static_cast<int>(eval(args[0]));
            running = false;
            return;
        }
        if (name == "clear")
        {
            if (!args.empty() && eval(args[0]) == 0) return;
            registers.fill(0);
            indices.fill(0);
            memory.clear();
            return;
        }
        if (name == "jump" || name == "jump_if" || name == "jump_else_if" ||
            name == "jump_else" || name == "jump_if_else" || name == "loop")
        {
            const auto jump_to = [this](const std::string& raw_label)
            {
                const std::string label = lower(trim(raw_label));
                for (std::size_t i = 0; i < labels.size(); ++i)
                    if (labels[i] == label) { pc = i; jump = true; return; }
                throw std::runtime_error("unknown label '" + label + "'");
            };
            if (name == "jump" || name == "jump_else")
            {
                if (args.size() != 1) throw std::runtime_error("@" + name + " expects one label");
                jump_to(args[0]);
                return;
            }
            if (name == "jump_if" || name == "jump_else_if")
            {
                if (args.size() != 2) throw std::runtime_error("@" + name + " expects a condition and label");
                if (eval(args[0]) != 0) jump_to(args[1]);
                return;
            }
            if (args.size() != 3)
                throw std::runtime_error("@" + name + " expects a condition and two labels");
            jump_to(eval(args[0]) != 0 ? args[1] : args[2]);
            return;
        }
        throw std::runtime_error("unknown ANT call '@" + name + "'");
    }

    if (line.front() == '(' && line.back() == ')')
    {
        execute_inline(line);
        return;
    }

    if (line.front() == '{' && line.back() == '}')
    {
        const std::string body = trim(line.substr(1, line.size() - 2));
        const std::size_t tilde = find_top_level(body, '~');
        const std::size_t colon = find_top_level(body, ':');
        if (tilde == std::string::npos || colon == std::string::npos || colon < tilde)
            throw std::runtime_error("loop block syntax is {condition ~ (label) : (label)}");
        execute_inline(eval(body.substr(0, tilde)) ? body.substr(tilde + 1, colon - tilde - 1)
                                                   : body.substr(colon + 1));
        return;
    }

    if (line.front() == '!')
    {
        const std::size_t space = line.find_first_of(" \t");
        const std::string kind = lower(line.substr(1, space == std::string::npos ? space : space - 1));
        const std::string message = space == std::string::npos ? "" : trim(line.substr(space + 1));
        if (kind == "warning") std::cerr << "warning: " << message << newLine;
        else if (kind == "error") throw std::runtime_error(message);
        else throw std::runtime_error("expected !warning or !error");
        return;
    }

    static const std::vector<std::string> assignments = {
        "<<=", ">>=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "`=", "^=", "~=", "="
    };
    for (const auto& op : assignments)
    {
        const std::size_t at = find_top_level(line, op[0]);
        if (at == std::string::npos || line.compare(at, op.size(), op) != 0) continue;
        const std::string target = trim(line.substr(0, at));
        const std::string rhs = trim(line.substr(at + op.size()));
        if (target.empty() || rhs.empty())
            throw std::runtime_error("assignment requires a target and a value");
        Value value = 0;
        if (rhs.size() >= 2 && rhs.front() == '"' && rhs.back() == '"')
        {
            const std::string string = decode_string(rhs);
            Value address = 0;
            if (target.front() == '[' && target.back() == ']')
                address = eval(target.substr(1, target.size() - 2));
            else
                address = get_register(target);
            if (address + string.size() > max_memory)
                throw std::runtime_error("string exceeds the memory limit");
            for (unsigned char ch : string)
            {
                ensure_memory(static_cast<std::size_t>(address));
                memory[static_cast<std::size_t>(address++)] = ch;
            }
            if (target.size() > 1 && (target[0] == 'i' || target[0] == 'I'))
                set_register(target, address);
            return;
        }
        if (rhs.size() >= 2 && rhs.front() == '{' && rhs.back() == '}')
        {
            const auto values = split_arguments(rhs.substr(1, rhs.size() - 2));
            Value address = target.front() == '[' && target.back() == ']'
                ? eval(target.substr(1, target.size() - 2)) : get_register(target);
            for (const auto& item : values)
            {
                if (item.size() >= 2 && item.front() == '"' && item.back() == '"')
                {
                    for (unsigned char ch : decode_string(item))
                    {
                        if (address >= max_memory) throw std::runtime_error("array exceeds the memory limit");
                        ensure_memory(static_cast<std::size_t>(address));
                        memory[static_cast<std::size_t>(address++)] = ch;
                    }
                }
                else
                {
                    if (address >= max_memory) throw std::runtime_error("array exceeds the memory limit");
                    ensure_memory(static_cast<std::size_t>(address));
                    memory[static_cast<std::size_t>(address++)] = static_cast<std::uint8_t>(eval(item));
                }
            }
            if (target.size() > 1 && (target[0] == 'i' || target[0] == 'I'))
                set_register(target, address);
            return;
        }
        value = eval(rhs);
        if (op != "=")
        {
            const Value current = eval(target);
            if (op == "+=") value = current + value;
            else if (op == "-=") value = current - value;
            else if (op == "*=") value = current * value;
            else if (op == "/=") { if (!value) throw std::runtime_error("division by zero"); value = current / value; }
            else if (op == "%=") { if (!value) throw std::runtime_error("remainder by zero"); value = current % value; }
            else if (op == "&=") value = current & value;
            else if (op == "|=") value = current | value;
            else if (op == "`=") value = current ^ value;
            else if (op == "^=")
                value = Expression::power(current, value);
            else if (op == "~=") value = ~value;
            else if (op == "<<=") { if (value >= 64) throw std::runtime_error("invalid shift amount"); value = current << value; }
            else if (op == ">>=") { if (value >= 64) throw std::runtime_error("invalid shift amount"); value = current >> value; }
        }
        assign(target, value);
        return;
    }

    if (line.size() > 2 && (line.back() == '+' || line.back() == '-') &&
        line[line.size() - 2] == line.back())
    {
        const std::string target = trim(line.substr(0, line.size() - 2));
        const Value current = eval(target);
        assign(target, line.back() == '+' ? current + 1 : current - 1);
        return;
    }
    if (line.size() > 2 && (line[0] == '+' || line[0] == '-') && line[1] == line[0])
    {
        const std::string target = trim(line.substr(2));
        const Value current = eval(target);
        assign(target, line[0] == '+' ? current + 1 : current - 1);
        return;
    }
    if (line.back() == ',')
        throw std::runtime_error("comma bit instruction is not supported without a destination operand");
    throw std::runtime_error("unrecognized statement '" + line + "'");
}

/**
 * @brief Index labels, then execute source lines until completion or `@exit`.
 * @throws std::runtime_error with the source line when execution fails.
 */
void Runtime::run()
{
    // Resolve every label before execution so forward and backward jumps work.
    labels.resize(lines.size());
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        std::string line = trim(lines[i]);
        const std::size_t colon = find_top_level(line, ':');
        const std::string candidate = colon == std::string::npos ? "" : trim(line.substr(0, colon));
        const bool valid_label = !candidate.empty() &&
            (std::isalpha(static_cast<unsigned char>(candidate.front())) || candidate.front() == '_') &&
            std::all_of(candidate.begin(), candidate.end(), [](unsigned char ch)
                { return std::isalnum(ch) || ch == '_'; });
        if (valid_label)
        {
            labels[i] = lower(candidate);
            line = trim(line.substr(colon + 1));
            lines[i] = line;
        }
    }
    pc = 0;
    std::size_t steps = 0;
    while (pc < lines.size() && running)
    {
        if (++steps > 10000000)
            throw std::runtime_error("execution stopped after 10,000,000 instructions");
        const std::size_t current = pc;
        jump = false;
        try
        {
            std::string line = remove_dollar_comments(lines[current]);
            if (in_block_comment)
            {
                const std::size_t end = line.find("*;");
                if (end == std::string::npos) { ++pc; continue; }
                line.erase(0, end + 2);
                in_block_comment = false;
            }
            const std::size_t block_start = line.find(";*");
            if (block_start != std::string::npos)
            {
                const std::size_t block_end = line.find("*;", block_start + 2);
                if (block_end == std::string::npos)
                {
                    line.erase(block_start);
                    in_block_comment = true;
                }
                else line.erase(block_start, block_end + 2 - block_start);
            }
            const std::size_t comment = find_top_level(line, ';');
            if (comment != std::string::npos) line.erase(comment);
            if (!line.empty() && line.front() != '$') execute(line);
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error("line " + std::to_string(current + 1) + ": " + error.what());
        }
        if (!jump) ++pc;
    }
}
}

/**
 * @brief Command-line entry point for running a file or starting the REPL.
 */
main_command
{
    Runtime runtime;
    const std::string mode = argc > 1 ? argv[1] : "--cli";
    if (mode == "--run")
    {
        if (argc < 3)
        {
            std::cerr << "Usage: antv3 --run <file>" << newLine;
            return 1;
        }
        std::ifstream input(argv[2]);
        if (!input)
        {
            std::cerr << "Could not open file: " << argv[2] << newLine;
            return 1;
        }
        std::string line;
        while (std::getline(input, line)) runtime.lines.push_back(line);
    }
    else if (mode == "--cli")
    {
        std::string line;
        while (runtime.running)
        {
            std::cout << "antv3> " << std::flush;
            if (!std::getline(std::cin, line) || line == "exit") break;
            if (line == "clear")
            {
                runtime.registers.fill(0);
                runtime.indices.fill(0);
                runtime.memory.clear();
                continue;
            }
            try { runtime.execute(line); }
            catch (const std::exception& error) { std::cerr << "error: " << error.what() << newLine; }
        }
        return runtime.exit_code;
    }
    else
    {
        std::cerr << "Unknown command: " << mode << newLine;
        return 1;
    }

    try { runtime.run(); }
    catch (const std::exception& error)
    {
        std::cerr << "error: " << error.what() << newLine;
        return 1;
    }
    return runtime.exit_code;
}
