// Turns register values into the overlay's text. No camera or GLib code in
// here, so the same file builds and tests on any computer.
//
// The format is plain text with placeholders {1} to {4}: {1} is the register
// at FirstRegister, {2} the next one, and so on. Each value is divided by its
// scale: 10 turns 253 into 25.3, 100 turns 1234 into 12.34, 1 leaves it alone.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

#define MAX_VALUES 4

// The highest placeholder the format uses, 0 if it uses none.
static inline int highest_placeholder(const std::string& format) {
    int highest = 0;
    for (size_t i = 0; i + 2 < format.size(); i++) {
        if (format[i] == '{' && format[i + 1] >= '1' && format[i + 1] <= '0' + MAX_VALUES && format[i + 2] == '}') {
            int n = format[i + 1] - '0';
            highest = n > highest ? n : highest;
        }
    }
    return highest;
}

// One value as text. A scale of 10, 100 or 1000 gives 1, 2 or 3 decimals,
// exactly; any other scale gives 2.
static inline std::string format_value(int raw, int scale) {
    if (scale < 1) {
        scale = 1;
    }
    int decimals = 0;
    int power    = 1;
    while (power < scale && decimals < 3) {
        power *= 10;
        decimals++;
    }
    char text[32];
    if (power == scale) {
        if (decimals == 0) {
            snprintf(text, sizeof text, "%d", raw);
        } else {
            snprintf(text, sizeof text, "%d.%0*d", raw / scale, decimals, raw % scale);
        }
    } else {
        snprintf(text, sizeof text, "%.2f", static_cast<double>(raw) / scale);
    }
    return text;
}

// Replaces {1} to {4} with the values; any other text stays as it is. A
// placeholder with no value (the PLC gave fewer registers) becomes "?".
static inline std::string format_text(const std::string& format, const uint16_t* values, int count,
                                      const int* scales) {
    std::string out;
    for (size_t i = 0; i < format.size(); i++) {
        if (i + 2 < format.size() && format[i] == '{' && format[i + 1] >= '1' && format[i + 1] <= '0' + MAX_VALUES &&
            format[i + 2] == '}') {
            int n = format[i + 1] - '1';
            out += n < count ? format_value(values[n], scales[n]) : "?";
            i += 2;
        } else {
            out += format[i];
        }
    }
    return out;
}
