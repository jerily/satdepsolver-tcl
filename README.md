# satdepsolver-tcl

Private Tcl 9.1 binding to the C++17 satdepsolver 0.6 library. It resolves a dependency problem against metadata supplied by the caller. It does no network or filesystem I/O while resolving.

## Build and load

Build with the installed satdepsolver 0.6 CMake package and Tcl 9.1 development files.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/your/prefix
cmake --build build --parallel
ctest --test-dir build --output-on-failure
cmake --install build --prefix /your/prefix
```

Use `-DSATDEPSOLVER_SOURCE_DIR=/path/to/satdepsolver-cpp` to build against the pinned header checkout. Add the installed package directory to Tcl's `auto_path` if the prefix is outside the interpreter's normal package path.

```tcl
package require satdepsolver-tcl 0.1.2
proc localCandidates {catalog demanded otherPending} {
    if {[dict exists $catalog $demanded]} {return [dict get $catalog $demanded]}
    return {candidates {}}
}
set catalog {
    app {candidates {{version 1.0.0 requirements {{lib ^1.0.0}}}}}
    lib {candidates {{version 1.2.0} {version 2.0.0}}}
}
set result [::satdepsolver::solve {requirements {{app {}}}} [list localCandidates $catalog]]
dict get $result selected lib
# 1.2.0
```

## Tcl interface

`::satdepsolver::solve problem provider` accepts a dictionary with a required `requirements` list and optional `constraints` list. Each entry is a two-element `{name range}` pair. Requirements select packages. Constraints narrow the available versions when another requirement selects that package. Use an empty range for any version.

The command invokes `{*}$provider $demandedName $otherPendingNames` on the calling interpreter. The callback returns a dictionary for the demanded package. Its `candidates` field holds a list of dictionaries, each with a required `version` and optional `requirements` and `constraints`. The package dictionary can set an optional `favored` or `locked` version from its available candidates. Candidates are normally tried newest first. A favorite permits fallback. A lock restricts selection to that candidate. Consistent with ttrek v1, a preference naming an absent candidate has no effect.

The callback can batch registry requests for the demanded package and the other pending names and cache replies for the duration of the solve. Report speculative metadata failures only when that name is demanded. To represent an available record with zero candidates, return `{candidates {}}`. A provider may raise a Tcl error to report a registry failure.

The result has two dictionaries, `selected` mapping names to normalized version strings in solver-selection order, and `dependencies` mapping names to their selected candidate's active required package names. The caller uses these edges to compute build order. Each solve starts with a fresh pool and cache. Callback errors retain their Tcl result and return options. The extension reports conflicts as `SATDEPSOLVER UNSAT`, malformed input as `SATDEPSOLVER INVALID`, and cancellation as `SATDEPSOLVER CANCELLED` in `-errorcode`.

`::satdepsolver::compare version otherVersion` returns -1, 0 or 1. `::satdepsolver::satisfies version range` tests an empty range, a bare version, an equality (`=` or `==`), inequalities, comma intersections or a caret range. The caret upper bound is the next major version, including for 0.x. Ordering follows the existing ttrek package solver, including its prerelease treatment. Build metadata does not affect precedence. The CLI predicates and the SAT adapter use the same embedded Tcl version parser and range grammar.

For a statically linked executable, link CMake target `satdepsolver-tcl::static` when adding this project with `add_subdirectory`. After initializing Tcl, call `Satdepsolver_Init(interp)` and check for `TCL_OK` before loading Tcl application code. A standalone install includes the static archive under the installation library directory and a loadable module with its package index.

## Notices

This repository is private. The embedded Tcl semver policy follows the original parser by Tomas Aparicio and the version adapter from ttrek. Their MIT license notices are in [licenses](licenses). The build uses the BSD-3-Clause satdepsolver headers and their MPL-2.0 range header. Copies of these licenses are included. No additional redistribution grant for the private wrapper is made here.
