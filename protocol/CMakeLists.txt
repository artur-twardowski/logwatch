# Generates C++ bindings for logwatch.proto into the build tree
# (build/protocol/logwatch.pb.{h,cc}) and wraps them in a library.

find_package(Protobuf REQUIRED)

protobuf_generate_cpp(LOGWATCH_PROTO_SOURCES LOGWATCH_PROTO_HEADERS
                      logwatch.proto)

add_library(logwatch_proto STATIC
            ${LOGWATCH_PROTO_SOURCES}
            ${LOGWATCH_PROTO_HEADERS})
target_include_directories(logwatch_proto PUBLIC ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(logwatch_proto PUBLIC protobuf::libprotobuf)
