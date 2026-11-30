# SPDX-License-Identifier: MIT
# Version and range syntax used by the ttrek registry (semver.c, Tomas Aparicio).
namespace eval ::satdepsolver::semver {}

proc ::satdepsolver::semver::invalid {message} {
    return -code error -errorcode {SATDEPSOLVER INVALID} $message
}

# The registry's original integer fields were signed 32-bit values populated
# by strtol on 64-bit systems. Keep leading zeroes decimal.
proc ::satdepsolver::semver::integer {digits} {
    if {$digits eq ""} {return 0}
    scan $digits %lld number
    set number [expr {min(0x7fffffffffffffff, max(-0x8000000000000000, $number))}]
    return [expr {(($number + 0x80000000) & 0xffffffff) - 0x80000000}]
}

proc ::satdepsolver::semver::parse {version} {
    if {[string length $version] > 255 || [regexp {[^0-9a-zA-Z.+-]} $version]} {
        invalid "Failed to parse version: $version"
    }
    set core [lindex [split $version +] 0]
    set dash [string first - $core]
    set identifiers [list ""]
    if {$dash >= 0} {
        set suffix [string range $core $dash+1 end]
        if {$suffix ne ""} {set identifiers [split $suffix .]}
        set core [string range $core 0 $dash-1]
    }
    set numbers {0 0 0}
    set index 0
    foreach digits [lrange [split $core .] 0 3] {
        if {[string length $digits] > 50 || [regexp {[^0-9]} $digits]} {invalid "Failed to parse version: $version"}
        if {$index < 3} {lset numbers $index [integer $digits]}
        incr index
    }
    # ASCII order of the key is version order. Bias signed components into
    # fixed-width unsigned fields. '!' terminates a text identifier before any
    # allowed identifier character; numeric identifiers precede text ones.
    set key {}
    foreach n $numbers {append key [format %08x [expr {$n + 0x80000000}]]}
    foreach id $identifiers {
        if {$id eq "" || [regexp {^-?[0-9]+$} $id]} {
            append key n [format %08x [expr {[integer $id] + 0x80000000}]]
        } else {
            append key s $id !
        }
    }
    set label [join $numbers .]
    if {$dash >= 0 && $suffix ne ""} {append label - $suffix}
    return [list $key $label [lindex $numbers 0]]
}

proc ::satdepsolver::compare {version otherVersion} {
    string compare [lindex [semver::parse $version] 0] [lindex [semver::parse $otherVersion] 0]
}

# Expose primitive interval endpoints to both the SAT range adapter and satisfies.
proc ::satdepsolver::semver::terms {range} {
    set terms {}
    foreach term [split $range ,] {
        regexp {^(>=|<=|==|>|<|=|\^)?(.*)$} $term -> operator text
        set bound [parse $text]
        if {$operator eq "^"} {
            set major [lindex $bound 2]
            if {$major == 2147483647} {invalid "Major version exceeds caret range"}
            lappend terms >= $bound < [parse [expr {$major + 1}].0.0]
        } else {
            if {$operator in {{} ==}} {set operator =}
            lappend terms $operator $bound
        }
    }
    return $terms
}

proc ::satdepsolver::satisfies {version range} {
    set key [lindex [semver::parse $version] 0]
    foreach {operator bound} [semver::terms $range] {
        set order [string compare $key [lindex $bound 0]]
        switch -- $operator {
            >  {if {$order <= 0} {return 0}}
            >= {if {$order < 0} {return 0}}
            <  {if {$order >= 0} {return 0}}
            <= {if {$order > 0} {return 0}}
            =  {if {$order != 0} {return 0}}
        }
    }
    return 1
}
