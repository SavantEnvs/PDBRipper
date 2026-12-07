#!/usr/bin/env bash
# mayhem/build.sh -- builds PDBRipper's console pipeline (qwinpdb.cpp + pdbprocess.cpp, the
# sources console_source.pro compiles besides main_console.cpp) on Linux against Qt5Core and the
# in-process DIA stand-in in mayhem/fakedia/ (msdia140.dll is a closed Windows COM DLL):
#   mayhem/out/fuzz_pdbripper             libFuzzer target (ASan+UBSan, DWARF 3)
#   mayhem/out/fuzz_pdbripper-standalone  run-once reproducer
#   mayhem/out/pdbripper_cli              pdbripperc-equivalent CLI, normal flags (test.sh oracle)
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
: "${STANDALONE_FUZZ_MAIN:?STANDALONE_FUZZ_MAIN must be set (provided by the base image)}"

cd "$SRC"
B=mayhem/build
O=mayhem/out
mkdir -p "$B/moc" "$B/fuzz" "$B/sa" "$B/test" "$O"

MOC=moc
command -v "$MOC" >/dev/null || MOC=/usr/lib/qt5/bin/moc
QT_CFLAGS=$(pkg-config --cflags Qt5Core)
QT_LIBS=$(pkg-config --libs Qt5Core)

# moc output only depends on the headers; regenerate (cheap, keeps re-runs correct after edits)
"$MOC" qwinpdb.h -o "$B/moc/moc_qwinpdb.cpp"
"$MOC" pdbprocess.h -o "$B/moc/moc_pdbprocess.cpp"

# -fshort-wchar: Windows wchar_t/BSTR are 16-bit and qwinpdb.cpp sizes its buffers for that.
# QT_FORCE_ASSERTS: keep Qt's inline container bounds checks (QList::at) live, so an
# out-of-range access in project code aborts instead of silently reading a neighbour.
COMMON="-std=c++17 -fPIC -fshort-wchar -DQT_FORCE_ASSERTS -I. -Imayhem/fakedia -Imayhem/fuzz_pdbripper $QT_CFLAGS"
SRCS="qwinpdb.cpp pdbprocess.cpp $B/moc/moc_qwinpdb.cpp $B/moc/moc_pdbprocess.cpp"

compile() {  # <objdir> <flags...>: compiles SRCS into objdir
    local dir=$1 f; shift
    for f in $SRCS; do
        $CXX "$@" -c "$f" -o "$dir/$(basename "${f%.cpp}").o"
    done
}

# 1) sanitized + DWARF-3 project objects, harness, standalone driver
# coverage instrumentation for the project objects (LIB_FUZZING_ENGINE only applies at link)
FUZZ_CFLAGS="-fsanitize=fuzzer-no-link"
compile "$B/fuzz" $COMMON $SANITIZER_FLAGS $DEBUG_FLAGS $FUZZ_CFLAGS
$CXX $COMMON $SANITIZER_FLAGS $DEBUG_FLAGS $FUZZ_CFLAGS -c mayhem/fuzz_pdbripper/fuzz_pdbripper.cpp -o "$B/fuzz/harness.o"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o "$B/fuzz/lsan_off.o"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$B/fuzz/standalone_main.o"
OBJS="$B/fuzz/qwinpdb.o $B/fuzz/pdbprocess.o $B/fuzz/moc_qwinpdb.o $B/fuzz/moc_pdbprocess.o $B/fuzz/harness.o $B/fuzz/lsan_off.o"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE $OBJS $QT_LIBS -o "$O/fuzz_pdbripper"

# the standalone reproducer gets its own objects without SanCov, so it also links when
# SANITIZER_FLAGS is empty (no sanitizer runtime to provide the coverage callbacks)
compile "$B/sa" $COMMON $SANITIZER_FLAGS $DEBUG_FLAGS
$CXX $COMMON $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/fuzz_pdbripper/fuzz_pdbripper.cpp -o "$B/sa/harness.o"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$B/fuzz/standalone_main.o" "$B/sa/qwinpdb.o" "$B/sa/pdbprocess.o" \
    "$B/sa/moc_qwinpdb.o" "$B/sa/moc_pdbprocess.o" "$B/sa/harness.o" "$B/fuzz/lsan_off.o" $QT_LIBS \
    -o "$O/fuzz_pdbripper-standalone"

# 2) the functional-test CLI with normal flags
compile "$B/test" $COMMON -O1 $COVERAGE_FLAGS
$CXX $COMMON -O1 $COVERAGE_FLAGS -c mayhem/test/pdbripper_cli.cpp -o "$B/test/cli.o"
$CXX $COVERAGE_FLAGS "$B/test/qwinpdb.o" "$B/test/pdbprocess.o" "$B/test/moc_qwinpdb.o" \
    "$B/test/moc_pdbprocess.o" "$B/test/cli.o" $QT_LIBS -o "$O/pdbripper_cli"

echo "built: $(ls "$O")"
