#include "summary.h"

#include <glaze/glaze.hpp>

#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

namespace peer {

namespace {

std::string number(double v)
{
    if (!std::isfinite(v)) {
        v = 0;
    }
    return std::format("{:.9g}", v);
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

std::string csv_cell(const std::string& s)
{
    if (s.find_first_of(",\"\n") == std::string::npos) {
        return s;
    }
    std::string out = "\"";
    for (const char c : s) {
        out += c;
        if (c == '"') {
            out += '"';
        }
    }
    return out + "\"";
}

template<class T>
void finite_or_zero(T& v)
{
    if constexpr (std::is_floating_point_v<T>) {
        if (!std::isfinite(v)) {
            v = 0;
        }
    }
}

} // namespace

std::string summary_to_json(const summary& s, const std::vector<source_row>& sources, const std::string& stats_json)
{
    // The fields are those of the summary struct (an aggregate, reflected by
    // Glaze in declaration order); a number that is not finite is written as 0.
    summary clean = s;
#define X(name, type, unit, scope, desc) finite_or_zero(clean.name);
    MDP_PEER_SUMMARY_FIELDS(X)
#undef X
    std::string out;
    if (glz::write_json(clean, out)) {
        return "{}";
    }
    std::string rows;
    if (glz::write_json(sources, rows)) {
        rows = "[]";
    }
    out.back() = ','; // the document continues with "sources" and "stats"
    return out + "\"sources\":" + rows + ",\"stats\":" + stats_json + "}";
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): one statement, expanded for every field of the table
std::string summary_csv_header()
{
    std::string out;
#define X(name, type, unit, scope, desc) out += (out.empty() ? "" : ","), out += #name;
    MDP_PEER_SUMMARY_FIELDS(X)
#undef X
    return out;
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): one statement, expanded for every field of the table
std::string summary_csv_row(const summary& s)
{
    std::string out;
#define X(name, type, unit, scope, desc) out += (out.empty() ? "" : ","), out += csv_cell(text(s.name));
    MDP_PEER_SUMMARY_FIELDS(X)
#undef X
    return out;
}

} // namespace peer
