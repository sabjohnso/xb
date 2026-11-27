# RapidCheck: the property-based test library of the unit tests.
#
# The tests use it to check the laws of xb's algebras (for example the
# content-model derivatives of xb::validation).  It is a test-time
# dependency only: xb does not install it and no installed target links it.
#
# The pin lives beside the other third-party pins in cmake/xb_deps.cmake and
# cmake/xb_sbom.cmake records it in the SBOM.

include(FetchContent)

# xb_fetch_rapidcheck()
#
# Defines the rapidcheck target from the pinned sources.
function(xb_fetch_rapidcheck)
  set(RC_ENABLE_TESTS OFF)
  set(RC_ENABLE_EXAMPLES OFF)
  set(RC_INSTALL_ALL_EXTRAS OFF)

  # xb compiles with -Wall -Wextra -pedantic -Werror.  A new upstream warning
  # must not break xb's build, so warnings are silenced for this subproject
  # only.  The assignment is function-scope; xb's own targets keep the strict
  # flags.
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -w -Wno-error")

  FetchContent_Declare(rapidcheck
    GIT_REPOSITORY https://github.com/emil-e/rapidcheck
    GIT_TAG ${rapidcheck_GIT_TAG})
  FetchContent_MakeAvailable(rapidcheck)

  # The xb tests that include the RapidCheck headers compile with -Werror,
  # so the headers must be system headers.  The SYSTEM option of
  # FetchContent_Declare needs CMake 3.25 and xb requires only 3.21, so the
  # include directories are marked here instead.
  get_target_property(rapidcheck_includes rapidcheck
                      INTERFACE_INCLUDE_DIRECTORIES)
  set_target_properties(rapidcheck PROPERTIES
    INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${rapidcheck_includes}")
endfunction()
