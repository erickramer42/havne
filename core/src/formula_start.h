#ifndef ECUIO_FORMULA_START_H
#define ECUIO_FORMULA_START_H

constexpr bool ecuio_formula_start(const char* text)
{
    const char c = text[0];
    return c == '=' || c == '+' || c == '-' || c == '@' || c == '\t' ||
           c == '\r';
}

#endif
