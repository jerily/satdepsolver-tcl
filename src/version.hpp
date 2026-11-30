// Derived from ttrek's MIT-licensed PackageDatabase.h (see licenses/ttrek-MIT.txt).
#pragma once

#include <Range.h>
#include "semver/semver.h"
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>

class Version {
    std::shared_ptr<semver_t> parsed;
    semver_t comparable{};

public:
    explicit Version(const std::string& input)
        : parsed(new semver_t{}, [](semver_t* v) { semver_free(v); delete v; }) {
        if (input.find('\0') != std::string::npos || semver_parse(input.c_str(), parsed.get()) != 0) {
            throw std::invalid_argument("Failed to parse version: " + input);
        }
        // v1 compares a stable release using an empty prerelease identifier.
        static char stable[] = "";
        comparable = *parsed;
        if (!comparable.prerelease) comparable.prerelease = stable;
    }

    int compare(const Version& other) const { return semver_compare(comparable, other.comparable); }
    bool operator==(const Version& other) const { return compare(other) == 0; }
    bool operator<(const Version& other) const { return compare(other) < 0; }
    bool operator>(const Version& other) const { return compare(other) > 0; }
    bool operator<=(const Version& other) const { return compare(other) <= 0; }
    bool operator>=(const Version& other) const { return compare(other) >= 0; }

    Version next_major_version() const {
        if (comparable.major == std::numeric_limits<int>::max()) {
            throw std::invalid_argument("Major version exceeds caret range");
        }
        return Version(std::to_string(comparable.major + 1) + ".0.0");
    }

    std::string to_string() const {
        auto s = std::to_string(comparable.major) + "." + std::to_string(comparable.minor)
               + "." + std::to_string(comparable.patch);
        if (*comparable.prerelease) s += std::string("-") + comparable.prerelease;
        return s;
    }

    std::size_t hash() const {
        return std::hash<int>{}(comparable.major) ^ (std::hash<int>{}(comparable.minor) << 1)
               ^ (std::hash<int>{}(comparable.patch) << 2);
    }
    friend std::string operator+(const std::string& s, const Version& v) { return s + v.to_string(); }
    friend std::string operator+(const Version& v, const std::string& s) { return v.to_string() + s; }
    friend std::ostream& operator<<(std::ostream& out, const Version& v) { return out << v.to_string(); }
};

template<> struct std::hash<Version> {
    std::size_t operator()(const Version& v) const { return v.hash(); }
};

// Version predicates in this API are single intervals. An empty intersection
// matches no candidate, including when the upstream Range has no segments.
class Versions : public Range<Version> {
public:
    Versions(Range<Version> range) : Range<Version>(std::move(range)) {}
    Versions clone() const { return *this; }
    bool contains(const Version& v) const { return !segments.empty() && Range<Version>::contains(v); }
};

template<> struct std::hash<Versions> : std::hash<Range<Version>> {};

inline Versions version_range(const std::string& text) {
    auto range = Versions::full();
    if (text.empty()) return range;
    std::size_t start = 0;
    while (true) {
        auto end = text.find(',', start);
        auto term = text.substr(start, end - start);
        std::string op;
        for (const char* prefix : {">=", "<=", "==", ">", "<", "=", "^"}) {
            if (term.rfind(prefix, 0) == 0) { op = prefix; break; }
        }
        Version v(term.substr(op.size()));
        auto next = Versions::singleton(v);
        if (op == ">=") next = Versions::higher_than(v);
        else if (op == "<=") next = Versions::lower_than(v);
        else if (op == ">") next = Versions::strictly_higher_than(v);
        else if (op == "<") next = Versions::strictly_lower_than(v);
        else if (op == "^") next = Versions::compatible_with(v);
        range = range.intersection_with(next);
        if (end == std::string::npos) return range;
        start = end + 1;
    }
}
