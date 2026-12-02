package require Tcl 9.1
lappend auto_path [lindex $argv 0]
set argv {}
package require satdepsolver-tcl 0.1.3
package require tcltest
namespace import ::tcltest::test

proc problem {args} {dict create requirements $args}
proc provide {catalog name pending} {
    lappend ::calls [list $name $pending]
    if {![dict exists $catalog $name]} {return {candidates {}}}
    dict get $catalog $name
}
proc solve {catalog problem} {
    set ::calls {}
    ::satdepsolver::solve $problem [list provide $catalog]
}
set base [dict create lib {candidates {{version 1.0.0} {version 2.0.0}}}]
dict set base app {candidates {
    {version 2.0.0 requirements {{lib 1.0.0} {bad {}}}}
    {version 1.0.0 requirements {{lib 1.0.0} {peer {}}}}
}}
dict set base peer {candidates {{version 1.0.0}}}

test selected-1 {backtrack and expose only winning edges, match solve order to versions} -body {
    set result [solve $base [problem {app {}}]]
    list [dict get $result selected app] [dict get $result selected lib] \
        [lsort [dict keys [dict get $result selected]]] [dict get $result dependencies app] \
        [dict get $result dependencies lib]
} -result {1.0.0 1.0.0 {app lib peer} {lib peer} {}}

test preferred-1 {latest, favored, constrained favorite, hard lock conflict} -body {
    set result {}
    lappend result [dict get [solve $base [problem {lib {}}]] selected lib]
    set catalog $base
    dict set catalog lib favored 1.0.0
    lappend result [dict get [solve $catalog [problem {lib {}}]] selected lib]
    lappend result [dict get [solve $catalog [problem {lib >=2.0.0}]] selected lib]
    dict set catalog lib locked 1.0.0
    catch {solve $catalog [problem {lib >=2.0.0}]} message opts
    lappend result [dict get $opts -errorcode] [string match {*is locked*} $message]
} -result {2.0.0 1.0.0 2.0.0 {SATDEPSOLVER UNSAT} 1}

test constraints-1 {constraints narrow only selected packages} -body {
    set p [problem {lib {}}]
    dict set p constraints {{lib <2.0.0} {peer 3.0.0}}
    dict get [solve $base $p] selected
} -result {lib 1.0.0}

test candidate-constraints-1 {candidate constraints propagate without adding an edge} -body {
    set catalog $base
    dict set catalog limiter {candidates {{version 1.0.0 constraints {{lib <2.0.0}}}}}
    set r [solve $catalog [problem {lib {}} {limiter {}}]]
    list [dict get $r selected lib] [dict get $r dependencies limiter]
} -result {1.0.0 {}}

test pending-1 {sibling names are available for batch prefetch} -body {
    set catalog $base
    dict set catalog app {candidates {{version 1.0.0 requirements {{lib {}} {peer {}}}}}}
    solve $catalog [problem {app {}}]
    lassign [lindex $::calls 1] demanded pending
    lsort [list $demanded {*}$pending]
} -result {lib peer}

test provider-1 {custom Tcl error codes, message, and options survive the provider bridge} -body {
    proc failed {args} {return -code error -errorcode {TTREK HTTP 503} -diagnostic trace unavailable}
    catch {::satdepsolver::solve [problem {lib {}}] failed} msg opts
    list $msg [dict get $opts -errorcode] [dict get $opts -diagnostic]
} -result {unavailable {TTREK HTTP 503} trace}

test cancel-1 {interpreter cancellation retains its reason and has a distinct code} -body {
    proc cancel {args} {interp cancel {} {solve cancelled}}
    catch {::satdepsolver::solve [problem {lib {}}] cancel} message opts
    list $message [dict get $opts -errorcode]
} -result {{solve cancelled} {SATDEPSOLVER CANCELLED}}

test invalid-1 {invalid problems, returned metadata, versions and ranges} -body {
    set codes {}
    foreach script {
        {::satdepsolver::solve {requirements {lib}} failed}
        {::satdepsolver::solve {constraints {}} failed}
        {solve {lib {candidates {{requirements {}}}}} [problem {lib {}}]}
        {solve {lib {candidates {{version {not version}}}}} [problem {lib {}}]}
        {::satdepsolver::satisfies 1.2.3 {~1.0.0}}
    } {
        catch $script msg opts
        lappend codes [dict get $opts -errorcode]
    }
    lsort -unique $codes
} -result {{SATDEPSOLVER INVALID}}

test independent-1 {a new solve sees a new catalog and empty problems work} -body {
    set catalog $base
    dict set catalog lib candidates {{version 4.0.0}}
    list [dict get [solve $catalog [problem {lib {}}]] selected lib] \
         [dict get [solve $base [problem {lib {}}]] selected lib] [solve {} [problem]]
} -result {4.0.0 2.0.0 {selected {} dependencies {}}}

test ranges-1 {v1 prerelease ordering, ignored build metadata, intersection and same-major caret} -body {
    list [::satdepsolver::compare 9.0.0-beta.2 9.0.0] [::satdepsolver::compare 1.0.0+a 1.0.0+b] \
        [::satdepsolver::satisfies 9.0.0-beta.2 <9.0.0] [::satdepsolver::satisfies 0.9.8 ^0.1.0] \
        [::satdepsolver::satisfies 1.0.0 ^0.1.0] [::satdepsolver::satisfies 8.6.15 >=8.6.14,<9.0.0] \
        [::satdepsolver::satisfies 1.0.0 =1.0.0] [::satdepsolver::satisfies 1.0.0 ==1.0.0] \
        [::satdepsolver::satisfies 1.0.0 1.0.0] [::satdepsolver::satisfies 1.0.0 {}]
} -result {1 0 0 1 0 1 1 1 1 1}

test ranges-2 {an empty range intersection selects no candidates} -body {
    catch {solve $base [problem {lib >2.0.0,<1.0.0}]} msg opts
    list [dict get $opts -errorcode] [::satdepsolver::satisfies 1.0.0 >2.0.0,<1.0.0]
} -result {{SATDEPSOLVER UNSAT} 0}

set failures $::tcltest::numTests(Failed)
::tcltest::cleanupTests
if {$failures} {exit 1}
