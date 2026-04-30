add_executable(test_sha256 test_sha256.cpp)
target_link_libraries(test_sha256 PRIVATE clouddrive)
add_test(NAME sha256 COMMAND test_sha256)

add_executable(test_provider test_provider.cpp)
target_link_libraries(test_provider PRIVATE clouddrive)
add_test(NAME provider COMMAND test_provider)

add_executable(test_sync test_sync.cpp)
target_link_libraries(test_sync PRIVATE clouddrive)
add_test(NAME sync COMMAND test_sync)

add_executable(test_retry test_retry.cpp)
target_link_libraries(test_retry PRIVATE clouddrive)
add_test(NAME retry COMMAND test_retry)

add_executable(test_multipart test_multipart.cpp)
target_link_libraries(test_multipart PRIVATE clouddrive)
add_test(NAME multipart COMMAND test_multipart)

add_executable(test_stream test_stream.cpp)
target_link_libraries(test_stream PRIVATE clouddrive)
add_test(NAME stream COMMAND test_stream)

add_executable(test_v4_bidir test_v4_bidir.cpp)
target_link_libraries(test_v4_bidir PRIVATE clouddrive)
add_test(NAME v4_bidir COMMAND test_v4_bidir)
