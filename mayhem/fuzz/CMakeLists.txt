# Out-of-tree CMake project for the fuzz harnesses. It reuses upstream's own per-library
# CMakeLists (src/lib/*, src/third_party_lib/*) but not the top-level one, whose
# `set(CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE)` would make every static lib LTO bitcode.
cmake_minimum_required(VERSION 3.10)
project(libcimbar_fuzz CXX C)
set(CMAKE_CXX_STANDARD 17)
set(DISABLE_TESTS 1)
get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
find_package(OpenCV REQUIRED)
include_directories(${OpenCV_INCLUDE_DIRS} ${ROOT}/src/lib ${ROOT}/src/third_party_lib)
set(OPENCV_LIBS opencv_calib3d opencv_imgcodecs opencv_imgproc opencv_photo opencv_core)
foreach(d lib/cimb_translator lib/extractor third_party_lib/libcorrect third_party_lib/wirehair third_party_lib/zstd)
  add_subdirectory(${ROOT}/src/${d} build/${d})
endforeach()
# wirehair deliberately packs its PeelRow/PeelRefs/uint32 fields at unaligned offsets in one byte
# buffer (fine on x86/ARM64); UBSan's alignment check fires on every encode/decode. Relax only that
# one check, only for wirehair's own sources; ASan and the rest of UBSan stay on and halting.
target_compile_options(wirehair PRIVATE -fno-sanitize=alignment)
# Upstream's wirehair CMakeLists appends -march=native, which bakes the build host's CPU features
# (AVX2/AVX-512) into gf256; the Mayhem workers' CPUs then die with SIGILL in gf256_self_test on the
# first input. Pin a portable ISA level instead (the later -march wins).
target_compile_options(wirehair PRIVATE -march=x86-64-v2)
set(CIMBAR_LIBS cimb_translator extractor correct_static wirehair zstd ${OPENCV_LIBS})

add_library(standalone_main OBJECT ${STANDALONE_MAIN})
set_source_files_properties(${STANDALONE_MAIN} PROPERTIES LANGUAGE C)

function(cimbar_fuzzer name src defs extra_srcs)
  add_executable(${name} ${src} ${extra_srcs} ${LSAN_OFF})
  target_compile_definitions(${name} PRIVATE ${defs})
  target_link_libraries(${name} ${CIMBAR_LIBS})
  target_link_options(${name} PRIVATE ${FUZZ_ENGINE})
  add_executable(${name}-standalone ${src} ${extra_srcs} ${LSAN_OFF} $<TARGET_OBJECTS:standalone_main>)
  target_compile_definitions(${name}-standalone PRIVATE ${defs})
  target_link_libraries(${name}-standalone ${CIMBAR_LIBS})
endfunction()

set(H ${CMAKE_CURRENT_SOURCE_DIR}/../harnesses)
cimbar_fuzzer(fuzz_decode_nodeskew ${H}/fuzz_decode_image.cpp "FUZZ_NO_DESKEW=1" "")
cimbar_fuzzer(fuzz_decode_extract ${H}/fuzz_decode_image.cpp "FUZZ_NO_DESKEW=0" "")
cimbar_fuzzer(fuzz_fountain_decode ${H}/fuzz_fountain_decode.cpp "" "")
cimbar_fuzzer(fuzz_scan_extract_decode ${H}/fuzz_scan_extract_decode.cpp "" "${ROOT}/src/lib/cimbar_js/cimbar_recv_js.cpp")
cimbar_fuzzer(fuzz_encode_roundtrip ${H}/fuzz_encode_roundtrip.cpp "" "")
