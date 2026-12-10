# The Dichotomy Tree engine. Plain C++17, no JUCE, no plugin code: the two gates (probability, Toggle, Latch), the note
# handling (what was sent, shared notes, all-off), CV from a controller and Repeatable.

add_library(dichotomy_engine STATIC src/Engine.cpp)
target_include_directories(dichotomy_engine PUBLIC include)
target_compile_features(dichotomy_engine PUBLIC cxx_std_17)

if(DICHOTOMY_BUILD_TESTS)
    add_executable(dichotomy_engine_test tests/engine_test.cpp)
    target_link_libraries(dichotomy_engine_test PRIVATE dichotomy_engine)
    add_test(NAME engine COMMAND dichotomy_engine_test)

    # The unchanged firmware file, compiled with stand-ins for the chip, run side by side with the engine.
    add_executable(dichotomy_firmware_test tests/firmware_test.cpp)
    target_include_directories(dichotomy_firmware_test PRIVATE tests/stubs tests/firmware)
    target_link_libraries(dichotomy_firmware_test PRIVATE dichotomy_engine)
    add_test(NAME firmware COMMAND dichotomy_firmware_test)

    # Writes the engine's real MIDI stream to stdout; the mapper test (Node.js) feeds it through the Scripter mapper.
    add_executable(dichotomy_ccdump tests/ccdump.cpp)
    target_link_libraries(dichotomy_ccdump PRIVATE dichotomy_engine)

    find_program(NODE_EXE node)
    if(NODE_EXE)
        add_test(NAME mapper
                 COMMAND ${CMAKE_COMMAND} -E env DICHOTOMY_CCDUMP=$<TARGET_FILE:dichotomy_ccdump>
                         ${NODE_EXE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/mapper_test.js
                         ${CMAKE_SOURCE_DIR}/tools/mapper/Dichotomy-Mapper.js)
    endif()
endif()
