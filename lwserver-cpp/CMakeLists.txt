find_package(Threads REQUIRED)
find_package(yaml-cpp REQUIRED)

add_executable(lwserver
  action_manager.cc
  command_line.cc
  configuration.cc
  framing.cc
  log.cc
  main.cc
  separators.cc
  service_manager.cc
  subprocess.cc
  tcp_server.cc)

target_link_libraries(lwserver PRIVATE
  logwatch_proto
  yaml-cpp::yaml-cpp
  Threads::Threads)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(lwserver PRIVATE -Wall -Wextra)
endif()
