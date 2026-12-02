# The unit tests of the project-owned exact solver: plain executables that lit runs
# (test/Exact). The unit tests of the legacy frontend (the rank partition, the tensor
# spaces) went with it.

# The project-owned exact solver. It links the solver alone, with no MLIR
# library, so that nothing else can be what answers in this test.
add_executable(exact-solver-test ExactSolverTest.cpp)
llvm_update_compile_flags(exact-solver-test)
target_link_libraries(exact-solver-test PRIVATE SystolicExact)

# The rational solver, on the same terms.
add_executable(exact-rational-test ExactRationalTest.cpp)
llvm_update_compile_flags(exact-rational-test)
target_link_libraries(exact-rational-test PRIVATE SystolicExact)

# The integer solver, on the same terms.
add_executable(exact-integer-test ExactIntegerTest.cpp)
llvm_update_compile_flags(exact-integer-test)
target_link_libraries(exact-integer-test PRIVATE SystolicExact)
