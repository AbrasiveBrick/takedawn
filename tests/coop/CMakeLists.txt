# coop - co-op World Tour's rules (src/game/coop.c): the events both players
# can play, the medals and the team medal, the side channel's messages, and the
# two copies' handshake, pick and medal exchange over a lossy link.
#   cmake --build <build> --target bo3_coop_test && ctest -R bo3_coop
add_executable(bo3_coop_test test_main.c ${CMAKE_CURRENT_LIST_DIR}/../../src/game/coop.c)
target_compile_definitions(bo3_coop_test PRIVATE COOP_PURE_ONLY)
target_include_directories(bo3_coop_test PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../src/game)
enable_testing()
add_test(NAME bo3_coop COMMAND bo3_coop_test)
