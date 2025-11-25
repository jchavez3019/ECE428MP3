

# include(FindProtobuf)
# protobuf_generate_cpp(PROTO_SRCS PROTO_HDRS membershiplist.proto)
# protobuf_generate_cpp(PROTO_SRCS PROTO_HDRS EXPORT_MACRO DLL_EXPORT membershiplist.proto)
protobuf_generate_cpp(PROTO_SRCS PROTO_HDRS DESCRIPTORS PROTO_DESCS membershiplist.proto)
# add_executable(membershiplist_proto membershiplist.pb.cc ${PROTO_SRCS} ${PROTO_HDRS})
# target_link_libraries(membershiplist_proto ${Protobuf_LIBRARIES})

add_library(messages STATIC ${PROTO_SRCS} ${PROTO_HDRS})
target_include_directories(messages PUBLIC ${CMAKE_CURRENT_BINARY_DIR})