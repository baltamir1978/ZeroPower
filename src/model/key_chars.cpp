/*
 * SPDX-License-Identifier: MIT
 */

#include "key_chars.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>

#include <linux/input-event-codes.h>

namespace power {
namespace {

// Letras y números tal cual (en minúscula).
std::uint32_t plain_char(std::uint16_t code) {
    static constexpr struct {
        std::uint16_t code;
        char ch;
    } kChars[] = {
        {KEY_A, 'a'}, {KEY_B, 'b'}, {KEY_C, 'c'}, {KEY_D, 'd'}, {KEY_E, 'e'}, {KEY_F, 'f'},
        {KEY_G, 'g'}, {KEY_H, 'h'}, {KEY_I, 'i'}, {KEY_J, 'j'}, {KEY_K, 'k'}, {KEY_L, 'l'},
        {KEY_M, 'm'}, {KEY_N, 'n'}, {KEY_O, 'o'}, {KEY_P, 'p'}, {KEY_Q, 'q'}, {KEY_R, 'r'},
        {KEY_S, 's'}, {KEY_T, 't'}, {KEY_U, 'u'}, {KEY_V, 'v'}, {KEY_W, 'w'}, {KEY_X, 'x'},
        {KEY_Y, 'y'}, {KEY_Z, 'z'}, {KEY_0, '0'}, {KEY_1, '1'}, {KEY_2, '2'}, {KEY_3, '3'},
        {KEY_4, '4'}, {KEY_5, '5'}, {KEY_6, '6'}, {KEY_7, '7'}, {KEY_8, '8'}, {KEY_9, '9'},
        {KEY_MINUS, '-'}, {KEY_EQUAL, '='}, {KEY_COMMA, ','}, {KEY_DOT, '.'},
        // El teclado del Cardputer (tca8418) no tiene KEY_MINUS/KEY_EQUAL: su - y su + son
        // los del teclado numérico.
        {KEY_KPMINUS, '-'}, {KEY_KPPLUS, '+'},
    };
    for (const auto& entry : kChars) {
        if (entry.code == code) {
            return static_cast<std::uint32_t>(entry.ch);
        }
    }
    return 0;
}

// Teclado de PC (EE. UU.): lo que dan los números y signos con Shift, y los signos que
// plain_char no trae.
std::uint32_t us_symbol(std::uint16_t code, bool shift) {
    static constexpr struct {
        std::uint16_t code;
        char plain;
        char shifted;
    } kSymbols[] = {
        {KEY_1, '1', '!'},         {KEY_2, '2', '@'},          {KEY_3, '3', '#'},
        {KEY_4, '4', '$'},         {KEY_5, '5', '%'},          {KEY_6, '6', '^'},
        {KEY_7, '7', '&'},         {KEY_8, '8', '*'},          {KEY_9, '9', '('},
        {KEY_0, '0', ')'},         {KEY_MINUS, '-', '_'},      {KEY_EQUAL, '=', '+'},
        {KEY_LEFTBRACE, '[', '{'}, {KEY_RIGHTBRACE, ']', '}'}, {KEY_SEMICOLON, ';', ':'},
        {KEY_APOSTROPHE, '\'', '"'}, {KEY_GRAVE, '`', '~'},    {KEY_BACKSLASH, '\\', '|'},
        {KEY_COMMA, ',', '<'},     {KEY_DOT, '.', '>'},        {KEY_SLASH, '/', '?'},
        {KEY_KPASTERISK, '*', '*'}, {KEY_KPSLASH, '/', '/'},   {KEY_KPDOT, '.', '.'},
    };
    for (const auto& entry : kSymbols) {
        if (entry.code == code) {
            return static_cast<std::uint32_t>(shift ? entry.shifted : entry.plain);
        }
    }
    return 0;
}

std::uint32_t keysym_char(const std::string& name) {
    static constexpr struct {
        const char* name;
        char ch;
    } kNames[] = {
        {"exclam", '!'},      {"at", '@'},           {"numbersign", '#'},  {"dollar", '$'},
        {"percent", '%'},     {"asciicircum", '^'},  {"ampersand", '&'},   {"asterisk", '*'},
        {"parenleft", '('},   {"parenright", ')'},   {"asciitilde", '~'},  {"grave", '`'},
        {"underscore", '_'},  {"minus", '-'},        {"plus", '+'},        {"equal", '='},
        {"bracketleft", '['}, {"bracketright", ']'}, {"braceleft", '{'},   {"braceright", '}'},
        {"semicolon", ';'},   {"colon", ':'},        {"apostrophe", '\''}, {"quotedbl", '"'},
        {"less", '<'},        {"greater", '>'},      {"backslash", '\\'},  {"bar", '|'},
        {"comma", ','},       {"period", '.'},       {"slash", '/'},       {"question", '?'},
    };
    for (const auto& entry : kNames) {
        if (name == entry.name) {
            return static_cast<std::uint32_t>(entry.ch);
        }
    }
    return 0;
}

} // namespace

SymbolTable cardputer_symbols_from(const std::string& keymap_text) {
    SymbolTable t{};
    bool loaded = false;
    std::istringstream in(keymap_text);
    std::string line;
    while (std::getline(in, line)) {
        unsigned code = 0;
        char name[48] = {};
        if (std::sscanf(line.c_str(), " keycode %u = %47s", &code, name) == 2 && code < kKeyCodes) {
            if (const std::uint32_t ch = keysym_char(name)) {
                t[code] = ch;
                loaded = true;
            }
        }
    }
    if (!loaded) {
        static constexpr struct {
            std::uint16_t code;
            char ch;
        } kDefault[] = {
            {26, '!'}, {27, '@'}, {39, '#'}, {40, '$'},  {41, '%'}, {43, '^'}, {51, '&'},
            {52, '*'}, {53, '('}, {94, ')'}, {55, '~'},  {69, '`'}, {70, '_'}, {71, '-'},
            {72, '+'}, {73, '='}, {74, '['}, {75, ']'},  {76, '{'}, {77, '}'}, {79, ';'},
            {80, ':'}, {81, '\''}, {82, '"'}, {83, '<'}, {85, '>'}, {86, '\\'}, {89, '|'},
            {90, ','}, {91, '.'}, {92, '/'}, {93, '?'},
        };
        for (const auto& entry : kDefault) {
            t[entry.code] = static_cast<std::uint32_t>(entry.ch);
        }
    }
    return t;
}

const SymbolTable& cardputer_symbols() {
    static const SymbolTable table = [] {
        std::ifstream in(kCardputerKeymap);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        return cardputer_symbols_from(text);
    }();
    return table;
}

std::uint32_t key_char(std::uint16_t code, bool shift, bool cardputer, const SymbolTable& symbols) {
    if (cardputer && code < kKeyCodes) {
        if (const std::uint32_t ch = symbols[code]) {
            return ch;
        }
    }
    if (const std::uint32_t ch = plain_char(code)) {
        if (shift && ch >= 'a' && ch <= 'z') {
            return ch - 'a' + 'A';
        }
        if (!cardputer && shift) {
            if (const std::uint32_t sym = us_symbol(code, true)) {
                return sym;
            }
        }
        return ch;
    }
    if (!cardputer) {
        if (const std::uint32_t sym = us_symbol(code, shift)) {
            return sym;
        }
    }
    if (code == KEY_SPACE) {
        return ' ';
    }
    return 0;
}

} // namespace power
