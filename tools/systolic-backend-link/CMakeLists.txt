set(LLVM_LINK_COMPONENTS Support)

# The backend's passes and nothing of the legacy frontend: see the source.
add_llvm_executable(systolic-backend-link systolic-backend-link.cpp)

llvm_update_compile_flags(systolic-backend-link)
target_link_libraries(systolic-backend-link PRIVATE
  MLIRSystolic
  MLIRSystolicTransforms
  MLIRPass
  MLIRSupport
)
