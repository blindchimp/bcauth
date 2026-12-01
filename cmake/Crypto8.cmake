if(NOT EXISTS "${BCAUTH_CRYPTO8_DIR}/gcm.cpp")
    message(FATAL_ERROR
        "Crypto8 sources not found at '${BCAUTH_CRYPTO8_DIR}'. "
        "Set BCAUTH_CRYPTO8_DIR to the dwyco/bld/crypto8 directory.")
endif()

set(BCAUTH_CRYPTO8_SOURCES
    allocate.cpp
    algparam.cpp
    asn.cpp
    authenc.cpp
    base64.cpp
    basecode.cpp
    bfinit.cpp
    blowfish.cpp
    channels.cpp
    cpu.cpp
    cryptlib.cpp
    dh2.cpp
    dh.cpp
    dll.cpp
    files.cpp
    filters.cpp
    fips140.cpp
    gcm.cpp
    gf2n.cpp
    gfpcrypt.cpp
    hex.cpp
    hmac.cpp
    hrtimer.cpp
    integer.cpp
    iterhash.cpp
    md5.cpp
    misc.cpp
    modes.cpp
    mqueue.cpp
    nbtheory.cpp
    oaep.cpp
    osrng.cpp
    pubkey.cpp
    queue.cpp
    randpool.cpp
    rdtables.cpp
    rijndael.cpp
    rng.cpp
    sha.cpp
    sha3.cpp
    strciphr.cpp
    keccak.cpp
    keccak_core.cpp
    ecp.cpp
    ec2n.cpp
    primetab.cpp
    xed25519.cpp
    donna_32.cpp
    donna_64.cpp
)

set(BCAUTH_CRYPTO8_ABSOLUTE_SOURCES)
foreach(source IN LISTS BCAUTH_CRYPTO8_SOURCES)
    list(APPEND BCAUTH_CRYPTO8_ABSOLUTE_SOURCES "${BCAUTH_CRYPTO8_DIR}/${source}")
endforeach()

add_library(bcauth_crypto8 STATIC ${BCAUTH_CRYPTO8_ABSOLUTE_SOURCES})

target_include_directories(bcauth_crypto8 PUBLIC "${BCAUTH_CRYPTO8_DIR}")
target_compile_definitions(bcauth_crypto8 PUBLIC CRYPTOPP_DISABLE_ASM)
target_compile_definitions(bcauth_crypto8 PRIVATE NDEBUG)
set_target_properties(bcauth_crypto8 PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)
