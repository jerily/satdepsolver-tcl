# SPDX-License-Identifier: BSD-3-Clause
load [lindex $argv 0] Satdepsolver

proc check {operation left right expected} {
    set result [::satdepsolver::$operation $left $right]
    if {$result != $expected} {error "$operation {$left} {$right}: expected $expected, got $result"}
}

foreach {left right result} {
    1 1.0.0 0
    08.009 8.9 0
    1.2.3.4 1.2.3 0
    1.2.3+x 1.2.3+y 0
    9.0.0 9.0.0-beta.2 -1
    9.0.0-0 9 0
    1-alpha.2 1-alpha.10 -1
    1-x.10 1-x.aa -1
    1-aa 1-a 1
} {check compare $left $right $result}

foreach {version range matches} {
    2.0 {} 1
    0.9 ^0.1 1
    1 ^0.1 0
    1.2.3 =1.2.3 1
    1.2.3 ==1.2.3 1
    8.6.15 >=8.6.14,<9 1
    9.0.0-beta.2 <9.0.0 0
    1.1 <2,==1 0
    1.1 ==1,<2 0
    1.0 >1,>=0 0
    2.0 >2,<1 0
    0 >2,<1 0
} {check satisfies $version $range $matches}

foreach {op left right} {compare 1.xyz 1 satisfies 1 >2,bad satisfies 1 ^2147483647} {
    if {![catch {::satdepsolver::$op $left $right} message options] ||
        [dict get $options -errorcode] ne {SATDEPSOLVER INVALID}} {error "expected invalid $op: $left $right"}
}

# Exercise the SAT path as well as the public predicates. A version key can be
# equal to another key even when the two original spellings differ.
proc candidates {versions name pending} {
    return [dict create candidates [lmap version $versions {dict create version $version}]]
}
foreach {versions range expected} {
    {1-a 1-a.0 1-ab} <=1-a.0 1.0.0-a.0
    {1-10 1-2 1-a} <1-a 1.0.0-10
    {1 1.1 2} <2,==1 1.0.0
    {1 1.1 2} ==1,<2 1.0.0
    {1.0.0 2.0.0 1.9+meta} ^1 1.9.0
    {1 1.2 2} >=1.1,<2 1.2.0
} {
    set solution [::satdepsolver::solve [dict create requirements [list [list pkg $range]]] [list candidates $versions]]
    if {[dict get $solution selected pkg] ne $expected} {error "unexpected selection for $versions and $range"}
}

# Check every pairing of interval operators against the conjunction of its
# individual terms, including empty intersections and equal endpoints.
foreach first {<2 <=2 >1 >=1 ==1 ^1} {
    foreach second {<1 <=1 >2 >=2 ==2 ^2} {
        foreach version {0 1 1-beta 1.1 2 2-beta 3} {
            set range $first,$second
            set expected [expr {[::satdepsolver::satisfies $version $first] && [::satdepsolver::satisfies $version $second]}]
            check satisfies $version $range $expected
            set code [catch {::satdepsolver::solve [dict create requirements [list [list pkg $range]]] [list candidates [list $version]]} message options]
            if {$expected && $code} {error "solver rejected $version in $range: $message"}
            if {!$expected && (!$code || [dict get $options -errorcode] ne {SATDEPSOLVER UNSAT})} {
                error "expected an unsatisfiable solve for $version in $range"
            }
        }
    }
}

# Optional differential test with the previous release in a separate interpreter.
if {[llength $argv] == 2} {
    interp create previous
    previous eval [list load [lindex $argv 1] Satdepsolver]
    set versions {{} . .. 0 1 1.2.3 01.02.003 1.2.3.4.ignored 1-alpha 1-a.b
        1-0 1-001 1--2 1-a. 1-.a 1-beta.1+x 1-beta.2 2 8.6 2147483647 2147483648
        4294967297 9999999999999999999999 1-99999999999999999999}
    foreach left $versions {
        foreach right $versions {
            check compare $left $right [previous eval [list ::satdepsolver::compare $left $right]]
        }
        foreach range {{} , =1 >=1,<=2 >2,<1 >01 >=1-a <1-0 ==1 ^0.1 ^1 ^1-beta ^2147483646} {
            check satisfies $left $range [previous eval [list ::satdepsolver::satisfies $left $range]]
        }
    }
}
