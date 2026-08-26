cmake_minimum_required(VERSION 3.20)

project(linux_systems_toolkit VERSION 1.0.0 LANGUAGES CXX)

option(
  LINUX_SYSTEMS_TOOLKIT_ENABLE_SANITIZERS
  "Enable AddressSanitizer and UndefinedBehaviorSanitizer for every project"
  OFF
)

if(LINUX_SYSTEMS_TOOLKIT_ENABLE_SANITIZERS)
  set(JOB_RUNNER_ENABLE_SANITIZERS ON CACHE BOOL "" FORCE)
  set(KVSTORE_ENABLE_SANITIZERS ON CACHE BOOL "" FORCE)
endif()

include(CTest)

add_subdirectory(job-runner)
add_subdirectory(file-backed-kv-store)
