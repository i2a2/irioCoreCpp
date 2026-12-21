/******************************************************************************
 * minimal.cpp — minimal usage example of irioCoreCpp
 *
 * This program exercises the first stage of the project's primary use case:
 * parsing a LabVIEW bitfile (.lvbitx) with the BitFile Parser library (bfp),
 * which is the step every irioCoreCpp session starts with. It prints the
 * bitfile metadata, every register and DMA found, and demonstrates the named
 * lookups (and the error type) used by the irioCoreCpp terminals.
 *
 * The second stage — opening a session on a real RIO device (irio::Irio) —
 * requires NI hardware and the NiFpga driver (NI mode or CODAC/CCS mode);
 * see the "Next step" message printed at the end, docs/getting-started.md
 * and docs/architecture.md.
 *
 * Build (from the repository root, after building the libraries as described
 * in docs/getting-started.md; CODAC_ROOT is the driver staging directory).
 * Note: -include cstdint works around the legacy bfp headers, which use
 * std::uint32_t without including <cstdint> (rejected by gcc >= 13); the
 * project's own Makefiles apply the same workaround.
 *   g++ -std=c++11 -O2 -Wall -Wextra -Wpedantic -Wshadow -include cstdint \
 *       -Itarget/includes/bfp -Itarget/includes/irioCoreCpp \
 *       -I"$CODAC_ROOT/include" \
 *       examples/minimal.cpp -o target/minimal \
 *       -Ltarget/lib -L"$CODAC_ROOT/lib" -lbfp -lpugixml \
 *       -Wl,-rpath,"$PWD/target/lib" -Wl,-rpath,"$CODAC_ROOT/lib"
 *
 * Run (from the repository root):
 *   ./target/minimal
 *   ./target/minimal path/to/your_bitfile.lvbitx
 *
 * Copyright (c) I2A2 research group. Distributed under the terms of the
 * GNU General Public License v3.0 (see LICENSE).
 ******************************************************************************/

#include <cstdio>
#include <iostream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <algorithm>

#include "bfp.h"          /* irio::bfp::BFP, Register, DMA                */
#include "errorsIrio.h"   /* irio::errors::BFPParseBitfileError, ...      */

namespace {

const char *elemTypeName(irio::bfp::ElemTypes type) {
	switch (type) {
	case irio::bfp::ElemTypes::Bool:        return "Bool";
	case irio::bfp::ElemTypes::I8:          return "I8";
	case irio::bfp::ElemTypes::U8:          return "U8";
	case irio::bfp::ElemTypes::I16:         return "I16";
	case irio::bfp::ElemTypes::U16:         return "U16";
	case irio::bfp::ElemTypes::I32:         return "I32";
	case irio::bfp::ElemTypes::U32:         return "U32";
	case irio::bfp::ElemTypes::I64:         return "I64";
	case irio::bfp::ElemTypes::U64:         return "U64";
	case irio::bfp::ElemTypes::Unsupported: return "Unsupported";
	}
	return "?";
}

const char *fpgaTypeName(irio::bfp::FpgaTypes type) {
	switch (type) {
	case irio::bfp::FpgaTypes::FpgaType_Control:        return "Control";
	case irio::bfp::FpgaTypes::FpgaType_Indicator:      return "Indicator";
	case irio::bfp::FpgaTypes::FpgaType_ArrayControl:   return "ArrayControl";
	case irio::bfp::FpgaTypes::FpgaType_ArrayIndicator: return "ArrayIndicator";
	case irio::bfp::FpgaTypes::FpgaType_DMATtH:         return "DMATtH";
	case irio::bfp::FpgaTypes::FpgaType_DMAHtT:         return "DMAHtT";
	}
	return "?";
}

std::string hexAddress(std::uint32_t address) {
	char buffer[16];
	std::snprintf(buffer, sizeof(buffer), "0x%08X", address);
	return buffer;
}

const char *registerDirection(const irio::bfp::Register &reg) {
	if (reg.isControl()) {
		return "Control";
	}
	if (reg.isIndicator()) {
		return "Indicator";
	}
	return "-";
}

}  // namespace

int main(int argc, char **argv) {
	/* Default: a bitfile shipped with the repository (FlexRIO 7965, CPU DAQ
	 * profile). Override by passing any .lvbitx path as first argument. */
	const std::string bitfile = (argc > 1)
			? std::string(argv[1])
			: std::string("src/test/resources/7965/"
						  "NiFpga_FlexRIO_CPUDAQ_7965.lvbitx");

	std::cout << "irioCoreCpp — minimal example: bitfile parsing with bfp\n"
			  << "=========================================================\n\n";

	try {
		/* [1] Parse the bitfile. The constructor throws
		 * irio::errors::BFPParseBitfileError if the file cannot be read or
		 * does not have the expected LabVIEW bitfile structure. */
		irio::bfp::BFP bfp(bitfile, /*warnUnsupported=*/false);

		std::cout << "[1] Bitfile parsed successfully\n"
				  << "    path:      " << bfp.getBitfilePath() << "\n"
				  << "    version:   " << bfp.getBitfileVersion() << "\n"
				  << "    signature: " << bfp.getSignature() << "\n\n";

		/* [2] Enumerate every register. getRegisters() returns an
		 * unordered_map keyed by the register name (spaces removed), so sort
		 * by name for a stable, readable listing. */
		const std::unordered_map<std::string, irio::bfp::Register> registers =
				bfp.getRegisters();
		std::vector<std::pair<std::string, const irio::bfp::Register *>> rows;
		rows.reserve(registers.size());
		for (const auto &entry : registers) {
			rows.emplace_back(entry.first, &entry.second);
		}
		std::sort(rows.begin(), rows.end());

		std::cout << "[2] Registers found: " << rows.size() << "\n"
				  << "    NAME                     DIR         TYPE   ADDRESS    ELEMS\n";
		for (const auto &row : rows) {
			const irio::bfp::Register &reg = *row.second;
			std::printf("    %-24s %-10s %-6s %-9s %zu   [%s]\n",
						row.first.c_str(),
						registerDirection(reg),
						elemTypeName(reg.getElemType()),
						hexAddress(reg.getAddress()).c_str(),
						reg.getNumElem(),
						fpgaTypeName(reg.getFpgaType()));
		}
		std::cout << "\n";

		/* [3] Enumerate every DMA (Target-to-Host / Host-to-Target
		 * channels). */
		const std::unordered_map<std::string, irio::bfp::DMA> dmas =
				bfp.getDMAs();
		std::vector<std::pair<std::string, const irio::bfp::DMA *>> dmaRows;
		dmaRows.reserve(dmas.size());
		for (const auto &entry : dmas) {
			dmaRows.emplace_back(entry.first, &entry.second);
		}
		std::sort(dmaRows.begin(), dmaRows.end());

		std::cout << "[3] DMAs found: " << dmaRows.size() << "\n"
				  << "    NAME                     NUMBER  DIRECTION  TYPE\n";
		for (const auto &row : dmaRows) {
			const irio::bfp::DMA &dma = *row.second;
			const char *direction = dma.isTargetToHost() ? "TtoH"
					: (dma.isHostToTarget() ? "HtoT" : "-");
			std::printf("    %-24s %-7u %-10s %s\n",
						row.first.c_str(),
						dma.getDMANumber(),
						direction,
						elemTypeName(dma.getElemType()));
		}
		std::cout << "\n";

		/* [4] Named lookups: these are the registers the irioCoreCpp
		 * terminals resolve while constructing a device session.
		 * getRegister() throws irio::errors::ResourceNotFoundError for
		 * unknown names. */
		const char *lookedUp[] = {
			"Platform", "DevProfile", "FPGAVIversion", "InitDone", "Fref",
			"NoSuchRegister"  /* demonstrates the error path */
		};
		std::cout << "[4] Named lookups:\n";
		for (const char *name : lookedUp) {
			try {
				const irio::bfp::Register reg = bfp.getRegister(name);
				std::cout << "    " << name << " -> "
						  << hexAddress(reg.getAddress()) << " ("
						  << elemTypeName(reg.getElemType()) << ", "
						  << registerDirection(reg) << ")\n";
			} catch (const irio::errors::ResourceNotFoundError &error) {
				std::cout << "    " << name << " -> NOT FOUND ("
						  << error.what() << ")\n";
			}
		}

		/* [5] Point the reader to the full use case. */
		std::cout << "\n[5] Next step — the full use case (requires a RIO "
		             "device\n    and the NiFpga driver, NI or CODAC/CCS "
		             "mode):\n\n"
		             "        irio::Irio irio(bitfilePath, \"0x<RIOSerial>\", "
		             "\"V9.9\");\n"
		             "        irio.startFPGA();                              "
		             "// run the FPGA VI\n"
		             "        std::int32_t value = "
		             "irio.getTerminalsAnalog().getAI(0);\n\n"
		             "    See docs/getting-started.md and "
		             "docs/architecture.md.\n";
		return 0;
	} catch (const irio::errors::BFPParseBitfileError &error) {
		std::cerr << "error: " << error.what() << "\n\n"
				  << "hint: pass the path of a valid LabVIEW bitfile "
				  << "(.lvbitx),\n"
				  << "      or run from the repository root to use the "
				  << "bundled\n"
				  << "      default test bitfile.\n";
		return 1;
	}
}