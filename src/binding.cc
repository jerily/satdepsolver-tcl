#include <tcl.h>
#if TCL_MAJOR_VERSION != 9 || TCL_MINOR_VERSION < 1
#error "satdepsolver-tcl requires Tcl 9.1 headers or newer Tcl 9 headers"
#endif
#include <satdepsolver.h>
#include "version.hpp"
#include "semver_script.hpp"
#include <algorithm>
#include <set>
#include <unordered_map>

namespace {

Tcl_Obj* string_obj(const std::string& text) {
    return Tcl_NewStringObj(text.data(), static_cast<Tcl_Size>(text.size()));
}

std::string string_value(Tcl_Obj* obj) {
    Tcl_Size length;
    const char* data = Tcl_GetStringFromObj(obj, &length);
    return std::string(data, static_cast<std::size_t>(length));
}

class Reference {
public:
    Tcl_Obj* const obj;
    explicit Reference(Tcl_Obj* value) : obj(value) { Tcl_IncrRefCount(obj); }
    ~Reference() { Tcl_DecrRefCount(obj); }
    Reference(const Reference&) = delete;
    Reference& operator=(const Reference&) = delete;
};

Tcl_Obj* field(Tcl_Interp* interp, Tcl_Obj* dict, const char* name, bool required = false) {
    Reference key(Tcl_NewStringObj(name, -1));
    Tcl_Obj* value = nullptr;
    if (Tcl_DictObjGet(interp, dict, key.obj, &value) != TCL_OK) {
        throw std::invalid_argument(Tcl_GetStringResult(interp));
    }
    if (required && !value) throw std::invalid_argument(std::string("Missing field: ") + name);
    return value;
}

std::vector<Tcl_Obj*> elements(Tcl_Interp* interp, Tcl_Obj* obj) {
    if (!obj) return {};
    Tcl_Size count;
    Tcl_Obj** values;
    if (Tcl_ListObjGetElements(interp, obj, &count, &values) != TCL_OK) {
        throw std::invalid_argument(Tcl_GetStringResult(interp));
    }
    if (!count) return {};
    return {values, values + count};
}

int failure(Tcl_Interp* interp, const char* kind, const std::string& message) {
    Tcl_SetObjResult(interp, string_obj(message));
    Tcl_SetErrorCode(interp, "SATDEPSOLVER", kind, nullptr);
    return TCL_ERROR;
}

// The Tcl callback's result and all its return options survive unwinding.
struct CallbackFailure { Tcl_InterpState state; };

// Input objects belong to the problem or to the retained provider reply.
Tcl_Obj* semver(Tcl_Interp* interp, const char* procedure, Tcl_Obj* input) {
    Reference command(Tcl_NewStringObj(procedure, -1));
    Tcl_Obj* words[] = {command.obj, input};
    if (Tcl_EvalObjv(interp, 2, words, TCL_EVAL_GLOBAL) != TCL_OK) {
        throw CallbackFailure{Tcl_SaveInterpState(interp, TCL_ERROR)};
    }
    return Tcl_GetObjResult(interp);
}

Version parsed_version(Tcl_Interp* interp, Tcl_Obj* descriptor) {
    auto fields = elements(interp, descriptor);
    if (fields.size() != 3) throw std::invalid_argument("Invalid semver descriptor");
    return {string_value(fields[0]), string_value(fields[1])};
}

BoundVariant<Version> range_bound(Tcl_Interp* interp, Tcl_Obj* endpoint) {
    auto fields = elements(interp, endpoint);
    if (fields.empty()) return Unbounded{};
    int inclusive;
    if (fields.size() != 2 || Tcl_GetBooleanFromObj(interp, fields[1], &inclusive) != TCL_OK) {
        throw std::invalid_argument("Invalid semver endpoint");
    }
    auto version = parsed_version(interp, fields[0]);
    if (inclusive) return Included<Version>{version};
    return Excluded<Version>{version};
}

Versions version_range(Tcl_Interp* interp, Tcl_Obj* text) {
    auto bounds = elements(interp, semver(interp, "::satdepsolver::semver::interval", text));
    if (bounds.empty()) return Versions::empty();
    if (bounds.size() != 2) throw std::invalid_argument("Invalid semver interval");
    return Range<Version>({{range_bound(interp, bounds[0]), range_bound(interp, bounds[1])}});
}

class Provider : public DependencyProvider<Versions> {
    Tcl_Interp* interp;
    Tcl_Obj* prefix; // solve's objv remains live throughout this synchronous call.
    std::set<std::string> pending;
    std::set<std::string> requested;
    std::unordered_map<SolvableId, KnownDependencies> dependencies;

    std::string package_name(VersionSetId requirement) const {
        return pool->resolve_package_name(pool->resolve_version_set_package_name(requirement));
    }

public:
    Provider(Tcl_Interp* i, Tcl_Obj* callback) : interp(i), prefix(callback) {
        if (elements(interp, callback).empty()) throw std::invalid_argument("Expected a provider command prefix");
        pool = std::make_shared<Pool<Versions>>();
    }

    std::vector<VersionSetId> parse_requirements(Tcl_Obj* list, bool prefetch = false) {
        std::vector<VersionSetId> result;
        for (auto* row : elements(interp, list)) {
            auto pair = elements(interp, row);
            if (pair.size() != 2) throw std::invalid_argument("Expected a {name range} pair");
            std::string name = string_value(pair[0]);
            if (name.empty()) throw std::invalid_argument("Empty package name");
            auto id = pool->intern_package_name(name);
            result.push_back(pool->intern_version_set(id, version_range(interp, pair[1])));
            if (prefetch) pending.insert(name);
        }
        return result;
    }

    std::optional<PackageCandidates> get_candidates(NameId name_id) override {
        auto name = pool->resolve_package_name(name_id);
        pending.erase(name);
        Reference command(Tcl_DuplicateObj(prefix));
        Tcl_ListObjAppendElement(nullptr, command.obj, string_obj(name));
        auto* others = Tcl_NewListObj(0, nullptr);
        for (const auto& next : pending) Tcl_ListObjAppendElement(nullptr, others, string_obj(next));
        Tcl_ListObjAppendElement(nullptr, command.obj, others);
        pending.clear();
        requested.insert(name);
        auto args = elements(interp, command.obj);
        int code = Tcl_EvalObjv(interp, static_cast<Tcl_Size>(args.size()), args.data(), 0);
        if (code != TCL_OK) {
            if (code == TCL_ERROR) {
                Reference options(Tcl_GetReturnOptions(interp, code));
                auto error_code = elements(interp, field(interp, options.obj, "-errorcode"));
                if (error_code.size() >= 2 && string_value(error_code[0]) == "TCL" &&
                    string_value(error_code[1]) == "CANCEL") {
                    Tcl_SetErrorCode(interp, "SATDEPSOLVER", "CANCELLED", nullptr);
                }
            } else {
                failure(interp, "PROVIDER", "Provider returned unexpected Tcl completion code " + std::to_string(code));
            }
            throw CallbackFailure{Tcl_SaveInterpState(interp, TCL_ERROR)};
        }
        Reference reply(Tcl_GetObjResult(interp));
        auto* favored = field(interp, reply.obj, "favored");
        auto* locked = field(interp, reply.obj, "locked");
        PackageCandidates candidates;
        for (auto* row : elements(interp, field(interp, reply.obj, "candidates", true))) {
            auto version = parsed_version(interp, semver(interp, "::satdepsolver::semver::parse", field(interp, row, "version", true)));
            auto id = pool->intern_solvable(name_id, version);
            auto requires = parse_requirements(field(interp, row, "requirements"));
            KnownDependencies deps;
            deps.requirements.assign(requires.begin(), requires.end());
            deps.constrains = parse_requirements(field(interp, row, "constraints"));
            dependencies.emplace(id, std::move(deps));
            candidates.candidates.push_back(id);
            candidates.hint_dependencies_available.push_back(id);
            if (favored && version.to_string() == string_value(favored)) candidates.favored = id;
            if (locked && version.to_string() == string_value(locked)) candidates.locked = id;
        }
        return candidates;
    }

    void sort_candidates(std::vector<SolvableId>& candidates) override {
        std::stable_sort(candidates.begin(), candidates.end(), [this](auto a, auto b) {
            return pool->resolve_solvable(a).get_inner() > pool->resolve_solvable(b).get_inner();
        });
    }

    DependenciesVariant get_dependencies(SolvableId id) override {
        const auto& deps = dependencies.at(id);
        for (const auto& requirement : deps.requirements) {
            auto name = package_name(requirement.version_set());
            if (!requested.count(name)) pending.insert(name);
        }
        return Dependencies::Known{deps};
    }

    std::optional<std::string> should_cancel_with_value() override {
        if (Tcl_Canceled(interp, 0) == TCL_ERROR) return std::string("Dependency resolution cancelled");
        return std::nullopt;
    }

    Tcl_Obj* solution(const std::vector<SolvableId>& selected) const {
        auto* result = Tcl_NewDictObj();
        auto* versions = Tcl_NewDictObj();
        auto* edges = Tcl_NewDictObj();
        Tcl_DictObjPut(nullptr, result, Tcl_NewStringObj("selected", -1), versions);
        Tcl_DictObjPut(nullptr, result, Tcl_NewStringObj("dependencies", -1), edges);
        for (auto id : selected) {
            auto item = pool->resolve_solvable(id);
            auto* name = string_obj(pool->resolve_package_name(item.get_name_id()));
            Tcl_DictObjPut(nullptr, versions, name, string_obj(item.get_inner().to_string()));
            auto* names = Tcl_NewListObj(0, nullptr);
            std::set<std::string> seen;
            for (const auto& requirement : dependencies.at(id).requirements) {
                auto dep = package_name(requirement.version_set());
                if (seen.insert(dep).second) Tcl_ListObjAppendElement(nullptr, names, string_obj(dep));
            }
            Tcl_DictObjPut(nullptr, edges, name, names);
        }
        return result;
    }
};

int solve(void*, Tcl_Interp* interp, Tcl_Size argc, Tcl_Obj* const argv[]) try {
    if (argc != 3) {
        Tcl_WrongNumArgs(interp, 1, argv, "problem provider");
        return TCL_ERROR;
    }
    Provider provider(interp, argv[2]);
    auto roots = provider.parse_requirements(field(interp, argv[1], "requirements", true), true);
    auto constraints = provider.parse_requirements(field(interp, argv[1], "constraints"));
    Solver<Versions, std::string, Provider> solver(provider);
    auto [selected, error] = solver.solve(Problem().requirements(roots).constraints(constraints));
    if (!error) {
        Tcl_SetObjResult(interp, solver.cache.provider.solution(selected));
        return TCL_OK;
    }
    if (auto* conflict = std::get_if<UnsolvableOrCancelled::Unsolvable>(&*error)) {
        auto graph = solver.graph(conflict->conflict);
        return failure(interp, "UNSAT", graph ? DisplayUnsat<Versions, std::string>(provider.pool, *graph).to_string()
                                               : "Dependency resolution failed");
    }
    auto& cancelled = std::get<UnsolvableOrCancelled::Cancelled>(*error);
    auto* reason = std::any_cast<std::string>(&cancelled.data);
    return failure(interp, "CANCELLED", reason ? *reason : "Dependency resolution cancelled");
} catch (const CallbackFailure& callback) {
    return Tcl_RestoreInterpState(interp, callback.state);
} catch (const std::invalid_argument& error) {
    return failure(interp, "INVALID", error.what());
} catch (const std::exception& error) {
    return failure(interp, "INTERNAL", error.what());
}

} // namespace

extern "C" DLLEXPORT int Satdepsolver_Init(Tcl_Interp* interp) {
    if (!Tcl_InitStubs(interp, "9.1", 0)) return TCL_ERROR;
    if (!Tcl_FindNamespace(interp, "::satdepsolver", nullptr, 0) &&
        !Tcl_CreateNamespace(interp, "::satdepsolver", nullptr, nullptr)) return TCL_ERROR;
    if (Tcl_EvalEx(interp, semver_script, sizeof(semver_script) - 1, TCL_EVAL_GLOBAL) != TCL_OK) return TCL_ERROR;
    Tcl_CreateObjCommand2(interp, "::satdepsolver::solve", solve, nullptr, nullptr);
    return Tcl_PkgProvide(interp, "satdepsolver-tcl", "0.1.3");
}
