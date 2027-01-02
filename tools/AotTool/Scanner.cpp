#include "Scanner.h"
#include <cstring>
#include <set>
#include <stdexcept>
#include "AotLibrary.h"
#include "ELF.h"
#include "Ps2Const.h"
#include "StdStreamUtils.h"
#include "ee/Ee_SubSystem.h"
#include "ee/EeExecutor.h"
#include "ee/VUShared.h"
#include "ee/VuBasicBlock.h"
#include "ee/VuExecutor.h"
#include "iop/IopBios.h"
#include "iop/Iop_SubSystem.h"
#include "nlohmann/json.hpp"
#include "string_format.h"

typedef std::set<uint32> AddressSet;

struct RANGE
{
	uint32 start = 0;
	uint32 end = 0;
	bool Contains(uint32 address) const
	{
		return (address >= start) && (address < end);
	}
};

//Creating a block is enough to have it written in the blocks file, this makes sure that blocks
//are exactly what they would be when the emulator is running
template <typename ExecutorType>
class CScanExecutor : public ExecutorType
{
public:
	using ExecutorType::ExecutorType;

	uint32 CreateBlockAt(uint32 address)
	{
		if(!this->HasBlockAt(address))
		{
			this->PartitionFunction(address);
		}
		return this->FindBlockStartingAt(address)->GetEndAddress();
	}
};

template <typename ExecutorType, typename... Args>
static CScanExecutor<ExecutorType>* ReplaceExecutor(CMIPS& context, Args&&... args)
{
	context.m_emptyBlockHandler = nullptr;
	auto executor = new CScanExecutor<ExecutorType>(context, std::forward<Args>(args)...);
	context.m_executor.reset(executor);
	executor->Reset();
	return executor;
}

static uint32 ParseHex(const nlohmann::json& value)
{
	return static_cast<uint32>(std::stoul(value.get<std::string>(), nullptr, 16));
}

//Finds every address where a block could start inside of a range of instructions
static void FindBlockAddresses(CMIPS& context, const RANGE& range, AddressSet& addresses)
{
	const auto addAddress = [&](uint32 address) {
		if(((address & 3) == 0) && range.Contains(address)) addresses.insert(address);
	};

	uint32 upperValues[32] = {};
	uint32 previousOpcode = 0;
	for(uint32 address = range.start; address < range.end; address += 4)
	{
		uint32 opcode = context.m_pMemoryMap->GetInstruction(address);
		uint32 op = opcode >> 26;
		uint32 rs = (opcode >> 21) & 0x1F;
		uint32 rt = (opcode >> 16) & 0x1F;

		//Consider what follows some padding as the start of a function
		if((opcode != 0) && (previousOpcode == 0))
		{
			addAddress(address);
		}
		previousOpcode = opcode;

		//Function addresses loaded in registers
		if(op == 0x0F)
		{
			upperValues[rt] = opcode << 16;
		}
		else if((op == 0x08) || (op == 0x09) || (op == 0x19))
		{
			addAddress(upperValues[rs] + static_cast<int16>(opcode));
		}
		else if(op == 0x0D)
		{
			addAddress(upperValues[rs] | (opcode & 0xFFFF));
		}

		auto branchType = context.m_pArch->IsInstructionBranch(&context, address, opcode);
		if(branchType == MIPS_BRANCH_NORMAL)
		{
			uint32 target = context.m_pArch->GetInstructionEffectiveAddress(&context, address, opcode);
			if(target != MIPS_INVALID_PC) addAddress(target);
			//Delay slot can be outside of the block
			addAddress(address + 4);
			addAddress(address + 8);
		}
		else if(branchType == MIPS_BRANCH_NODELAY)
		{
			addAddress(address + 4);
		}
	}
}

template <typename ExecutorType>
static size_t CreateBlocks(CScanExecutor<ExecutorType>* executor, const RANGE& range, AddressSet addresses)
{
	size_t count = 0;
	while(!addresses.empty())
	{
		uint32 address = *addresses.begin();
		addresses.erase(addresses.begin());
		uint32 blockEnd = executor->CreateBlockAt(address);
		count++;
		//Very long blocks are split
		if((blockEnd - address) >= ExecutorType::MAX_BLOCK_SIZE)
		{
			if(range.Contains(blockEnd + 4)) addresses.insert(blockEnd + 4);
		}
	}
	return count;
}

static std::vector<RANGE> FindUsedRanges(CMIPS& context, uint32 start, uint32 end)
{
	static const uint32 maxGap = 0x100;
	std::vector<RANGE> result;
	for(uint32 address = start; address < end; address += 4)
	{
		if(context.m_pMemoryMap->GetInstruction(address) == 0) continue;
		if(result.empty() || (address > (result.back().end + maxGap)))
		{
			result.push_back({address, address});
		}
		result.back().end = std::min<uint32>(address + 8, end);
	}
	return result;
}

static bool IsVuInstruction(uint32 lower, uint32 upper)
{
	if(upper == 0) return false;
	if(upper & 0x06000000) return false;
	uint32 upperOp = upper & 0x3F;
	if((upperOp >= 0x30) && (upperOp < 0x3C)) return false;
	if((upperOp >= 0x3C) && (((upper >> 6) & 0x1F) > 0x0B)) return false;
	if(upper & VUShared::VU_UPPEROP_BIT_I) return true;
	static const std::set<uint32> lowerOps =
	    {
	        0x00, 0x01, 0x04, 0x05, 0x08, 0x09, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x1A, 0x1B, 0x1C,
	        0x20, 0x21, 0x24, 0x25, 0x28, 0x29, 0x2C, 0x2D, 0x2E, 0x2F, 0x40};
	return lowerOps.find(lower >> 25) != std::end(lowerOps);
}

//VU programs are either sent as is or are copied with MPG commands added by the game while it's running.
//In the latter case, space is reserved for those commands inside of the program. Since programs don't have
//any specific header, they are found by looking for data that looks like VU instructions.
static std::vector<std::vector<uint32>> FindVuPrograms(const std::vector<uint8>& elfData)
{
	static const size_t minSeedSize = 16;
	static const size_t maxSeedDistance = 0x20;
	static const uint32 upperNop = 0x2FF;

	auto words = reinterpret_cast<const uint32*>(elfData.data());
	size_t instructionCount = elfData.size() / 8;

	struct REGION
	{
		size_t start;
		size_t end;
	};
	std::vector<REGION> regions;
	size_t seedStart = 0;
	bool seedHasNop = false;
	for(size_t i = 0; i <= instructionCount; i++)
	{
		if((i != instructionCount) && IsVuInstruction(words[i * 2], words[(i * 2) + 1]))
		{
			if((words[(i * 2) + 1] & 0x7FF) == upperNop) seedHasNop = true;
			continue;
		}
		if(((i - seedStart) >= minSeedSize) && seedHasNop)
		{
			if(regions.empty() || ((seedStart - regions.back().end) > maxSeedDistance))
			{
				regions.push_back({seedStart, i});
			}
			regions.back().end = i;
		}
		seedStart = i + 1;
		seedHasNop = false;
	}

	std::vector<std::vector<uint32>> programs;
	for(const auto& region : regions)
	{
		std::vector<uint32> program;
		const auto endProgram = [&]() {
			if(!program.empty()) programs.push_back(std::move(program));
			program.clear();
		};
		for(size_t i = region.start; i < region.end; i++)
		{
			uint32 lower = words[(i * 2) + 0];
			uint32 upper = words[(i * 2) + 1];
			bool isReservedSpace = (lower == ~0U) && (upper == ~0U);
			bool isPadding = (lower == 0) && (upper == 0);
			if(isReservedSpace) continue;
			if(isPadding)
			{
				endProgram();
				continue;
			}
			program.push_back(lower);
			program.push_back(upper);
		}
		endProgram();
	}
	return programs;
}

static void ScanVuPrograms(Ee::CSubSystem& ee, const std::vector<uint8>& elfData)
{
	//Blocks that would be cut by the end of a part are found in the next one
	static const uint32 overlapSize = 0x800;

	auto programs = FindVuPrograms(elfData);
	size_t programSize = 0;
	size_t blockCount = 0;
	for(const auto& program : programs)
	{
		uint32 size = static_cast<uint32>(program.size() * 4);
		programSize += size;
		for(uint32 vuIndex = 0; vuIndex < 2; vuIndex++)
		{
			uint32 microMemSize = (vuIndex == 0) ? PS2::MICROMEM0SIZE : PS2::MICROMEM1SIZE;
			auto& context = (vuIndex == 0) ? ee.m_VU0 : ee.m_VU1;
			auto microMem = (vuIndex == 0) ? ee.m_microMem0 : ee.m_microMem1;
			uint32 partStart = 0;
			while(1)
			{
				//Leave some space for the delay slot of a branch that would be at the end
				uint32 partSize = std::min<uint32>(microMemSize - 0x10, size - partStart);
				bool isLast = (partStart + partSize) == size;
				memset(microMem, 0, microMemSize);
				memcpy(microMem, reinterpret_cast<const uint8*>(program.data()) + partStart, partSize);
				auto executor = ReplaceExecutor<CVuExecutor>(context, microMemSize);
				uint32 scanEnd = isLast ? partSize : (partSize - overlapSize);
				AddressSet addresses;
				const auto addAddress = [&](uint32 address) {
					if(((address & 7) == 0) && (address < scanEnd)) addresses.insert(address);
				};
				//A program can have many entry points, those are usually a list of branches at its start
				addAddress(0);
				for(uint32 address = 0; address < partSize; address += 8)
				{
					uint32 lower = context.m_pMemoryMap->GetInstruction(address + 0);
					uint32 upper = context.m_pMemoryMap->GetInstruction(address + 4);
					bool isLowerConstant = (upper & VUShared::VU_UPPEROP_BIT_I) != 0;
					if(upper & VUShared::VU_UPPEROP_BIT_E)
					{
						addAddress(address + 0x10);
					}
					if(upper & (VUShared::VU_UPPEROP_BIT_D | VUShared::VU_UPPEROP_BIT_T))
					{
						addAddress(address + 0x08);
					}
					if(!isLowerConstant && (context.m_pArch->IsInstructionBranch(&context, address, lower) == MIPS_BRANCH_NORMAL))
					{
						uint32 target = context.m_pArch->GetInstructionEffectiveAddress(&context, address, lower);
						if(target != MIPS_INVALID_PC) addAddress(target);
						addAddress(address + 0x10);
					}
				}
				while(!addresses.empty())
				{
					uint32 address = *addresses.begin();
					addresses.erase(addresses.begin());
					uint32 blockEnd = executor->CreateBlockAt(address);
					blockCount++;
					if((blockEnd + 4 - address) >= CVuExecutor::MAX_BLOCK_SIZE) addAddress(blockEnd + 4);
				}
				if(isLast) break;
				partStart += scanEnd;
			}
		}
	}
	printf("VU: %zu programs, %zu instructions, %zu blocks.\n", programs.size(), programSize / 8, blockCount);
}

static void LoadExecutable(CELF<ELFTRAITS32>& elf, const std::vector<uint8>& elfData, uint8* ram)
{
	memset(ram + 0x100000, 0, PS2::EE_RAM_SIZE - 0x100000);
	for(uint32 i = 0; i < elf.GetHeader().nProgHeaderCount; i++)
	{
		auto program = elf.GetProgram(i);
		static const uint32 typeLoad = 1;
		if(!program || (program->nType != typeLoad)) continue;
		if(((static_cast<uint64>(program->nVAddress) + program->nFileSize) > PS2::EE_RAM_SIZE) ||
		   ((static_cast<uint64>(program->nOffset) + program->nFileSize) > elfData.size()))
		{
			throw std::runtime_error("Invalid program header.");
		}
		memcpy(ram + program->nVAddress, elfData.data() + program->nOffset, program->nFileSize);
	}
}

//Section headers are not reliable, look for instructions that are common in code but not in data
static void FindCodeRanges(CMIPS& context, const RANGE& programRange, std::vector<RANGE>& result)
{
	static const uint32 pageSize = 0x1000;
	static const uint32 minCodeInstructions = 3;
	for(uint32 page = programRange.start & ~(pageSize - 1); page < programRange.end; page += pageSize)
	{
		uint32 count = 0;
		for(uint32 address = page; address < (page + pageSize); address += 4)
		{
			uint32 opcode = context.m_pMemoryMap->GetInstruction(address);
			bool isReturn = (opcode == 0x03E00008);
			bool isStackAdjustment = (opcode >> 16) == 0x27BD;
			bool isCall = ((opcode >> 26) == 0x03) && programRange.Contains((opcode & 0x03FFFFFF) * 4);
			if(isReturn || isStackAdjustment || isCall) count++;
		}
		if(count < minCodeInstructions) continue;
		if(result.empty() || (result.back().end != page))
		{
			result.push_back({page, page});
		}
		result.back().end = page + pageSize;
	}
}

void ScanExecutable(const fs::path& elfPath, const std::vector<fs::path>& arcadeDefPaths, const fs::path& outputPath)
{
	std::vector<uint8> elfData;
	{
		auto stream = Framework::CreateInputStdStream(elfPath.native());
		elfData.resize(stream.GetLength());
		stream.Read(elfData.data(), elfData.size());
	}
	CELF<ELFTRAITS32> elf(elfData.data(), elfData.size());

	auto& library = Aot::CLibrary::GetInstance();
	library.SetMissingBlocksPath(outputPath);
	library.SetScanOnly(true);

	Iop::CSubSystem iop(true);
	Ee::CSubSystem ee(iop.m_ram, *static_cast<CIopBios*>(iop.m_bios.get()));
	iop.Reset();
	ee.Reset(PS2::EE_EXT_RAM_SIZE);

	//Routines that are made by the emulator
	{
		auto executor = ReplaceExecutor<CEeExecutor>(ee.m_EE, ee.m_ram);
		for(const auto& [start, end] : {std::make_pair<uint32, uint32>(0, 0x100000), std::make_pair<uint32, uint32>(PS2::EE_BIOS_ADDR, PS2::EE_BIOS_ADDR + PS2::EE_BIOS_SIZE)})
		{
			for(const auto& range : FindUsedRanges(ee.m_EE, start, end))
			{
				AddressSet addresses;
				FindBlockAddresses(ee.m_EE, range, addresses);
				addresses.insert(range.start);
				printf("EE system: 0x%08X - 0x%08X, %zu blocks.\n", range.start, range.end, CreateBlocks(executor, range, addresses));
			}
		}
		executor->Reset(); //Removes memory protection

		auto iopExecutor = ReplaceExecutor<CGenericMipsExecutor<BlockLookupOneWay>>(iop.m_cpu, static_cast<uint32>(PS2::IOP_RAM_SIZE * 4), BLOCK_CATEGORY_PS2_IOP);
		for(const auto& range : FindUsedRanges(iop.m_cpu, 0, PS2::IOP_RAM_SIZE))
		{
			AddressSet addresses;
			FindBlockAddresses(iop.m_cpu, range, addresses);
			addresses.insert(range.start);
			printf("IOP system: 0x%08X - 0x%08X, %zu blocks.\n", range.start, range.end, CreateBlocks(iopExecutor, range, addresses));
		}
	}

	ScanVuPrograms(ee, elfData);

	//Game's code
	std::vector<RANGE> codeRanges;
	const auto& header = elf.GetHeader();
	LoadExecutable(elf, elfData, ee.m_ram);
	for(uint32 i = 0; i < header.nProgHeaderCount; i++)
	{
		auto program = elf.GetProgram(i);
		static const uint32 typeLoad = 1;
		if(!program || (program->nType != typeLoad)) continue;
		FindCodeRanges(ee.m_EE, {program->nVAddress, program->nVAddress + program->nFileSize}, codeRanges);
	}
	if(codeRanges.empty())
	{
		throw std::runtime_error("No code was found in executable.");
	}
	for(const auto& range : codeRanges)
	{
		printf("EE code: 0x%08X - 0x%08X.\n", range.start, range.end);
	}

	AddressSet pointers;
	for(size_t i = 0; (i + 4) <= elfData.size(); i += 4)
	{
		uint32 value = 0;
		memcpy(&value, elfData.data() + i, sizeof(uint32));
		if(value & 3) continue;
		for(const auto& range : codeRanges)
		{
			if(range.Contains(value)) pointers.insert(value);
		}
	}

	auto configs = arcadeDefPaths;
	configs.insert(std::begin(configs), fs::path());
	for(const auto& config : configs)
	{
		LoadExecutable(elf, elfData, ee.m_ram);

		CEeExecutor::IdleLoopBlockMap idleLoopBlocks;
		if(!config.empty())
		{
			auto stream = Framework::CreateInputStdStream(config.native());
			std::string text(stream.GetLength(), 0);
			stream.Read(text.data(), text.size());
			auto definition = nlohmann::json::parse(text);
			if(definition.contains("patches"))
			{
				for(const auto& patch : definition["patches"])
				{
					uint32 address = ParseHex(patch["address"]);
					if(address >= PS2::EE_RAM_SIZE) continue;
					*reinterpret_cast<uint32*>(ee.m_ram + address) = ParseHex(patch["value"]);
				}
			}
			if(definition.contains("idleLoopBlocks"))
			{
				for(const auto& idleLoopBlock : definition["idleLoopBlocks"])
				{
					idleLoopBlocks.insert(std::make_pair(ParseHex(idleLoopBlock), std::optional<CEeExecutor::CachedBlockKey>()));
				}
			}
		}

		size_t blockCount = 0;
		for(const auto& range : codeRanges)
		{
			AddressSet addresses;
			FindBlockAddresses(ee.m_EE, range, addresses);
			for(auto pointer : pointers)
			{
				if(range.Contains(pointer)) addresses.insert(pointer);
			}
			if(range.Contains(header.nEntryPoint)) addresses.insert(header.nEntryPoint);
			addresses.insert(range.start);

			//Work on a few addresses at a time to keep memory usage low
			static const size_t batchSize = 2000;
			while(!addresses.empty())
			{
				AddressSet batch;
				while(!addresses.empty() && (batch.size() < batchSize))
				{
					batch.insert(*addresses.begin());
					addresses.erase(addresses.begin());
				}
				auto executor = ReplaceExecutor<CEeExecutor>(ee.m_EE, ee.m_ram);
				executor->SetIdleLoopBlocks(idleLoopBlocks);
				blockCount += CreateBlocks(executor, range, batch);
				executor->Reset(); //Removes memory protection
			}
		}
		printf("EE%s%s: %zu blocks.\n", config.empty() ? "" : " ", config.filename().string().c_str(), blockCount);
	}

	//Code for VU1 depends on flags being used by some program, which might not be one of those that were found
	{
		auto blocks = Aot::ReadBlocks(outputPath);
		size_t variantCount = 0;
		for(auto [key, block] : blocks)
		{
			static const uint32 vu1 = BLOCK_CATEGORY_PS2_VU | CVuBasicBlock::COMPILE_VARIANT_VU1;
			if((block.category & vu1) != vu1) continue;
			block.category ^= VUShared::COMPILEHINT_SKIP_STICKY_UPDATE;
			library.ReportMissingBlock(block.GetKey(), block);
			variantCount++;
		}
		printf("VU1 variants: %zu blocks.\n", variantCount);
	}
}

void ScanIopImages(const std::vector<fs::path>& imagePaths, const fs::path& outputPath)
{
	auto& library = Aot::CLibrary::GetInstance();
	library.SetMissingBlocksPath(outputPath);
	library.SetScanOnly(true);

	Iop::CSubSystem iop(true);
	iop.Reset();
	for(const auto& imagePath : imagePaths)
	{
		auto stream = Framework::CreateInputStdStream(imagePath.native());
		uint32 size = static_cast<uint32>(stream.GetLength()) & ~3;
		uint32 base = static_cast<uint32>(std::stoul(imagePath.stem().string(), nullptr, 16));
		if((base & 3) || (base >= PS2::IOP_RAM_SIZE) || (size > (PS2::IOP_RAM_SIZE - base)))
		{
			throw std::runtime_error("Invalid IOP image.");
		}
		memset(iop.m_ram, 0, PS2::IOP_RAM_SIZE);
		stream.Read(iop.m_ram + base, size);

		RANGE range = {base, base + size};
		AddressSet addresses;
		FindBlockAddresses(iop.m_cpu, range, addresses);
		for(uint32 address = range.start; address < range.end; address += 4)
		{
			uint32 value = iop.m_cpu.m_pMemoryMap->GetInstruction(address);
			if(((value & 3) == 0) && range.Contains(value)) addresses.insert(value);
		}
		addresses.insert(range.start);

		auto executor = ReplaceExecutor<CGenericMipsExecutor<BlockLookupOneWay>>(iop.m_cpu, static_cast<uint32>(PS2::IOP_RAM_SIZE * 4), BLOCK_CATEGORY_PS2_IOP);
		printf("IOP image: 0x%08X - 0x%08X, %zu blocks.\n", range.start, range.end, CreateBlocks(executor, range, addresses));
	}
}
