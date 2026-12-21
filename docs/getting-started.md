# irioCoreCpp getting-started guide

How to go from a clone of the repository to compiled, running code — without
hardware. This guide corresponds to commit
`3a5d882cf5a56b2d21d4edff4b0a459ddd02f688` (`main` branch, VERSION 2.1.0) of
https://github.com/i2a2/irioCoreCpp, and every command in it was actually
executed (see the "Verified environment" section).

- What does this project do and how is it organized? → [docs/architecture.md](architecture.md)
- Upstream README (RPM packaging, NI package repo, XML test suites) → [../README.md](../README.md)
- Quick troubleshooting for the failures most likely to hit a newcomer → §11 below

## 1. What this project is

irioCoreCpp is a C++11 library for programming NI CompactRIO / FlexRIO /
R-Series devices: it parses LabVIEW bitfiles (`.lvbitx`), opens a NiFpga
session against the RIO device, and exposes typed "terminals" (analog
inputs/outputs, DMA acquisition, signal generation, Camera Link) to read and
write the FPGA's registers. Three artifacts, three layers:

| Artifact | Role |
|---|---|
| `libbfp` | BitFile Parser: `.lvbitx` XML → register/DMA maps |
| `libirioCoreCpp` | Main C++ library (namespace `irio`, facade `irio::Irio`) |
| `libirioCore` | C-compatible wrapper (`irio_*`, `extern "C"`) over the C++ layer |

The build system is **GNU Make** (not CMake); Maven (`pom.xml`) only provides
CODAC packaging metadata.

## 2. Verified environment

| Field | Value |
|---|---|
| OS | Debian GNU/Linux 13 (trixie), WSL2, x86_64 |
| Compiler | gcc/g++ 14.2.0 |
| Make | GNU Make 4.4.1 |
| Repo / commit | i2a2/irioCoreCpp @ `3a5d882` (2024-10-15), VERSION 2.1.0 |
| Driver mode | **CCS** (`IRIOCORECPP_CCS_VERSION=1`, ITER driver `m-kmod-nirio`) |

**Two build modes** (see `src/main/c++/irioCoreCpp/Makefile`):

- **NI mode (default)**: links the system `nisyscfg` + `niflexrio`. It needs
  the NI packages (`ni-syscfg-devel`, `ni-flexrio-modulario-libs-devel`), which
  **only exist for RHEL** with the NI repository configured. It cannot be built
  on Debian/WSL (`nisyscfg/nisyscfg.h` is missing — a real failure observed
  during verification).
- **CCS mode** (`IRIOCORECPP_CCS_VERSION=1`): `-DCCS_VERSION`, links `NiFpga`
  from `$(CODAC_ROOT)/lib`. This is the path verified in this guide and the
  only one buildable without the NI packages.

The paths used below (replace them with your own):

```bash
export W=$HOME/irio-work                     # work root (replace with your own)
export REPO=$W/irioCoreCpp                   # clone of the repo
export NIRIO=/opt/iriov2/m-kmod-nirio        # your m-kmod-nirio checkout (CCS staging only)
export CODAC_ROOT=$W/coda_root               # staged driver headers + libs (§5)
export CBUILD=$W/coda_build                  # intermediate objects for the staging
```

## 3. Prerequisites

| Dependency | Debian | RHEL/Fedora | Required? | Use |
|---|---|---|---|---|
| rsync | `rsync` | `rsync` | Yes (`copy` recipe) | copies `src/` → `target/` |
| pugixml | `libpugixml-dev` | `pugixml-devel` | Yes | XML parsing in bfp |
| g++/make/bash/python3 | system | system | Yes | compilation, test.sh |
| GoogleTest ≤1.12.x | `libgtest-dev`* | `gtest-devel` | Tests only | *≥1.13 requires C++14/17 and breaks `-std=c++11`; see §8 |
| cpplint | `pip install cpplint` | idem | `make verify` only | style |
| ni-syscfg-devel / ni-flexrio-modulario-libs-devel | — | NI repo | **NI** mode only | not available on Debian |
| ITER NiFpga driver (headers+libs) | via `CODAC_ROOT` | idem | **CCS** mode only | staging from `m-kmod-nirio` (§5) |

There are no git submodules and no `third_party/`: FFF (the mocking framework
used by the unit tests) and `NiFpga_CD` are vendored in the repo.

## 4. Step 1 — Get the repository

```bash
git clone https://github.com/i2a2/irioCoreCpp.git
cd irioCoreCpp
git checkout 3a5d882cf5a56b2d21d4edff4b0a459ddd02f688   # commit of this guide (main, 2024-10-15)
```

## 5. Step 2 (CCS mode) — Stage CODAC_ROOT

CCS mode needs the ITER driver's headers and libraries. They are staged from an
`m-kmod-nirio` checkout (no official CODAC package required):

```bash
LIB=$NIRIO/src/main/c/lib; INC=$NIRIO/src/main/c/include; DRVINC=$NIRIO/src/main/c/driver/include
mkdir -p $CODAC_ROOT/include $CODAC_ROOT/lib $CBUILD/nifpga $CBUILD/niflexrio

# 5.1 headers
cp -f $INC/NiFpga.h $INC/niflexrio.h $LIB/NiFlexRioErrors.h $CODAC_ROOT/include/

# 5.2 libNiFpga.so (14 sources + libb64; the .mak declares boost_system/boost_filesystem
#     but the sources do not use Boost — they are dropped)
for s in Bitfile DeviceFile DeviceInfo Fifo FifoInfo FileLock NiFpga PersonalityBlob \
         RegisterInfo ResourceInfo Session Status SysfsFile Type; do
  g++ -std=c++11 -fPIC -O2 -pthread -I"$LIB" -I"$INC" -I"$DRVINC" -c "$LIB/$s.cpp" -o "$CBUILD/nifpga/$s.o"
done
g++ -std=c++11 -fPIC -O2 -pthread -I"$LIB" -I"$INC" -I"$DRVINC" -c "$LIB/libb64/cdecode.cpp" -o "$CBUILD/nifpga/cdecode.o"
g++ -shared -pthread -o "$CODAC_ROOT/lib/libNiFpga.so" $CBUILD/nifpga/*.o

# 5.3 libniflexrio.so
for s in niflexrio DeviceFile DeviceInfo SysfsFile Status; do
  g++ -std=c++11 -fPIC -O2 -pthread -I"$LIB" -I"$INC" -I"$DRVINC" -c "$LIB/$s.cpp" -o "$CBUILD/niflexrio/$s.o"
done
g++ -shared -pthread -o "$CODAC_ROOT/lib/libniflexrio.so" $CBUILD/niflexrio/*.o -L"$CODAC_ROOT/lib" -lNiFpga

# 5.4 pugixml v1.14 (used by bfp; its headers also go to CODAC_ROOT/include
#     because irioCoreCpp and the tests include bfp/register.h)
cd $CBUILD
for f in pugixml.hpp pugiconfig.hpp pugixml.cpp; do
  curl -fsSL -O "https://raw.githubusercontent.com/zeux/pugixml/v1.14/src/$f"
done
cp -f pugixml.hpp pugiconfig.hpp $CODAC_ROOT/include/
g++ -std=c++11 -fPIC -O2 -I"$CODAC_ROOT/include" -c pugixml.cpp -o pugixml.o
g++ -shared -o "$CODAC_ROOT/lib/libpugixml.so" pugixml.o
```

Expected result: `OK`/no errors, and in `$CODAC_ROOT`:
`include/{NiFpga.h,niflexrio.h,NiFlexRioErrors.h,pugixml.hpp,pugiconfig.hpp}` +
`lib/{libNiFpga.so,libniflexrio.so,libpugixml.so}`. (Time: <1 min.)

> On a system with `libpugixml-dev` installed you can use the system pugixml
> and skip 5.4; the headers must still be findable (package or your own `-I`).

## 6. Step 3 — Build the libraries (CCS mode)

### 6.1 Clean and copy

```bash
cd $REPO
make clean                 # rm -rf target/ — MANDATORY before switching modes
make copy                  # rsync -a --inplace src/ target/
```

> `make clean` is mandatory: a previous build in NI mode leaves `NiFpga_CD`
> headers (with a `NiFpga.h` that types `NiFpga_Session` as `uint32_t`) in
> `target/includes/irioCoreCpp/`, which shadow the CCS header and produce
> `conflicting declaration 'typedef uintptr_t NiFpga_Session'`.

### 6.2 Libraries (at module level, in the order bfp → irioCoreCpp → irioCore)

```bash
FF="-include cstdint -include array"          # workaround for gcc>=13; C++ ONLY (never in CFLAGS of C code)
CCS="-DCCS_VERSION"                            # mandatory: command-line overrides replace the Makefile's +=
CXX="-c -Wall -Wextra -Wpedantic -Wshadow -fPIC -std=c++11 -O3"
C="-c -Wall -Wextra -Wpedantic -Wshadow -fPIC -O3"
COMMON="IRIOCORECPP_CCS_VERSION=1 CODAC_ROOT=$CODAC_ROOT VERSION=2.1.0"

# bfp: override INCLUDE_DIRS/LIBRARY_DIRS (its Makefile leaves LIBRARY_DIRS empty
# and links -lpugixml with no search path)
make -C target/main/c++/bfp $COMMON \
  CCFLAGS="$CXX $FF $CCS" CFLAGS="$C $FF $CCS" \
  INCLUDE_DIRS="./include ../irioCoreCpp/include $CODAC_ROOT/include" \
  LIBRARY_DIRS="$CODAC_ROOT/lib"

make -C target/main/c++/irioCoreCpp $COMMON CCFLAGS="$CXX $FF $CCS" CFLAGS="$C $FF $CCS"
make -C target/main/c++/irioCore    $COMMON CCFLAGS="$CXX $FF $CCS" CFLAGS="$C $FF $CCS"
```

Verified result (exit 0): `target/lib/{libbfp,libirioCoreCpp,libirioCore}.{so,a}`
(6 files). Measured time: **16 s** (bfp 1 s + irioCoreCpp 12 s + irioCore 3 s,
20 cores, clean build).

Notes:
- `VERSION=2.1.0` is needed at module level: irioCore's Makefile falls back to
  `mvn` to extract it from the pom and dies on machines without Maven.
- **Do not use `make -j`**: `copy_includes` and `update_irio_version` (sed -i)
  of irioCore's Makefile are parallel prerequisites and run in parallel →
  intermittent `cp: cannot stat './include/sedXXXXXX'`.
- A root-level build (`make compile` with global overrides) does NOT work for
  bfp (`LIBRARY_DIRS` empty → `ld: cannot find -lpugixml`); that is why the
  verified flow is at module level.

### 6.3 Library verification

```bash
strings target/lib/libirioCoreCpp.so | grep -c 'sys/class/nirio'   # → 1 (CCS discovery via sysfs)
strings target/lib/libirioCoreCpp.so | grep -ci nisyscfg           # → 0
LD_LIBRARY_PATH=target/lib:$CODAC_ROOT/lib ldd target/lib/libirioCore.so
# → libbfp.so, libniflexrio.so, libNiFpga.so, libpugixml.so resolved, no "not found"
```

## 7. Step 4 — Minimal example: compile and run

`examples/minimal.cpp` exercises the **first stage of the main use case**:
parsing the bitfile with `irio::bfp::BFP` (the step every `irio::Irio` session
starts with), listing the bitfile's registers and DMAs, and demonstrating the
name lookups (and the `ResourceNotFoundError` error) used by irioCoreCpp's
terminals. The second stage — opening a session on a real RIO device —
requires hardware and the NiFpga driver; the example points it out at the end.

Compile (from the repository root, with the libraries already built in §6):

```bash
g++ -std=c++11 -O2 -Wall -Wextra -Wpedantic -Wshadow -include cstdint \
    -Itarget/includes/bfp -Itarget/includes/irioCoreCpp -I"$CODAC_ROOT/include" \
    examples/minimal.cpp -o target/minimal \
    -Ltarget/lib -L"$CODAC_ROOT/lib" -lbfp -lpugixml \
    -Wl,-rpath,"$PWD/target/lib" -Wl,-rpath,"$CODAC_ROOT/lib"
```

> `-include cstdint` is required with gcc ≥13: the legacy bfp headers
> (`fpgatypes.h`, `elemtypes.h`, `resource.h`) use `std::uint32_t` without
> including `<cstdint>`; the project's own Makefiles apply the same
> workaround. Without it, compilation fails with
> `'uint32_t' in namespace 'std' does not name a type`.

Run (from the repository root; by default it uses a test bitfile shipped with
the repo — FlexRIO 7965, CPU DAQ profile — or the path passed as argument):

```bash
./target/minimal
./target/minimal path/to/other_bitfile.lvbitx
```

**Real captured output** (Debian 13 WSL2, gcc 14.2.0, commit `3a5d882`, exit 0):

```text
irioCoreCpp — minimal example: bitfile parsing with bfp
=========================================================

[1] Bitfile parsed successfully
    path:      src/test/resources/7965/NiFpga_FlexRIO_CPUDAQ_7965.lvbitx
    version:   4.0
    signature: D565EA6C52341709D5B37989234486B6

[2] Registers found: 55
    NAME                     DIR         TYPE   ADDRESS    ELEMS
    AI0                      Indicator  I32    0x0000008C 1   [Indicator]
    AI1                      Indicator  I32    0x00000088 1   [Indicator]
    AO0                      Control    I32    0x0000007C 1   [Control]
    AO1                      Control    I32    0x00000078 1   [Control]
    AOEnable0                Control    Bool   0x0000006E 1   [Control]
    AOEnable1                Control    Bool   0x0000006A 1   [Control]
    DAQStartStop             Control    Bool   0x000000BA 1   [Control]
    DI0                      Indicator  Bool   0x00000056 1   [Indicator]
    DI1                      Indicator  Bool   0x00000052 1   [Indicator]
    DMATtoHOSTBlockNWords    Indicator  U16    0x00000000 2   [ArrayIndicator]
    DMATtoHOSTEnable0        Control    Bool   0x000000A2 1   [Control]
    DMATtoHOSTEnable1        Control    Bool   0x00000092 1   [Control]
    DMATtoHOSTFrameType      Indicator  U8     0x000000AA 2   [ArrayIndicator]
    DMATtoHOSTNCh            Indicator  U16    0x000000AC 2   [ArrayIndicator]
    DMATtoHOSTOverflows      Indicator  U16    0x0000009A 1   [Indicator]
    DMATtoHOSTSampleSize     Indicator  U8     0x000000A6 2   [ArrayIndicator]
    DMATtoHOSTSamplingRate0  Control    U16    0x0000009E 1   [Control]
    DMATtoHOSTSamplingRate1  Control    U16    0x00000096 1   [Control]
    DO0                      Control    Bool   0x00000066 1   [Control]
    DO1                      Control    Bool   0x00000062 1   [Control]
    DebugMode                Control    Bool   0x000000B6 1   [Control]
    DevProfile               Indicator  U8     0x000000BE 1   [Indicator]
    DevQualityStatus         Indicator  U8     0x000000C6 1   [Indicator]
    DevTemp                  Indicator  I16    0x000000C2 1   [Indicator]
    FPGAVIversion            Indicator  U8     0x000000DA 2   [ArrayIndicator]
    Fref                     Indicator  U32    0x000000C8 1   [Indicator]
    InitDone                 Indicator  Bool   0x000000D6 1   [Indicator]
    InsertedIOModuleID       Indicator  U32    0x000000D0 1   [Indicator]
    PXIIN0                   Indicator  Bool   0x00000042 1   [Indicator]
    PXIIN1                   Indicator  Bool   0x0000003A 1   [Indicator]
    PXIOUT0                  Control    Bool   0x00000046 1   [Control]
    PXIOUT1                  Control    Bool   0x0000003E 1   [Control]
    Platform                 Indicator  U8     0x000000B2 1   [Indicator]
    RIOAdapterCorrect        Indicator  Bool   0x000000CE 1   [Indicator]
    SGAmp0                   Control    U16    0x00000032 1   [Control]
    SGAmp1                   Control    U16    0x0000001A 1   [Control]
    SGFref0                  Indicator  U32    0x0000001C 1   [Indicator]
    SGFref1                  Indicator  U32    0x00000004 1   [Indicator]
    SGFreq0                  Control    U32    0x0000002C 1   [Control]
    SGFreq1                  Control    U32    0x00000014 1   [Control]
    SGNo                     Indicator  U8     0x00000036 1   [Indicator]
    SGPhase0                 Control    U32    0x00000028 1   [Control]
    SGPhase1                 Control    U32    0x00000010 1   [Control]
    SGSignalType0            Control    U8     0x00000022 1   [Control]
    SGSignalType1            Control    U8     0x0000000A 1   [Control]
    SGUpdateRate0            Control    U32    0x00000024 1   [Control]
    SGUpdateRate1            Control    U32    0x0000000C 1   [Control]
    auxAI0                   Indicator  I32    0x00000084 1   [Indicator]
    auxAI1                   Indicator  I32    0x00000080 1   [Indicator]
    auxAO0                   Control    I32    0x00000074 1   [Control]
    auxAO1                   Control    I32    0x00000070 1   [Control]
    auxDI0                   Indicator  Bool   0x0000004E 1   [Indicator]
    auxDI1                   Indicator  Bool   0x0000004A 1   [Indicator]
    auxDO0                   Control    Bool   0x0000005E 1   [Control]
    auxDO1                   Control    Bool   0x0000005A 1   [Control]

[3] DMAs found: 2
    NAME                     NUMBER  DIRECTION  TYPE
    DMATtoHOST0              1       TtoH       U64
    DMATtoHOST1              0       TtoH       U64

[4] Named lookups:
    Platform -> 0x000000B2 (U8, Indicator)
    DevProfile -> 0x000000BE (U8, Indicator)
    FPGAVIversion -> 0x000000DA (U8, Indicator)
    InitDone -> 0x000000D6 (Bool, Indicator)
    Fref -> 0x000000C8 (U32, Indicator)
    NoSuchRegister -> NOT FOUND (NoSuchRegister not found)

[5] Next step — the full use case (requires a RIO device
    and the NiFpga driver, NI or CODAC/CCS mode):

        irio::Irio irio(bitfilePath, "0x<RIOSerial>", "V9.9");
        irio.startFPGA();                              // run the FPGA VI
        std::int32_t value = irio.getTerminalsAnalog().getAI(0);

    See docs/getting-started.md and docs/architecture.md.
```

Error behavior (verified): with a nonexistent path the example prints
`error: Error parsing <path>. Error: File was not found` plus a usage hint and
exits with code 1 (the library throws
`irio::errors::BFPParseBitfileError`; the example catches it).

## 8. Step 5 — Run the tests

The unit tests **need no hardware**: the NiFpga driver is mocked with FFF
(vendored). The *functional* tests (`test_irioCore`, `test_irioCoreCpp`) do
require a real RIO device.

### 8.1 GoogleTest

googletest ≥1.13 requires C++14/17 and breaks the tests' compilation
(`-std=c++11`). Use **1.12.0** (the last C++11-compatible one):

```bash
cd $W
git clone --depth 1 --branch v1.12.0 https://github.com/google/googletest.git
cmake -S googletest -B gtest-build -DCMAKE_INSTALL_PREFIX=$W/deps/prefix -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=11
cmake --build gtest-build -j && cmake --install gtest-build
# → $W/deps/prefix/{include/gtest,lib/libgtest.a}
```

On a system with `libgtest-dev`/`gtest-devel` already installed this step is
not needed (the test Makefiles link `-lgtest` from the default paths).

### 8.2 Compile and run the suite (root level)

With the libraries already built (§6), a single command compiles the test
binaries and the legacy C examples and runs the unit suite:

```bash
export CPLUS_INCLUDE_PATH=$W/deps/prefix/include:$CODAC_ROOT/include   # gtest + pugixml
export LIBRARY_PATH=$W/deps/prefix/lib                                 # gtest
export PATH=$W/deps/prefix/usr/bin:$PATH                               # rsync (if not on the system)

IRIOCORECPP_CCS_VERSION=1 CODAC_ROOT=$CODAC_ROOT make test SkipVerify=1 \
  CCFLAGS="-c -Wall -Wextra -Wpedantic -Wshadow -fPIC -std=c++11 -O0 -g -include cstdint -include array -DCCS_VERSION" \
  CFLAGS="-Wall -O0 -g -D_GNU_SOURCE"
```

**Do not use `-j`** (`copy_includes` vs `sed -i` race, see §11). Verified
result (exit 0, measured time 32 s):

```text
===================================== BFP ======================================
PASS - Passed 7/7
================================= irioCoreUnit =================================
PASS - Passed 146/146
=============================== irioCoreCppUnit ================================
PASS - Passed 158/158
TEST STAGE SUCCESS!
```

Total: **311/311 PASS** without hardware.

If everything is already compiled, the suite can be relaunched directly:

```bash
cd $REPO/target/test
./test.sh test-suites/irioCoreAllUnit.xml
```

The results end up in `target/test/test-results/*.xml`.

### 8.3 Run a single test

```bash
# Way 1: gtest directly (from the binary's directory: the rpaths are relative)
cd $REPO/target/test/c++/unittests/irioCoreCpp
./test_ut_irioCoreCpp --gtest_filter='AnalogTests.TerminalsAnalog'
# → [  PASSED  ] 1 test.

# Way 2: automate_GT.py (from target/test; -s is mandatory in command-line mode)
cd $REPO/target/test
python3 automate_GT.py -b c++/unittests/irioCoreCpp/test_ut_irioCoreCpp \
  -s 0x00000000 -f 'AnalogTests.TerminalsAnalog' -S
# → PASS - Passed 1/1
```

List the available tests: `./test_ut_irioCoreCpp --gtest_list_tests` (from the
binary's directory). The functional suites are enabled with
`AddTestsFunctionalIrioCore=1` / `AddTestsFunctionalIrioCoreCpp=1` and need
hardware (env vars `RIODevice`, `RIOSerial`; see the upstream README).

## 9. Step 6 — Install

```bash
IRIOCORECPP_CCS_VERSION=1 CODAC_ROOT=$CODAC_ROOT \
  make install InstallDir=$W/stage-install SkipVerify=1 \
  CCFLAGS="-c -Wall -Wextra -Wpedantic -Wshadow -fPIC -std=c++11 -O0 -g -include cstdint -include array -DCCS_VERSION" \
  CFLAGS="-Wall -O0 -g -D_GNU_SOURCE"
```

`install` has `compile` and `test` as prerequisites (incremental).
Verified result: **46 files** in `$W/stage-install`:

```text
stage-install/
├── lib/    libbfp.{a,so}  libirioCoreCpp.{a,so}  libirioCore.{a,so}
└── include/
    ├── irioCore/       irioDriver.h irioError.h irioDataTypes.h irioHandler*.h ...
    ├── irioCoreCpp/    irioCoreCpp.h modules.h errorsIrio.h ... + terminals/
    └── bfp/            bfp headers (bfp.h, register.h, dma.h, ...)
```

Without `InstallDir`, the default destination is `/usr/local`, or the value of
`CODAC_ROOT` if it is defined (root Makefile). The installed headers carry the
real version substituted in (`IRIOCORECPPVERSION = "2.1.0"`; the ones in the
checkout contain the placeholder `{IRIOVERSIONVALUE}` that the build replaces
with `sed`).

## 10. Common tasks

### 10.1 Add the library to an existing CMake project

**The project does NOT provide CMake support**: there is no `CMakeLists.txt`,
no `*-config.cmake`, and no exported targets (the system is GNU Make). So
`find_package(irioCoreCpp)` does not work, and `add_subdirectory` neither
(there is no CMake project to add). The practical way is to point CMake at an
installed prefix (§9) with an *imported target*:

```cmake
# irioCoreCpp does not ship a CMake package-config: define the target by hand
# over an installed prefix (make install InstallDir=...).
set(IRIO_ROOT /usr/local)   # or the prefix where the libs were installed

add_library(irio::irioCoreCpp SHARED IMPORTED)
set_target_properties(irio::irioCoreCpp PROPERTIES
  IMPORTED_LOCATION             ${IRIO_ROOT}/lib/libirioCoreCpp.so
  INTERFACE_INCLUDE_DIRECTORIES ${IRIO_ROOT}/include/irioCoreCpp)

add_library(irio::bfp SHARED IMPORTED)
set_target_properties(irio::bfp PROPERTIES
  IMPORTED_LOCATION             ${IRIO_ROOT}/lib/libbfp.so
  INTERFACE_INCLUDE_DIRECTORIES ${IRIO_ROOT}/include/bfp)

# C wrapper (optional):
add_library(irio::irioCore SHARED IMPORTED)
set_target_properties(irio::irioCore PROPERTIES
  IMPORTED_LOCATION             ${IRIO_ROOT}/lib/libirioCore.so
  INTERFACE_INCLUDE_DIRECTORIES ${IRIO_ROOT}/include/irioCore)

target_link_libraries(mi_app PRIVATE irio::irioCoreCpp)
```

Verified notes:
- The headers are included relatively (`#include "platforms.h"`,
  `#include "terminals/terminals.h"`), so the include directory must be
  `include/irioCoreCpp` (and `include/bfp` for `bfp.h`), not the parent.
- `libirioCoreCpp.so` declares `DT_NEEDED` on `libbfp.so`, `libNiFpga.so` and
  `libniflexrio.so`; `libbfp.so` on `libpugixml.so`. These libs are **not
  installed** by `make install`: they must be on `LD_LIBRARY_PATH`, on the
  executable's rpath, or linked additionally with `-L` (verified: the §7
  example also compiles and runs against the installed tree).
- In CCS mode, `NiFpga_Session` is `uintptr_t` (CODAC header); mixing a
  library built in NI mode with a CCS consumer is an ABI mismatch. Build
  consumer and library in the same mode.

### 10.2 Enable logging and diagnostics

The library **has no logging framework**; what exists is:

| Mechanism | What it does | Where |
|---|---|---|
| `Irio(bitfile, serial, version, /*parseVerbose=*/true)` | Prints the bitfile's resolved resources via `std::cout` (`parserManager.printInfo()`) | `irioCoreCpp.cpp:50-52` |
| Env var `PARSE_LOG_IRIOCORE` | Directory where an XML with the parse log is dumped when construction fails with `ResourceNotFoundError` (default `/tmp/`) | `irioCoreCpp.h:22,29`, `irioCoreCpp.cpp:64-73` |
| Resource errors | `[ERROR] ...` lines via `std::cerr` with the resources not found | `irioCoreCpp.cpp:59-62` |
| `bfp::BFP(bitfile, /*warnUnsupported=*/true)` | Warnings via `std::cerr` about skipped registers with an unsupported type | `bfp.cpp:37-40` |
| Env vars `VerboseTest` / `VerboseInit` | Verbosity of the functional tests (not of the library) | upstream README |

### 10.3 Run a single test

See §8.3: `--gtest_filter` with gtest directly, or `automate_GT.py -f` with
`-s` (mandatory in command-line mode) and `-S` (summary only).

## 11. Quick troubleshooting

The failures below were encountered for real during verification; these are the
most likely ones for a newcomer:

| Symptom | Cause | Resolution |
|---|---|---|
| `make: rsync: No such file or directory` | rsync missing | install rsync; alternative `cp -r src/* target/` |
| `fatal error: pugixml.hpp: No such file or directory` | pugixml missing | system package or staging §5.4 + `CPLUS_INCLUDE_PATH` |
| `ld: cannot find -lpugixml` when linking libbfp | `LIBRARY_DIRS` empty in bfp's Makefile | build bfp at module level with `LIBRARY_DIRS=$CODAC_ROOT/lib` (§6.2) |
| `'uint32_t' in namespace 'std' does not name a type` (gcc ≥13) | transient includes the legacy code does not declare | `-include cstdint -include array` in CCFLAGS (**never** in CFLAGS of C code: `fatal error: cstdint: No such file or directory`) |
| `#include <nisyscfg/nisyscfg.h>: No such file` (NI mode) | NI packages only for RHEL | build in CCS mode (§5-§6), or use RHEL with the NI repo |
| `cp: cannot stat './include/sedXXXXXX'` | `make -j` race (copy_includes vs sed -i) | build **without `-j`** |
| `conflicting declaration 'typedef uintptr_t NiFpga_Session'` | stale `NiFpga_CD` headers from a previous NI build | `make clean` before switching modes (§6.1) |
| Library errors when running test binaries (`not found`) | relative rpaths in the Makefile | run from the binary's directory or set an absolute `LD_LIBRARY_PATH` |
| Build dies invoking `mvn` | VERSION fallback of irioCore's Makefile | pass `VERSION=2.1.0` (§6.2) |
| Tests do not compile with the system gtest | googletest ≥1.13 requires C++14/17 | use googletest ≤1.12.x (§8.1) |

## 12. Additional documentation

- [docs/architecture.md](architecture.md) — architecture, modules and public API surface (with file:line citations).
- [../README.md](../README.md) — upstream README: installation by packages, RPM/DEB packaging, NI package repository configuration, XML test suites (`automate_GT.py`, `generateFunctional.py`), third-party libraries.
- `make doc` — Doxygen documentation (requires doxygen + graphviz; published at https://i2a2.github.io/irioCoreCpp/).