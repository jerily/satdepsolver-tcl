// The Tcl policy supplies opaque ordering keys and normalized display strings.
#pragma once
#include <Range.h>
#include <string>

struct Version {
    std::string key;
    std::string label;

    bool operator==(const Version& v) const { return key == v.key; }
    bool operator<(const Version& v) const { return key < v.key; }
    bool operator>(const Version& v) const { return key > v.key; }
    bool operator<=(const Version& v) const { return key <= v.key; }
    bool operator>=(const Version& v) const { return key >= v.key; }
    const std::string& to_string() const { return label; }

    friend std::string operator+(const std::string& s, const Version& v) { return s + v.label; }
    friend std::string operator+(const Version& v, const std::string& s) { return v.label + s; }
    friend std::ostream& operator<<(std::ostream& out, const Version& v) { return out << v.label; }
};

template<> struct std::hash<Version> {
    std::size_t operator()(const Version& v) const { return std::hash<std::string>{}(v.key); }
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
