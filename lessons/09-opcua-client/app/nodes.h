// The Nodes setting, and the overlay's text. No camera, GLib or open62541
// code in here, so the same file builds and tests on any computer.
//
// The Nodes setting lists the values to watch, separated by "|". Each entry
// is a label, "=", and the node's ID:
//
//   Level=ns=2;s=Tank/Level|Temp=ns=2;s=Tank/Temperature|Count=ns=2;s=Counter
//
// The separator is "|" and not ";", because a node ID has a ";" in it
// ("ns=2;s=Tank/Level"). The label is up to the first "=".
#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#define MAX_NODES 5

struct NodeSpec {
    std::string label;
    std::string id;
};

static inline std::string trim(const std::string& text) {
    const char* space = " \t\r\n";
    size_t first      = text.find_first_not_of(space);
    if (first == std::string::npos) {
        return "";
    }
    return text.substr(first, text.find_last_not_of(space) - first + 1);
}

// Parses the Nodes setting. Entries that are not "label=nodeid" are skipped,
// and described in problems. More than MAX_NODES entries are cut.
static inline std::vector<NodeSpec> parse_nodes(const std::string& setting, std::string& problems) {
    std::vector<NodeSpec> nodes;
    size_t start = 0;
    while (start <= setting.size()) {
        size_t end = setting.find('|', start);
        if (end == std::string::npos) {
            end = setting.size();
        }
        const std::string entry = trim(setting.substr(start, end - start));
        start                   = end + 1;
        if (entry.empty()) {
            continue;
        }
        const size_t equals = entry.find('=');
        const std::string label = equals == std::string::npos ? "" : trim(entry.substr(0, equals));
        const std::string id    = equals == std::string::npos ? "" : trim(entry.substr(equals + 1));
        if (label.empty() || id.empty()) {
            problems += "Skipped '" + entry + "': write each node as label=nodeid. ";
        } else if (nodes.size() >= MAX_NODES) {
            problems += "Skipped '" + label + "': at most " + std::to_string(MAX_NODES) + " nodes. ";
        } else {
            nodes.push_back({label, id});
        }
    }
    return nodes;
}

// A number for the text: a whole number has no decimals, anything else has one.
static inline std::string format_number(double value) {
    char text[32];
    if (std::fabs(value - std::round(value)) < 0.05) {
        snprintf(text, sizeof text, "%.0f", value);
    } else {
        snprintf(text, sizeof text, "%.1f", value);
    }
    return text;
}

// One part of the overlay's text. A value that is not Good shows "--": the
// text must never show a number the server said is not to be trusted.
static inline std::string format_reading(const std::string& label, bool good, double value) {
    return label + " " + (good ? format_number(value) : "--");
}
