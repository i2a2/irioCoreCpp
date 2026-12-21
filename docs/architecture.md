# irioCoreCpp — Architecture Reference

**Source of record:** [github.com/i2a2/irioCoreCpp](https://github.com/i2a2/irioCoreCpp), branch `main`, commit `3a5d882cf5a56b2d21d4edff4b0a459ddd02f688` (2024-10-15), version 2.1.0.
Every code snippet in this document is copied verbatim from the repository at that commit; each snippet is introduced by a `file:line` citation. Bare filenames in citations are unique within the repository at this commit. Statements that could not be determined from the code are collected in [§9 Open questions](#9-open-questions).

---

## 1. Overview

irioCoreCpp is a C++11 library for programming NI CompactRIO, FlexRIO and R-Series real-time I/O devices. Given a LabVIEW bitfile (`.lvbitx`) and the serial number of a target RIO device, it locates the device, parses the bitfile into maps of FPGA registers and DMA channels, opens a NiFpga session (downloading the bitfile to the FPGA), and then exposes typed *terminal* objects — analog in/out, digital I/O, DMA data acquisition, camera-link image acquisition, signal generation — that read and write FPGA registers through the NI FPGA Interface C API. The repository builds three artifacts in three layers: `libbfp` (the bitfile parser), `libirioCoreCpp` (the C++ core, namespace `irio`, facade class `irio::Irio`), and `libirioCore` (an `extern "C"` wrapper that re-exposes a legacy `irio_*`-style C API on top of the core, for compatibility with the predecessor project [i2a2/irio-v2](https://github.com/i2a2/irio-v2), `README.md:34`).

---

## 2. Design goals and non-goals

Nothing in the repository states goals formally; the following are inferred from code, comments and build configuration, with evidence.

### Goals (inferred)

1. **Hide the NI low-level complexity.** The facade's own Doxygen: *"Hides the complexity of using the National Instruments low level driver by abstracting several elements from the user. It parses the specified Bitfile and downloads it to the selected RIO device. It also provides the user function to access the terminals and perform read/write operations."* (`irioCoreCpp.h:34-37`). One constructor call performs discovery, parsing, download, platform detection, profile selection and version checking (`irioCoreCpp.cpp:26-86`).
2. **A device-aware API.** The set of usable terminals is derived from the bitfile itself: the device reports its `Platform` and `DevProfile` registers, and the core builds exactly the profile the hardware was designed for. Requesting a terminal the profile lacks throws `TerminalNotImplementedError` (`profileBase.cpp:16-26`) instead of returning a half-initialized object.
3. **Drop-in C compatibility.** The project is a declared reimplementation of irio-v2 (`README.md:34`); the C wrapper preserves the old `irio_*` function names, driver struct and status-code style, and converts the core's C++ exceptions back into C status codes (`irioUtils.cpp:65-87`).
4. **Testability without hardware.** All unit tests fake every `NiFpga_*` function with the FFF framework (`unittests/include/fff_nifpga.h:22-26`). The constraint shaped even the public API: `searchRIODevice` takes its serial-number parameter **by value** rather than by `const&` specifically because the C mocking framework breaks on references — a deliberate, in-source-documented deviation (`rioDiscovery.h:29-37`).
5. **Two deployment targets.** NI mode compiles a vendored `NiFpga` shim that `dlopen`s the installed NI driver library; CODAC mode (`-DCCS_VERSION`) links the NiFpga library from `$(CODAC_ROOT)` instead (`irioCoreCpp/Makefile:39-48`).

### Non-goals (inferred)

- **GPU acquisition paths.** The C layer declares 12 GPU DMA functions (`irioHandlerDMAGPU.h`, e.g. `irio_setUpDMAsTtoGPU` at :71) but no `.cpp` in the tree implements any of them, and the C++ core refuses GPU profiles outright with `ProfileNotImplementedError` (`irioCoreCpp.cpp:329-332`). GPU support is declared, not delivered.
- **Concurrency.** There are no internal threads anywhere in `irioCoreCpp` or `bfp` (no `std::thread`/`std::async` in those trees); every operation is synchronous on the caller's thread. The only mutex in the codebase belongs to the C wrapper's per-device registry (see §6).
- **Runtime extensibility.** Zero `virtual` functions exist in the three main include trees; polymorphism is compile-time only (templates + `static_cast` keyed by `type_index`). There is no plugin registry, no observer/pub-sub mechanism, no result/`std::expected` types.
- **bfp as a standalone library.** Although `libbfp` links only pugixml (`bfp/Makefile:5`), it includes `errorsIrio.h` from the core (`bfp.cpp:9`) and throws `irio::errors::*` types — a header-level dependency that makes "standalone parser" aspirational.

---

## 3. Module map

| Module / directory | Namespace | Responsibility |
|---|---|---|
| `src/main/c++/irioCoreCpp/` | `irio`, `irio::errors`, `irio::utils` | The core library: facade `irio::Irio`, RIO discovery, platform detection, profile selection, terminals, module metadata, exception hierarchy. |
| `…/irioCoreCpp/include/terminals/` (+ `terminals/`, `terminals/impl/`) | `irio` | Typed accessors to FPGA resources: `TerminalsBase` root + 14 public handle classes, each a thin facade over one of 12 `*Impl` bodies that hold the NiFpga session. |
| `…/irioCoreCpp/include/profiles/` (+ `profiles/`) | `irio` | Device-profile objects (`ProfileCPUDAQFlexRIO`, …) that own and assemble the terminal set for one platform+profile combination. |
| `…/irioCoreCpp/include/modules.h` | `irio` | Per-module metadata (NI 5761/6581/5734/5781/NI-92xx): config params, coupling modes, CVADC/CVDAC. |
| `…/irioCoreCpp/include/platforms.h` | `irio` | Platform abstraction (`PlatformFlexRIO`, `PlatformCRIO`, `PlatformRSeries`) with resource maxima. |
| `…/irioCoreCpp/include/errorsIrio.h` | `irio::errors` | Exception hierarchy rooted at `IrioError : std::runtime_error` (19 classes). |
| `…/irioCoreCpp/include/rioDiscovery.h` | `irio` | Find a RIO device by serial; two backends (nisyscfg library, or sysfs under CCS). |
| `…/irioCoreCpp/include/parserManager.h` | `irio` | Resolve register/DMA names from the parsed bitfile into addresses; used at construction time only. |
| `src/main/c++/bfp/` | `irio::bfp` | BitFile Parser: parses `.lvbitx` XML with pugixml into `Register`/`DMA`/`Resource` maps. Only external dependency: pugixml. |
| `src/main/c++/irioCore/` | (global, `extern "C"`) | Legacy C-compatible API: 81 `irio_*` functions, `irioDrv_t` driver struct, status codes, global instance registry. |
| `src/main/c++/NiFpga_CD/` | (C) | Vendored NI "FPGA Interface C API" (v2.0). On Linux it is a shim that `dlopen`s the real NI driver library. Compiled into libirioCoreCpp only in non-CCS builds (`irioCoreCpp/Makefile:45-48`). |
| `src/main/doc/` | — | Doxygen config + group taxonomy (`IrioCoreCpp`, `IrioCoreCompatible`, `BFP`, `Terminals`, `Profiles`, `Modules`, Errors). |
| `src/test/c++/unittests/` | — | Unit tests (googletest + fff mocks of all `NiFpga_*` functions). |
| `src/test/c/` | — | Legacy functional tests and example C drivers. |

Build system: GNU Make per directory, plus a secondary Maven `pom.xml` for CODAC builds. Flags: `-Wall -Wextra -Wpedantic -Wshadow -fPIC -std=c++11 -O3` (`irioCoreCpp/Makefile:26-35`); `-DCCS_VERSION` switches to the CODAC NiFpga library (`irioCoreCpp/Makefile:39-44`).

### Component / dependency diagram

```mermaid
flowchart TD
    subgraph CAPI["irioCore (libirioCore, extern C)"]
        IDRV["irio_initDriver / irio_closeDriver<br/>irioDriver.cpp:305,364"]
        HAND["81 irio_* handlers<br/>irioHandlerAnalog.h:54 ..."]
        IM["IrioInstanceManager<br/>global mapDevices + per-device mutex<br/>irioInstanceManager.cpp:17"]
        OPS["operationGeneric<br/>exceptions -> TStatus<br/>irioUtils.cpp:68"]
    end

    subgraph CPP["irioCoreCpp (libirioCoreCpp, namespace irio)"]
        IRIO["irio::Irio (facade)<br/>irioCoreCpp.h:41"]
        DISC["searchRIODevice<br/>rioDiscovery.cpp:253"]
        PM["ParserManager<br/>parserManager.h:76"]
        PLAT["Platform hierarchy<br/>platforms.h:23"]
        PROF["ProfileBase + 8 profiles<br/>profileBase.h:22"]
        TERM["Terminals (14 handle classes)<br/>terminalsBase.h:21"]
        IMPL["Terminals*Impl<br/>(NiFpga session user)"]
        MOD["Module hierarchy<br/>modules.h:81"]
        ERR["irio::errors (19 exceptions)<br/>errorsIrio.h:14"]
    end

    subgraph BFP["bfp (libbfp, namespace irio::bfp)"]
        B["BFP: .lvbitx XML -><br/>Register/DMA maps<br/>bfp.h:20"]
    end

    subgraph NCD["NiFpga_CD (vendored NI C API)"]
        N["NiFpga.c shim<br/>dlopen -> NI driver<br/>NiFpga.c:1984-1986"]
    end

    HW["RIO hardware<br/>(cRIO / FlexRIO / R-Series)"]

    HAND --> IM --> IRIO
    HAND --> OPS --> IRIO
    IDRV --> IM
    IRIO --> DISC
    IRIO --> B
    IRIO --> PM
    IRIO --> PLAT
    IRIO --> PROF
    PROF -->|"getTerminal T"| TERM
    TERM -->|"shared_ptr"| IMPL
    IMPL --> MOD
    IMPL -->|"register reads/writes, FIFO"| N
    PM --> B
    N --> HW
    DISC -->|"nisyscfg or sysfs"| HW
    IRIO -. throws .-> ERR
```

Reading the diagram: user code enters through either API. The C++ path goes straight to `irio::Irio`; the C path goes through the handler functions, which fetch a registered `Irio*` from `IrioInstanceManager` and wrap the call in `operationGeneric`. Everything below `irio::Irio` is construction-time orchestration (discovery → parse → open → platform → profile); the terminal objects it builds are what the user interacts with afterwards. All register access funnels through the NiFpga C API, which on Linux is the vendored `dlopen` shim.

---

## 4. Core abstractions

### 4.1 `irio::Irio` — the facade

`irio::Irio` (`irioCoreCpp.h:41`) is the single entry point of the C++ library. It owns the NiFpga session (a raw `m_session` handle), the detected platform (`std::unique_ptr<Platform> m_platform`, `irioCoreCpp.h:362`) and the selected profile (`std::unique_ptr<ProfileBase> m_profile`, `irioCoreCpp.h:365`), and deletes both in `~Irio` — which also closes the session and finalizes the driver (`irioCoreCpp.cpp:88-91`). Because its members are `unique_ptr`s, `Irio` is non-copyable implicitly (no `= delete` is declared).

The constructor does all the setup work, in this order (`irioCoreCpp.cpp:26-42` shown):

```cpp
Irio::Irio(const std::string &bitfilePath,
			   const std::string &RIOSerialNumber,
			   const std::string &FPGAVIversion,
			   const bool parseVerbose):
	m_rioSerialNumber(RIOSerialNumber) {
	const auto rioInfo = searchRIODevice(RIOSerialNumber);
	m_resourceName = rioInfo.resourceName;
	m_deviceModel = rioInfo.deviceModel;
	bfp::BFP bfp(bitfilePath, false);

	initDriver();
	openSession(bfp.getBitfilePath(), bfp.getSignature());

	ParserManager parserManager(bfp);
	try {
		searchPlatform(&parserManager);
		selectDevProfile(&parserManager);
```

Then it checks the FPGA VI version against the one the user passed (`irioCoreCpp.cpp:44-48`), throws `ResourceNotFoundError` if the parser logged any missing resource (`:55-57`), and on `ResourceNotFoundError` writes a parse-log XML to `$PARSE_LOG_IRIOCORE` (or `/tmp`) before closing the session, finalizing the driver and rethrowing (`irioCoreCpp.cpp:58-78`). Any other exception follows the same close-and-rethrow path (`:79-85`) — necessary because the destructor does not run when a constructor throws.

Terminal access is through eleven getters (`getTerminalsCommon/Analog/Digital/AuxAnalog/AuxDigital/CRIO/FlexRIO/SignalGeneration/DAQ/IMAQ/IO()`, `irioCoreCpp.h:169-299`), each of which delegates to `ProfileBase::getTerminal<T>()`.

### 4.2 `bfp::BFP` — bitfile parsing

`bfp::BFP` (`bfp.h:20`) parses a `.lvbitx` XML bitfile with pugixml and exposes the resources it finds: signature, bitfile version, and maps of `Register` and `DMA` objects keyed by name. It is the only component that touches the bitfile format.

```cpp
class BFP {
 public:
	/**
	 * Parse the specified bitfile
	 *
	 * @throw irio::errors::BFPParseBitfileError Unable to parse \p bitfile
	 *
	 * @param bitfile			Bitfile to parse
	 * @param warnUnsupported	If true, a message will be printed by std::cerr
	 * 							informing of the registers found with an unsupported type
	 */
	explicit BFP(const std::string &bitfile, const bool warnUnsupported = true);
```

Value types: `Resource` (`resource.h:16`), `Register` (`register.h:16`), `DMA` (`dma.h:16`), plus `ElemTypes`/`FpgaTypes` enums. Parse failures are thrown as `irio::errors::BFPParseBitfileError` / `ResourceNotFoundError` — note that bfp throws types owned by the core library (see non-goal 4 in §2).

### 4.3 `irio::ParserManager` — names to addresses

The bitfile gives resources *names*; the FPGA gives *addresses*. `ParserManager` (`parserManager.h:76`) is the bridge, and it is deliberately **construction-time only**: it holds a `bfp::BFP` by value (`parserManager.h:249`) and answers lookups like:

```cpp
	bool findRegisterAddress(const std::string &resourceName,
							 const GroupResource &group, std::uint32_t *address,
							 const bool optional = false);
```

Terminals resolve every register address they need while being constructed, and `ParserManager` is never stored anywhere (verified: no `ParserManager*` member exists in the codebase). That is why the `Irio` constructor can keep it as a stack local (`irioCoreCpp.cpp:39`) and pass raw pointers to profile and terminal constructors. It is also a fragility note: if anyone ever stores the pointer beyond construction, the lifetime breaks.

### 4.4 Platforms

A platform is the hardware family. `PLATFORM_ID` (`platforms.h:12-16`):

```cpp
enum class PLATFORM_ID: std::uint8_t{
	FlexRIO = 0, /**< FlexRIO platform ID */
	cRIO = 1, /**< cRIO platform ID */
	RSeries = 2 /**< R Series platform ID */
};
```

The base `Platform` class (`platforms.h:23`) holds nine `const size_t` resource maxima (maxAI…maxModules, `platforms.h:26-44`) plus the platform ID. The three subclasses (`PlatformFlexRIO` :74, `PlatformCRIO` :110, `PlatformRSeries` :146) add nothing but their own maxima values. `Irio::searchPlatform()` reads the `Platform` register from the bitfile and constructs the matching subclass (`irioCoreCpp.cpp:254-279`); `getPlatform()` returns a `Platform` **by value** (`irioCoreCpp.cpp:152-154`).

### 4.5 Profiles — `ProfileBase` and the terminal registry

A profile is the answer to "which terminals does this device+bitfile combination actually have?". `ProfileBase` (`profileBase.h:22`) stores terminals in a type-erased registry keyed by `std::type_index`:

```cpp
 private:
	/// Associates a Terminal type to the actual instance of the terminal
	std::unordered_map<std::type_index,
			std::unique_ptr<TerminalsBase>> m_mapTerminals;
```

Terminals are inserted at profile-construction time. `ProfileCPUDAQ` — the base for all DAQ profiles — assembles six terminals in its constructor (`profileCPUDAQ.cpp:10-17`):

```cpp
		ProfileBase(parserManager, session, id) {
	addTerminal(TerminalsAnalog(parserManager, session, platform));
	addTerminal(TerminalsDigital(parserManager, session, platform));
	addTerminal(TerminalsAuxAnalog(parserManager, session, platform));
	addTerminal(TerminalsAuxDigital(parserManager, session, platform));
	addTerminal(TerminalsSignalGeneration(parserManager, session, platform));
	addTerminal(TerminalsDMADAQCPU(parserManager, session, platform));
}
```

Retrieval is a `type_index` lookup plus a `static_cast` downcast (`profileBase.cpp:16-26`):

```cpp
template<typename T>
T ProfileBase::getTerminal() const {
	const auto it = m_mapTerminals.find(std::type_index(typeid(T)));
	if(it == m_mapTerminals.end()) {
		throw errors::TerminalNotImplementedError(
			"Terminal not available for the current profile (Profile ID: " +
			std::to_string(utils::enum2underlying(profileID)) + ")");
	}

	return *static_cast<T*>(it->second.get());
}
```

`addTerminal` keys each entry with `typeid(T)` at insertion (`profileBase.cpp:41-45`), which is what makes the downcast sound; two explicit specializations re-key the CPU DMA terminals under their base terminal type so callers asking for `TerminalsDMADAQ` find the `TerminalsDMADAQCPU` instance (`profileBase.cpp:47-57`).

Profile hierarchy: `ProfileCPUDAQ` (:13) → leaf classes `ProfileCPUDAQFlexRIO`, `ProfileCPUDAQRSeries`, `ProfileCPUDAQcRIO`; plus `ProfileCPUIMAQ`, `ProfileCPUIMAQFlexRIO`, `ProfileIO`, `ProfileIOcRIO`. Eight concrete profiles in total. Verified: no derived profile class adds data members — all behavior lives in the terminals.

Two subtleties worth knowing:

- Profile IDs `PROFILE_VALUE_IMAQ` and `PROFILE_VALUE_IO` are both wire value `1` (`profilesTypes.h:14,26`); they are disambiguated only by platform context in `validProfileByPlatform` (`irioCoreCpp.cpp:282-300`).
- GPU profiles (`FLEXRIO_GPUDAQ`, `FLEXRIO_GPUIMAQ`) throw `ProfileNotImplementedError` (`irioCoreCpp.cpp:329-332`).

### 4.6 Terminals — handle–body (bridge) pattern

Every public terminal class is a stateless value handle; all state and behavior live in a parallel `*Impl` hierarchy that holds the NiFpga session. The handle base (`terminalsBase.h:21-33`):

```cpp
class TerminalsBase {
 public:
  /**
   * Base class used for terminals.
   *
   * @param impl A shared pointer to the actual terminal implementation
   */
	explicit TerminalsBase(std::shared_ptr<TerminalsBaseImpl> impl);

 protected:
	/// Smart pointer with the terminal implementation
	std::shared_ptr<TerminalsBaseImpl> m_impl;
};
```

Note the conditional `NiFpga_Session` typedef above it (`terminalsBase.h:6-10`): `uintptr_t` under `CCS_VERSION`, `uint32_t` otherwise — see limitation 8 in §8.

Every public method delegates to the impl through a `static_pointer_cast`. Example (`terminalsCommon.cpp:15-18`):

```cpp
std::string TerminalsCommon::getFPGAVIversion() const {
	return std::static_pointer_cast<TerminalsCommonImpl>(m_impl)
		->getFPGAVIversionImpl();
}
```

The constructor pattern is equally uniform (`terminalsCommon.cpp:10-13`): each handle constructs its impl with a `ParserManager*` and the session, and the impl resolves its register addresses immediately. `TerminalsBaseImpl` holds `const NiFpga_Session m_session` (`terminalsBaseImpl.h:25`).

The 14 public terminal classes and their roles:

| Handle class | Role (key methods) |
|---|---|
| `TerminalsCommon` (`terminalsCommon.h:14`) | Board status/control: `getFPGAVIversion`, `getInitDone`, `setDAQStart/Stop/StartStop`, sampling-rate bounds |
| `TerminalsAnalog` (`terminalsAnalog.h:13`) | `getAI`/`setAO`/`getAO`, coupling modes, CVADC/CVDAC |
| `TerminalsDigital` (`terminalsDigital.h:12`) | `getDI`/`setDO`, DI/DO counts |
| `TerminalsAuxAnalog` (`terminalsAuxAnalog.h:13`) | 16- and 64-bit aux AI/AO |
| `TerminalsAuxDigital` (`terminalsAuxDigital.h:12`) | Aux DI/DO |
| `TerminalscRIO` (`terminalsCRIO.h:15`) | `getcRIOModulesOk`, inserted module IDs |
| `TerminalsFlexRIO` (`terminalsFlexRIO.h:13`) | `getRIOAdapterCorrect`, inserted module ID |
| `TerminalsSignalGeneration` (`terminalsSignalGeneration.h:14`) | SG type/frequency/phase/update rate, decimation |
| `TerminalsIO` (`terminalsIO.h:13`) | Sampling-rate decimation |
| `TerminalsDMACommon` (`terminalsDMACommon.h:19`) | DMA lifecycle: `startDMA`/`stopDMA`/`enableDMA`, `readData`/`readDataBlocking`, overflows |
| `TerminalsDMADAQ` (+ `TerminalsDMADAQCPU`) | DAQ DMA: block length, sampling-rate decimation |
| `TerminalsDMAIMAQ` (+ `TerminalsDMAIMAQCPU`) | Camera-link acquisition (`configCameraLink`, `readImage`), UART (`sendUARTMsg`/`recvUARTMsg`, baud rate) |

Register names used for bitfile lookups live in `terminals/names/*.h` as `constexpr char[]` (e.g. `TERMINAL_PLATFORM="Platform"`, `namesTerminalsCommon.h:3`). Bulk DMA reads go through `NiFpga_ReadFifoU64` (`terminalsDMACommonImpl.cpp:294,306`). One reuse trick worth noting: `TerminalsDMACommonImpl`'s constructor takes the DMA register-name strings as parameters (`terminalsDMACommonImpl.h:52-61`), so the same body serves CPU and (future) GPU profiles.

### 4.7 Modules — per-module metadata

A `Module` (`modules.h:81`) carries a `ConfigParams` struct and per-module knowledge (coupling modes, conversion constants, CVADC/CVDAC). Concrete subclasses: `ModuleNI5761`, `ModuleNI6581`, `ModuleNI5734`, `ModuleNI5781`, `ModuleNI92xx` (`modules.h:165-245`).

```cpp
class Module {
 public:
	/**
	 * Constructor.
	 * Set parameters for all supported coupling modes
	 * and identifies the module
	 *
	 * @param id		Module identifier
	 */
	explicit Module(const ModulesType &id = ModulesType::NoModule);
```

`TerminalsAnalogImpl` owns exactly one `std::unique_ptr<Module> m_module` (`terminalsAnalogImpl.h:62`), chosen by platform at construction (`terminalsAnalogImpl.cpp:123-137`):

```cpp
void TerminalsAnalogImpl::searchModule(const Platform &platform) {
	switch (platform.platformID) {
	case PLATFORM_ID::FlexRIO:
		searchFlexRIOModule();
		break;
	case PLATFORM_ID::cRIO:
		// TODO: How to support more modules in cRIO?
		m_module.reset(new ModuleNI92xx());
		break;
	case PLATFORM_ID::RSeries:
		// TODO: Constants depend on the board model; make list
		m_module.reset(new Module());
		break;
	}
}
```

Note the two `TODO`s: cRIO support is hardcoded to `ModuleNI92xx`, and R-Series gets a generic base `Module` with no board-specific constants.

### 4.8 Errors — one exception per failure mode

All library failures are exceptions. The hierarchy is rooted at:

```cpp
class IrioError: public std::runtime_error {
	using std::runtime_error::runtime_error;
};
```

…with 18 subclasses (`errorsIrio.h:23-309`), each carrying a fixed diagnostic string: `TerminalNotImplementedError`, `ProfileNotImplementedError`, `ResourceNotFoundError`, `FPGAVIVersionMismatchError`, `UnsupportedPlatformError`, `UnsupportedDevProfileError`, `InitializationTimeoutError`, `CLUARTTimeout`, `CLUARTInvalidBaudRate`, `ModulesNotOKError`, `RIODiscoveryError`, `RIODEViceNotFoundError`, `NiFpgaError`, `NiFpgaErrorDownloadingBitfile`, `NiFpgaFPGAAlreadyRunning`, `DMAReadTimeout`, `BFPParseBitfileError`, `UnsupportedAICouplingForModule`.

The NiFpga C API returns integer status codes; the core converts them to exceptions at exactly one choke point (`utils.cpp:15-22`):

```cpp
void throwIfNotSuccessNiFpga(const NiFpga_Status &status,
		const std::string &errMsg) {
	if (NiFpga_IsError(status)) {
		const std::string err = errMsg + std::string("(Code: ")
				+ std::to_string(status) + std::string(")");
		throw irio::errors::NiFpgaError(err);
	}
}
```

One exception deliberately lives outside the hierarchy: the C wrapper's `IrioNotInitializedError` derives from `std::runtime_error` directly (`irioInstanceManager.h:8-13`), so `catch (IrioError&)` will not catch it (see limitation 13).

### 4.9 The C compatibility layer (`irioCore`)

The C wrapper re-exposes the core as a flat C API: `irio_initDriver`/`irio_closeDriver` (`irioDriver.cpp:305,364`), 81 typed `irio_*` handler functions across six handler headers, an `irioDrv_t` driver struct (`irioDataTypes.h:251-392`), and status codes `TIRIOStatusCode`/`TStatus` (`irioDataTypes.h:149,218`).

Instances are kept in a process-global registry (`irioInstanceManager.h:24-32`):

```cpp
	static std::pair<irio::Irio*, std::uint32_t> createInstance(
			const std::string &bitfilePath, const std::string &RIOSerialNumber,
			const std::string &FPGAVIversion, const bool verbose = true);

	static irio::Irio* getInstance(const std::string &RIOSerialNumber,
			const std::uint32_t session);

	static void destroyInstance(const std::string &RIOSerialNumber,
			const std::uint32_t session);
```

`createInstance` constructs an `irio::Irio` and stores it (as `unique_ptr`) in a global `mapDevices` keyed by RIO serial, then by session ID (`irioInstanceManager.cpp:20-35`). Handler functions fetch the instance with `getInstance` and invoke C++ terminal methods; every call is wrapped in `operationGeneric`, the exception→status-code bridge (`irioUtils.cpp:65-87`):

```cpp
template<TErrorDetailCode R,
		 TErrorDetailCode T,
		 TErrorDetailCode N>
int operationGeneric(const std::function<void()> &func, TStatus *status,
		const bool verbosity) {
	try {
		func();
	} catch (IrioNotInitializedError &e) {
		irio_mergeStatus(status, Generic_Error, verbosity, e.what());
		return IRIO_error;
	} catch (ResourceNotFoundError &e) {
		irio_mergeStatus(status, R, verbosity, e.what());
		return IRIO_warning;
	} catch (TerminalNotImplementedError &e) {
		irio_mergeStatus(status, T, verbosity, e.what());
		return IRIO_warning;
	} catch (NiFpgaError &e) {
		irio_mergeStatus(status, N, verbosity, e.what());
		return IRIO_warning;
	}
	status->code = IRIO_success;
	return IRIO_success;
}
```

`operationGeneric` is a template with explicit instantiations for every handler (`irioUtils.cpp:89+`), parameterized by which error-detail code each exception maps to.

---

## 5. Data and control flow

### 5.1 Main execution path (sequence)

The diagram below traces the full lifecycle: construction, FPGA start, a DMA read, and teardown.

```mermaid
sequenceDiagram
    autonumber
    participant U as User code
    participant I as irio::Irio
    participant D as searchRIODevice
    participant B as bfp::BFP
    participant N as NiFpga C API
    participant P as ParserManager
    participant PR as Profile (concrete)
    participant T as Terminal impl
    participant H as RIO hardware

    U->>I: Irio(bitfile, serial, version)
    I->>D: searchRIODevice(serial)
    D-->>I: resourceName, deviceModel
    I->>B: parse .lvbitx XML
    B-->>I: Register/DMA maps, signature
    I->>N: NiFpga_Initialize()  (NI mode only)
    I->>N: NiFpga_Open(bitfile, signature, resource, NoRun)
    N->>H: download bitfile to FPGA
    N-->>I: session id
    I->>P: construct with parsed BFP
    I->>I: searchPlatform() reads Platform register
    I->>I: selectDevProfile() reads DevProfile register
    I->>PR: construct concrete profile
    PR->>T: addTerminal for each terminal
    T->>P: resolve register addresses (construction time)
    T->>N: initial register reads
    I->>T: getFPGAVIversion()
    T-->>I: FPGA VI version (mismatch throws)
    I-->>U: Irio ready (FPGA not yet running)

    U->>I: startFPGA(timeoutMs)
    I->>N: NiFpga_Run(session)
    loop until InitDone or timeout
        I->>T: getInitDone()
        T->>N: read InitDone register
    end
    I->>T: platform module check (FlexRIO/cRIO)
    I->>T: setDAQStop()

    U->>I: getTerminalsDAQ()
    I->>PR: getTerminal TerminalsDMADAQ
    PR-->>U: terminal handle (value copy)
    U->>T: startDMA / readData
    T->>N: NiFpga_ReadFifoU64
    N->>H: DMA transfer from FPGA FIFO
    N-->>T: samples
    T-->>U: data

    U->>I: ~Irio
    I->>N: NiFpga_Close(session, closeAttribute)
    I->>N: NiFpga_Finalize()  (NI mode only)
```

### 5.2 Walkthrough, step by step

1. **Discovery.** `searchRIODevice(serial)` (`rioDiscovery.cpp:253`) returns `RIODeviceInfo{resourceName, deviceModel}`. Two backends: the `nisyscfg` library in NI mode (`rioDiscovery.cpp:133-151`), or a sysfs scan of `/sys/class/nirio` with a hardcoded model map under CCS (`rioDiscovery.cpp:20,48`).
2. **Parse.** `bfp::BFP bfp(bitfilePath, false)` parses the XML (`irioCoreCpp.cpp:34`).
3. **Session.** `initDriver()` calls `NiFpga_Initialize()` in NI mode only (`irioCoreCpp.cpp:232-237`); `openSession()` calls `NiFpga_Open` with the `NoRun` attribute (`irioCoreCpp.cpp:239-243`) — the bitfile is downloaded but the FPGA VI is **not** started yet.
4. **Platform + profile.** `searchPlatform()` and `selectDevProfile()` read the `Platform` and `DevProfile` registers and construct the corresponding objects (`irioCoreCpp.cpp:254-279`, `:281-345`). The profile constructor builds all terminals; each terminal impl resolves its addresses via `ParserManager` and reads initial values from the FPGA.
5. **Version gate.** The parsed FPGA VI version must equal the string the user passed, else `FPGAVIVersionMismatchError` (`irioCoreCpp.cpp:44-48`).
6. **Start.** `startFPGA(timeoutMs)` runs the VI and polls `InitDone` in 100 ms steps (`irioCoreCpp.cpp:109-131` shown):

```cpp
	const auto maxTries = static_cast<std::uint32_t>(std::ceil(
			(timeoutMs * 1e6) / SLEEP_INTERVAL_NS));
	auto status = NiFpga_Run(m_session, 0);
	if(status == NiFpga_Status_FpgaAlreadyRunning) {
		throw errors::NiFpgaFPGAAlreadyRunning(
				"Bitfile is already running in the FPGA");
	} else {
		utils::throwIfNotSuccessNiFpga(status, "Error starting the VI");
	}

	const auto commonTerm = getTerminalsCommon();
	unsigned int tries = 0;
	while (!commonTerm.getInitDone() && tries < maxTries) {
		nanosleep(&ts, nullptr);
		tries++;
	}

	if (!commonTerm.getInitDone()) {
		throw errors::InitializationTimeoutError();
```

   After the poll it runs a platform-specific module sanity check (FlexRIO adapter / cRIO modules → `ModulesNotOKError`, `irioCoreCpp.cpp:133-147`) and ends by calling `setDAQStop()` so acquisition starts in a known-stopped state (`:149`).
7. **Data acquisition.** The user gets a terminal handle (`getTerminalsDAQ()` → `ProfileBase::getTerminal<TerminalsDMADAQ>()`), calls `startDMA`/`readData`; bulk reads are `NiFpga_ReadFifoU64` calls (`terminalsDMACommonImpl.cpp:294,306`). A FIFO timeout is converted to `DMAReadTimeout` (`terminalsDMACommonImpl.cpp:297-299`).
8. **Teardown.** `~Irio` closes the session honoring the user-set close attribute (`irioCoreCpp.cpp:226-230`) and finalizes the driver in NI mode (`irioCoreCpp.cpp:88-91`).

**C path.** `irio_initDriver` (`irioDriver.cpp:305`) → `IrioInstanceManager::createInstance` → `new irio::Irio` stored in `mapDevices[serial].mapSessions[session]`. Handler functions (e.g. `irio_getAI`, `irioHandlerAnalog.h:54`) fetch the instance via `getInstance` (`irioUtils.cpp:55-63`) and invoke C++ terminal methods wrapped in `operationGeneric`. `irio_closeDriver` (`irioDriver.cpp:364`) erases the entry from the global maps.

---

## 6. Threading and memory model

### Threading

- **No internal threads.** `irioCoreCpp` and `bfp` contain no `std::thread`/`std::async`; all work is synchronous on the caller's thread. Two polling loops block the caller: `startFPGA` (100 ms `nanosleep`, `irioCoreCpp.cpp:110-128`) and IMAQ UART baud-rate setting (1 ms `nanosleep`, `terminalsDMAIMAQImpl.cpp:15-16,151`).
- **The only mutex in the codebase** is per-device in the C wrapper (`irioInstanceManager.cpp:12-17`):

```cpp
struct ManageDevice {
	std::mutex mutex;
	std::unordered_map<SessionID, IrioPtr> mapSessions;
};

std::unordered_map<std::string, ManageDevice> mapDevices;
```

  `createInstance` and `getInstance` lock the device's mutex before touching its session map (`irioInstanceManager.cpp:32,42`). Two caveats: the global `mapDevices` container itself is mutated (`emplace`, `:28`) *before* any lock is taken, so concurrent `createInstance` calls for different serials race on the map (reachability in real deployments is an open question, §9); and the C driver keeps four more global maps keyed by `irioDrv_t*` with no synchronization at all (`map_DMA`, `map_sgfref`, `map_projectName`, `map_appCallID`, `irioDriver.cpp:48-53`).
- **Consequence for users:** one `Irio` object should be treated as single-threaded unless the caller serializes access; the C wrapper gives per-device serialization but not global-state safety.

### Memory and ownership

The ownership chain, top to bottom:

1. **`irio::Irio`** owns the session handle and `unique_ptr`s to platform and profile (`irioCoreCpp.h:362,365`); it deletes them in `~Irio` (`irioCoreCpp.cpp:88-91`). `ParserManager` and `BFP` are stack locals of the constructor — alive only during setup (§4.3).
2. **`ProfileBase`** owns every terminal handle it was given, as `unique_ptr<TerminalsBase>` in `m_mapTerminals` (`profileBase.h:62-64`); they are deleted with the profile.
3. **Terminal handles** are value types that share their impl via `std::shared_ptr<TerminalsBaseImpl>` (`terminalsBase.h:32`). A handle the user holds therefore keeps the *impl* alive even if the profile is destroyed — but the impl only stores a copy of the session ID (`terminalsBaseImpl.h:25`), so once `~Irio` has closed the session, calls through a lingering handle operate on a dead session. Handles are not a way to extend the object's lifetime.
4. **`TerminalsAnalogImpl`** owns exactly one `unique_ptr<Module>` (`terminalsAnalogImpl.h:62`).
5. **C wrapper:** `Irio` instances are owned by `unique_ptr`s inside the global `mapDevices` (`irioInstanceManager.cpp:10,14,17`); C users receive raw `irio::Irio*` pointers plus a session ID and must call `irio_closeDriver` to release them.

`Irio` is non-copyable only implicitly (the `unique_ptr` members delete the copy ctor); no `= delete` is declared. `getPlatform()` returns `Platform` by value — a 10-member copy per call (`irioCoreCpp.cpp:152-154`).

---

## 7. Extension points

| Want to add… | Do this | Evidence / pattern to copy |
|---|---|---|
| A new platform | Add a `PLATFORM_ID` value; subclass `Platform` setting the nine maxima; add a case to `searchPlatform` | `platforms.h:74,110,146`; switch at `irioCoreCpp.cpp:254-279` |
| A new device profile | Add a `PROFILE_ID` + wire value; subclass `ProfileBase` and `addTerminal(...)` each terminal in the ctor; add cases to `validProfileByPlatform` and `selectDevProfile` | `profilesTypes.h`; `profileCPUDAQ.cpp:7-17`; `irioCoreCpp.cpp:281-345` |
| A new terminal type | Public handle class deriving `TerminalsBase` + `*Impl` class deriving `TerminalsBaseImpl`; resolve all addresses in the impl ctor via `ParserManager`; add an explicit `getTerminal` instantiation; if the stored type differs from the public type, copy the re-keying specialization | `terminalsCommon.cpp:10-18`; instantiations at `profileBase.cpp:28-38`; re-keying at `profileBase.cpp:47-57` |
| A new IO module | Subclass `Module` with its `ConfigParams`; wire it into `TerminalsAnalogImpl::searchModule` | `modules.h:165-245`; `terminalsAnalogImpl.cpp:123-137` |
| A new C API function | Declare in a handler header; implement by fetching the instance via `IrioInstanceManager::getInstance` and wrapping the C++ call in `operationGeneric` with an explicit instantiation | `irioUtils.cpp:55-63,65-90+` |
| A new error type | Derive from `IrioError` so it is caught by hierarchy-wide handlers | `errorsIrio.h:14-16` |

Caveats that apply to every extension:

- **Derived classes must not add data members.** There are no virtual destructors anywhere, and `ProfileBase`/`Irio` delete derived objects through base pointers (`profileBase.h:62-64`, `irioCoreCpp.h:362-365`). Today this is benign because no derived class has members; the day one does, it is use-after-free territory. See §8.1.
- **`type_index` keys must match the stored type.** `getTerminal<T>` downcasts with `static_cast` (`profileBase.cpp:25`); insertions must key the map with the same `typeid` the caller will query (that is what the re-keying specializations exist for).
- **Do not copy the GPU pattern.** `irioHandlerDMAGPU.h` declares 12 C functions with zero implementations — the result is link errors for anyone who calls them, and the core throws `ProfileNotImplementedError` anyway.
- **Wire values are a shared namespace.** `PROFILE_VALUE_IMAQ == PROFILE_VALUE_IO == 1` (`profilesTypes.h:14,26`); a new platform that carries both would be ambiguous.

---

## 8. Known limitations

1. **No virtual destructors anywhere** (`grep -rn "virtual"` over all three include trees returns zero matches). `ProfileBase` stores `unique_ptr<TerminalsBase>` and `Irio` stores `unique_ptr<Platform>`/`unique_ptr<ProfileBase>`, so derived objects are deleted through base pointers — formally UB per [expr.delete]. Benign today only because every derived class adds no data members and owns no resources. A latent hazard for anyone extending the hierarchy.
2. **`static_cast` downcasts rely on insertion-time `type_index` keys** (`profileBase.cpp:25,43-44`). Correct as implemented, but unenforced by the type system.
3. **Global mutable state in the C wrapper, partly unprotected.** `mapDevices` is emplaced before the per-device lock is taken (`irioInstanceManager.cpp:28-32`); `map_DMA`/`map_sgfref`/`map_projectName`/`map_appCallID` (`irioDriver.cpp:48-53`) have no synchronization at all.
4. **Off-by-one truncation in C string capture.** `irio_initDriver` allocates `new char[len]` where `len = string.size()` (no +1 for NUL) and then `snprintf(ptr, len, "%s", …)` (`irioDriver.cpp:76-89` for both `appCallID` and `projectName`): `snprintf` writes at most `len-1` characters plus NUL, so stored strings are silently truncated by one character. No overflow, but data loss.
5. **Stale function-local static.** `TerminalscRIOImpl::getInsertedIOModulesID` uses `static std::vector<std::uint16_t> ret(m_numModules);` (`terminalsCRIOImpl.cpp:33`): the vector is sized once, on first call, from the first instance's module count; later calls from a different instance reuse the stale size.
6. **GPU support is half-wired.** 12 declarations in `irioHandlerDMAGPU.h` with no implementing `.cpp` anywhere; the core throws `ProfileNotImplementedError` for GPU profiles (`irioCoreCpp.cpp:329-332`); `irioDriver.cpp` still carries a "TODO: GPU" (`:147`) and GPU struct fields (`irioDataTypes.h:301-311`).
7. **Version placeholders ship in headers.** `irioDriver.h:32` and `irioCoreCppVersion.h:3` contain the literal `{IRIOVERSIONVALUE}`, substituted by `sed` at build time (`irioCoreCpp/Makefile:64`, `irioCore/Makefile:68`). Headers as checked out report a placeholder, not a version.
8. **`NiFpga_Session` typedef depends on build mode.** Vendored `NiFpga.h:506` typedefs it `uint32_t`; `terminalsBase.h:6-10` re-typedefs it `uintptr_t` under `CCS_VERSION`. In CCS builds the header comes from `$(CODAC_ROOT)/include` (`irioCoreCpp/Makefile:41`) — whether CODAC's typedef matches is an open question (§9). Mixing a non-CCS-built libirioCoreCpp with a CCS-built consumer would be an ABI mismatch.
9. **`niflexrio` is linked but absent from the tree.** `irioCoreCpp/Makefile:5` lists `LIBRARIES=bfp niflexrio`; no `niflexrio` source or binary exists in the repository — an external NI support library expected on the target system.
10. **bfp is not standalone.** It includes `errorsIrio.h` from the core (`bfp.cpp:9`; include dir added at `bfp/Makefile:7`) and throws `irio::errors::*` types — a header-level dependency between the two "libraries".
11. **`PROFILE_VALUE_IMAQ == PROFILE_VALUE_IO == 1`** (`profilesTypes.h:14,26`), disambiguated only by platform (`irioCoreCpp.cpp:282-300`).
12. **`SIZE_HOST_DMAS` is duplicated across layers**: a C++ constant with the comment `// TODO: Why this number??` (`terminalsDMACommonImpl.h:127`) and a C macro (`irioDataTypes.h:46`). Divergence risk.
13. **`IrioNotInitializedError` bypasses the error hierarchy.** It derives from `std::runtime_error` directly (`irioInstanceManager.h:8-13`), so `catch (IrioError&)` misses it; `operationGeneric` has to catch it separately (`irioUtils.cpp:72-74`).
14. **Minor: typos in user-facing strings** — `"modproble nirio"` (`rioDiscovery.cpp:54`), `"Unkown Model"` (`rioDiscovery.cpp:116`), `"FPGAVIVserion"` (`errorsIrio.h:90`), `"CaneraLink"` (`terminalsDMAIMAQ.h:33`). Harmless but visible in logs and exceptions.

---

## 9. Open questions

The following could not be determined from the code at this commit; they are flagged rather than guessed.

1. **Does CODAC's `NiFpga.h` typedef `NiFpga_Session` compatibly?** The header is not in the repository (it comes from `$(CODAC_ROOT)/include`, `irioCoreCpp/Makefile:41`). If CODAC's typedef differs from `terminalsBase.h`'s `CCS_VERSION` branch, CCS builds have a silent ABI hazard.
2. **Is the `createInstance` race on `mapDevices` reachable in real deployments?** It requires two threads initializing different RIO serials simultaneously (`irioInstanceManager.cpp:28-32`). Whether any CODAC deployment does that is not determinable from this repo.
3. **What does `niflexrio` actually provide?** It is linked (`irioCoreCpp/Makefile:5`) but absent from the tree; no in-repo code references its symbols directly, so its role is opaque from here.
4. **Can a hand-edited bitfile induce a DMA index ≥ 31** in `getDMAOverflowImpl`'s `getAllDMAOverflowsImpl() & (1 << n)` (`terminalsDMACommonImpl.cpp:234`)? In-tree bitfiles are bounded by platform maxima (`MAX_DMA` = 16 FlexRIO / 3 cRIO / 16 RSeries, `platforms.h:89,125,161`), so `n ≤ 15` in practice; a shift ≥ 31 would be UB, but no code path was found that allows it — including for bitfiles the user edits by hand.
5. **What is the runtime impact of the stale static vector** in `TerminalscRIOImpl::getInsertedIOModulesID` (`terminalsCRIOImpl.cpp:33`)? Reproducing it needs two cRIO instances with different module counts in one process; not tested here.
6. **Does the internal GitLab mirror change any of the above?** The mirror `git.i2a2.upm.es/iter/irioCoreCpp` carries more recent activity (branch `devel/adapterDecoupling`, 2026-10) that is outside the scope of this commit-based reference. Downstream consumers needing current state should consult the mirror.

---

*Document generated from `analysis/01-architecture.md` and `analysis/00-repo-survey.md` (tasks t_7c575245, t_93485470); all file:line citations re-verified against the working tree at commit `3a5d882`.*