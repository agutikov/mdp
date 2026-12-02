#include "summary.h"

#include <cmath>
#include <cstdio>

namespace {

std::string json_string(const std::string& s)
{
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out + "\"";
}

std::string number(double v)
{
    if (!std::isfinite(v)) {
        v = 0;
    }
    char buf[40];
    snprintf(buf, sizeof(buf), "%.9g", v);
    return buf;
}

std::string text(uint64_t v)
{
    return std::to_string(v);
}
std::string text(double v)
{
    return number(v);
}
std::string text(bool v)
{
    return v ? "true" : "false";
}
std::string text(const std::string& v)
{
    return v;
}

std::string json_value(uint64_t v)
{
    return std::to_string(v);
}
std::string json_value(double v)
{
    return number(v);
}
std::string json_value(bool v)
{
    return v ? "true" : "false";
}
std::string json_value(const std::string& v)
{
    return json_string(v);
}

std::string csv_cell(const std::string& s)
{
    if (s.find_first_of(",\"\n") == std::string::npos) {
        return s;
    }
    std::string out = "\"";
    for (char c : s) {
        out += c;
        if (c == '"') {
            out += '"';
        }
    }
    return out + "\"";
}

} // namespace

std::string summary_to_json(const summary& s, const std::vector<source_row>& sources, const std::string& stats_json)
{
    std::string out = "{";
#define X(name, type, desc) out += json_string(#name) + ":" + json_value(s.name) + ",";
    MDP_PEER_SUMMARY_FIELDS(X)
#undef X
    out += "\"sources\":[";
    bool first = true;
    for (const auto& r : sources) {
        out += first ? "" : ",";
        first = false;
        out += "{\"src\":" + std::to_string(r.src) + ",\"stream\":" + json_string(r.stream) +
               ",\"received\":" + std::to_string(r.received) + ",\"bytes\":" + std::to_string(r.bytes) +
               ",\"duplicates\":" + std::to_string(r.duplicates) + ",\"missing\":" + std::to_string(r.missing) +
               ",\"announced\":" + std::to_string(r.announced) + ",\"ended\":" + (r.ended ? "true" : "false") +
               ",\"digest\":" + json_string(r.digest) + "}";
    }
    out += "],\"stats\":" + stats_json + "}";
    return out;
}

std::string summary_csv_header()
{
    std::string out;
#define X(name, type, desc) out += (out.empty() ? "" : ","), out += #name;
    MDP_PEER_SUMMARY_FIELDS(X)
#undef X
    return out;
}

std::string summary_csv_row(const summary& s)
{
    std::string out;
#define X(name, type, desc) out += (out.empty() ? "" : ","), out += csv_cell(text(s.name));
    MDP_PEER_SUMMARY_FIELDS(X)
#undef X
    return out;
}
