# Concurrent use

Configure search directories, unit definitions and provider registrations before
starting worker threads. Give each worker its own mutable Mixture (including
state, transport and kinetics caches); simultaneous calls on the same Mixture
remain unsupported. This contract does not make the singleton Fortran wrapper
concurrent: serialize that interface externally.

Native equilibrium, two-temperature energy inversion, diffusion and Coulomb
evaluation retain scratch allocations per thread. Read-only numerical tables
remain shared. Element database initialization publishes one complete immutable
table. A failed initialization can be retried by the C++ runtime.

Arrhenius parsing units belong to the loading thread. Each mechanism starts with
SI defaults, so a mechanism omitting its units cannot inherit an earlier loader's
custom units. This does not permit concurrent mutation of global user-defined
unit registrations.

Error objects coordinate the process-wide termination handler. An uncaught native
Error is diagnosed from the terminating thread's current exception, rather than
from a pointer to the most recently constructed error. A foreign exception
delegates to the saved application handler. Do not replace the application handler
concurrently with native Error lifetimes.

ReferenceServer returns a slot from a per-thread ring. A reference expires when
that slot is reused or its owning thread exits. Do not share mutable slots across
threads. TemporaryFile serializes name selection through opening within one
process; this is not a cross-process uniqueness or same-file concurrent-I/O
guarantee.

## Build and regression checks

Rebuild consumers after updating public inline/template headers. The installed
CMake package exports its Threads dependency; no new runtime selector is needed.

With testing enabled, run:

    cmake --build build
    ctest --test-dir build -L concurrency --output-on-failure

These C++14 tests use separate processes for cold-start and intentional termination
checks. They cover independent mixtures, mixed species counts/databases, equilibrium
properties and derivatives, two-temperature inversion, transport, actual mechanism
loading, error ownership/delegation and utility lifetimes. CTest gives temporary
file tests separate working directories. Matching serial results is a concurrency
regression check, not physical CFD validation.

## Fork qualification

The implementation was compared with its unmodified parent using matched Release
builds. All 45 new concurrency regressions passed (1/2/4/8 workers); the original
58-test suite retained its single pre-existing electronic-conductivity comparison
failure. Its 440 printed numerical differences were identical in both builds.
No comparison reference or tolerance was changed.

An external C++14 installed-package consumer passed mechanism/default-unit and
error-ownership checks. A matched SLIP Air5 NASA7 LTE body case (second order,
SSPRK2, 4x8 cells) converged in 5720 RHS calls with 1/2/4 workers in both builds.
Maximum scaled conservative/EOS field difference across the six runs was
1.1e-14. This small-mesh comparison demonstrates unchanged results; it does not
establish mesh-independent accuracy or strong parallel speedup. The updated
package advertises MUTATIONPP_HAS_THREAD_LOCAL_WORKSPACES for dependent solvers
that require these fixes.
