set(BCAUTH_ARGON2_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/argon2")

add_library(bcauth_argon2 STATIC
    "${BCAUTH_ARGON2_DIR}/src/argon2.c"
    "${BCAUTH_ARGON2_DIR}/src/core.c"
    "${BCAUTH_ARGON2_DIR}/src/encoding.c"
    "${BCAUTH_ARGON2_DIR}/src/ref.c"
    "${BCAUTH_ARGON2_DIR}/src/blake2/blake2b.c"
)

target_include_directories(bcauth_argon2
    PUBLIC "${BCAUTH_ARGON2_DIR}/include"
    PRIVATE
        "${BCAUTH_ARGON2_DIR}/src"
        "${BCAUTH_ARGON2_DIR}/src/blake2"
)

target_compile_definitions(bcauth_argon2 PRIVATE ARGON2_NO_THREADS)
set_target_properties(bcauth_argon2 PROPERTIES
    C_STANDARD 99
    C_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)
