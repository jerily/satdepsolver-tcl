cmake_minimum_required(VERSION 3.22.1)
project(satdepsolver_tcl VERSION 0.1.3 LANGUAGES C CXX)
include(GNUInstallDirs)

if(NOT TARGET satdepsolver::satdepsolver)
    if(SATDEPSOLVER_SOURCE_DIR)
        add_subdirectory("${SATDEPSOLVER_SOURCE_DIR}" satdepsolver EXCLUDE_FROM_ALL)
    else()
        find_package(satdepsolver 0.6 CONFIG REQUIRED)
    endif()
endif()
find_path(TCL_INCLUDE_PATH tcl.h PATH_SUFFIXES tcl9.1 REQUIRED)
find_library(TCL_STUB_LIBRARY NAMES tclstub tclstub9.1 REQUIRED)
find_program(TCL_TCLSH NAMES tclsh9.1 REQUIRED)

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/semver.tcl)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/src/semver.tcl" SEMVER_SCRIPT)
configure_file(src/semver_script.hpp.in semver_script.hpp @ONLY)
add_library(satdepsolver_tcl_objects OBJECT src/binding.cc)
target_compile_features(satdepsolver_tcl_objects PRIVATE cxx_std_17)
target_include_directories(satdepsolver_tcl_objects PRIVATE "${TCL_INCLUDE_PATH}" "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(satdepsolver_tcl_objects PRIVATE USE_TCL_STUBS)
target_link_libraries(satdepsolver_tcl_objects PRIVATE satdepsolver::satdepsolver)
set_target_properties(satdepsolver_tcl_objects PROPERTIES POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden C_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

add_library(satdepsolver_tcl_shared MODULE $<TARGET_OBJECTS:satdepsolver_tcl_objects>)
add_library(satdepsolver_tcl_static STATIC $<TARGET_OBJECTS:satdepsolver_tcl_objects>)
add_library(satdepsolver-tcl::static ALIAS satdepsolver_tcl_static)
foreach(target satdepsolver_tcl_shared satdepsolver_tcl_static)
    target_link_libraries(${target} PRIVATE "${TCL_STUB_LIBRARY}" satdepsolver::satdepsolver)
endforeach()
set_target_properties(satdepsolver_tcl_shared PROPERTIES PREFIX "" OUTPUT_NAME satdepsolver)
set(pkg_dir "${CMAKE_INSTALL_LIBDIR}/satdepsolver-tcl${PROJECT_VERSION}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/pkgIndex.tcl" CONTENT
"if {![package vsatisfies [package provide Tcl] 9.1]} {return}
package ifneeded satdepsolver-tcl ${PROJECT_VERSION} [list load [file join \$dir $<TARGET_FILE_NAME:satdepsolver_tcl_shared>] Satdepsolver]
")
install(TARGETS satdepsolver_tcl_shared LIBRARY DESTINATION "${pkg_dir}" RUNTIME DESTINATION "${pkg_dir}")
install(TARGETS satdepsolver_tcl_static ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/pkgIndex.tcl" DESTINATION "${pkg_dir}")
install(FILES LICENSE DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/satdepsolver-tcl")
install(DIRECTORY licenses/ DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/satdepsolver-tcl")

if(PROJECT_IS_TOP_LEVEL)
    include(CTest)
    if(BUILD_TESTING)
        add_test(NAME semver COMMAND "${TCL_TCLSH}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/semver.tcl"
                 "$<TARGET_FILE:satdepsolver_tcl_shared>")
        add_test(NAME bindings COMMAND "${TCL_TCLSH}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/binding.tcl"
                 "$<TARGET_FILE_DIR:satdepsolver_tcl_shared>")
    endif()
endif()
