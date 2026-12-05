cmake_minimum_required(VERSION 3.20)
project(ps4guard_daemon VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(PS4GUARD_ENABLE_SANITIZERS "Enable ASan and UBSan for host testing" ON)
option(PS4GUARD_DRY_RUN "Build PS4 daemon in safe Dry-Run mode (no app termination)" ON)

if(PS4)
    # ASan/UBSan runtimes are host-only and unavailable on Orbis OS.
    set(PS4GUARD_ENABLE_SANITIZERS OFF)
endif()

set(PS4GUARD_DEPS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.env/deps")
set(PS4GUARD_DEPS_INCLUDE "$ENV{PS4GUARD_DEPS_INCLUDE}")
if(NOT PS4GUARD_DEPS_INCLUDE)
    set(PS4GUARD_DEPS_INCLUDE "${PS4GUARD_DEPS_ROOT}/include")
endif()

# Isolated third-party C99 crypto library (Argon2id + BLAKE2b + constant-time verify).
add_library(monocypher STATIC
    "${PS4GUARD_DEPS_ROOT}/src/monocypher/monocypher.c"
)
set_target_properties(monocypher PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
target_include_directories(monocypher PRIVATE "${PS4GUARD_DEPS_INCLUDE}/monocypher")
if(PS4GUARD_ENABLE_SANITIZERS)
    target_compile_options(monocypher PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
endif()

add_library(ps4guard_core STATIC
    src/api/api_router.cpp
    src/api/http_server.cpp
    src/engine/clock_guard.cpp
    src/engine/guard_engine.cpp
    src/hal/posix_fs.cpp
    src/hal/sfo_parser.cpp
    src/runtime/daemon_runtime.cpp
    src/security/auth_manager.cpp
    src/security/monocypher_crypto.cpp
    src/storage/json_codec.cpp
    src/storage/state_store.cpp
)

target_link_libraries(ps4guard_core PUBLIC monocypher)

target_include_directories(ps4guard_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

# Mark third-party headers as SYSTEM so strict warnings apply only to our code.
target_include_directories(ps4guard_core
    SYSTEM PUBLIC
        "${PS4GUARD_DEPS_INCLUDE}"
)

target_compile_options(ps4guard_core PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Wconversion
    -Wshadow
)

if(PS4)
    target_compile_definitions(ps4guard_core PUBLIC PS4GUARD_TARGET_PS4=1)

    add_executable(ps4guard_ps4
        src/hal/orbis_hal.cpp
        ps4/main.cpp
    )
    set_target_properties(ps4guard_ps4 PROPERTIES OUTPUT_NAME "ps4guard.elf")
    target_link_libraries(ps4guard_ps4 PRIVATE
        ps4guard_core
        SceUserService
        SceSystemService
        SceRandom
    )
    target_compile_options(ps4guard_ps4 PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wshadow
    )
    if(PS4GUARD_DRY_RUN)
        target_compile_definitions(ps4guard_ps4 PRIVATE PS4GUARD_DRY_RUN_ENABLED=1)
    endif()
else()
    find_package(Threads REQUIRED)

    if(PS4GUARD_ENABLE_SANITIZERS)
        target_compile_options(ps4guard_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(ps4guard_core PUBLIC -fsanitize=address,undefined)
    endif()

    add_executable(ps4guard_sim
        sim/main.cpp
    )
    target_link_libraries(ps4guard_sim PRIVATE ps4guard_core)
    target_compile_options(ps4guard_sim PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wshadow
    )

    add_executable(ps4guard_host
        host/main.cpp
    )
    target_link_libraries(ps4guard_host PRIVATE ps4guard_core)
    target_compile_options(ps4guard_host PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wshadow
    )

    enable_testing()

    add_executable(ps4guard_engine_tests
        tests/engine_tests.cpp
    )
    target_link_libraries(ps4guard_engine_tests PRIVATE ps4guard_core)
    target_compile_options(ps4guard_engine_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wshadow
    )
    add_test(NAME engine_unit_tests COMMAND ps4guard_engine_tests)

    add_executable(ps4guard_storage_tests
        tests/storage_tests.cpp
    )
    target_link_libraries(ps4guard_storage_tests PRIVATE ps4guard_core)
    target_compile_options(ps4guard_storage_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wshadow
    )
    add_test(NAME storage_unit_tests COMMAND ps4guard_storage_tests)

    add_executable(ps4guard_auth_tests
        tests/auth_tests.cpp
    )
    target_link_libraries(ps4guard_auth_tests PRIVATE ps4guard_core)
    target_compile_options(ps4guard_auth_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wshadow
    )
    add_test(NAME auth_unit_tests COMMAND ps4guard_auth_tests)

    add_executable(ps4guard_api_tests
        tests/api_tests.cpp
    )
    target_link_libraries(ps4guard_api_tests PRIVATE ps4guard_core Threads::Threads)
    target_compile_options(ps4guard_api_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wshadow
    )
    add_test(NAME api_integration_tests COMMAND ps4guard_api_tests)
endif()