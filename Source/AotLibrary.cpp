#include "AotLibrary.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include "BasicBlock.h"
#include "COP_SCU.h"
#include "ee/FpAddTruncate.h"
#include "MemoryUtils.h"
#include "MIPS.h"
#include "ee/PS2OS.h"
#include "offsetof_def.h"
#include "string_format.h"
#include "xxhash.h"

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <dlfcn.h>
#define HAS_SHARED_LIBRARIES
#endif

extern "C"
{
	uint32 LWL_Proxy(uint32, uint32, CMIPS*);
	uint32 LWR_Proxy(uint32, uint32, CMIPS*);
	uint64 LDL_Proxy(uint32, uint64, CMIPS*);
	uint64 LDR_Proxy(uint32, uint64, CMIPS*);
	void SWL_Proxy(uint32, uint32, CMIPS*);
	void SWR_Proxy(uint32, uint32, CMIPS*);
	void SDL_Proxy(uint32, uint64, CMIPS*);
	void SDR_Proxy(uint32, uint64, CMIPS*);
	void MIPS_HandleTLBException(CMIPS*);
	void TrapHandler(CMIPS*);
	void VU_TestVectorNaN(CMIPS*, uint32, uint32);
}

using namespace Aot;

const std::vector<SYMBOL>& Aot::GetSymbols()
{
	// clang-format off
#define AOT_SYMBOL(name) SYMBOL{#name, reinterpret_cast<void*>(&name)}
	static const std::vector<SYMBOL> symbols =
	    {
	        AOT_SYMBOL(EmptyBlockHandler),
	        AOT_SYMBOL(MemoryUtils_GetByteProxy),
	        AOT_SYMBOL(MemoryUtils_GetHalfProxy),
	        AOT_SYMBOL(MemoryUtils_GetWordProxy),
	        AOT_SYMBOL(MemoryUtils_GetDoubleProxy),
	        AOT_SYMBOL(MemoryUtils_GetQuadProxy),
	        AOT_SYMBOL(MemoryUtils_SetByteProxy),
	        AOT_SYMBOL(MemoryUtils_SetHalfProxy),
	        AOT_SYMBOL(MemoryUtils_SetWordProxy),
	        AOT_SYMBOL(MemoryUtils_SetDoubleProxy),
	        AOT_SYMBOL(MemoryUtils_SetQuadProxy),
	        AOT_SYMBOL(LWL_Proxy),
	        AOT_SYMBOL(LWR_Proxy),
	        AOT_SYMBOL(LDL_Proxy),
	        AOT_SYMBOL(LDR_Proxy),
	        AOT_SYMBOL(SWL_Proxy),
	        AOT_SYMBOL(SWR_Proxy),
	        AOT_SYMBOL(SDL_Proxy),
	        AOT_SYMBOL(SDR_Proxy),
	        AOT_SYMBOL(FpAddTruncate),
	        AOT_SYMBOL(MIPS_HandleTLBException),
	        AOT_SYMBOL(TrapHandler),
	        AOT_SYMBOL(VU_TestVectorNaN),
	        AOT_SYMBOL(CPS2OS::TranslateAddress),
	        AOT_SYMBOL(CPS2OS::TranslateAddressTLB),
	        AOT_SYMBOL(CPS2OS::CheckTLBExceptions),
	        AOT_SYMBOL(CCOP_SCU::HandleTLBRead),
	        AOT_SYMBOL(CCOP_SCU::HandleTLBWrite),
	    };
#undef AOT_SYMBOL
	// clang-format on
	return symbols;
}

uint64 Aot::GetFingerprint()
{
	std::string description = string_format("version %d;", LIBRARY_VERSION);
	for(const auto& symbol : GetSymbols())
	{
		description += symbol.name;
		description += ";";
	}
	const uint64 layout[] =
	    {
	        sizeof(MIPSSTATE),
	        offsetof(CMIPS, m_State.nPC),
	        offsetof(CMIPS, m_State.nDelayedJumpAddr),
	        offsetof(CMIPS, m_State.nHasException),
	        offsetof(CMIPS, m_State.cycleQuota),
	        offsetof(CMIPS, m_State.nGPR),
	        offsetof(CMIPS, m_State.nHI),
	        offsetof(CMIPS, m_State.nLO),
	        offsetof(CMIPS, m_State.nHI1),
	        offsetof(CMIPS, m_State.nLO1),
	        offsetof(CMIPS, m_State.nSA),
	        offsetof(CMIPS, m_State.nCOP0),
	        offsetof(CMIPS, m_State.cop0_pccr),
	        offsetof(CMIPS, m_State.cop0_pcr),
	        offsetof(CMIPS, m_State.nCOP1),
	        offsetof(CMIPS, m_State.nCOP1A),
	        offsetof(CMIPS, m_State.nFCSR),
	        offsetof(CMIPS, m_State.nCOP2),
	        offsetof(CMIPS, m_State.nCOP2A),
	        offsetof(CMIPS, m_State.nCOP2VF_PreUp),
	        offsetof(CMIPS, m_State.nCOP2VF_UpRes),
	        offsetof(CMIPS, m_State.nCOP2Q),
	        offsetof(CMIPS, m_State.nCOP2I),
	        offsetof(CMIPS, m_State.nCOP2P),
	        offsetof(CMIPS, m_State.nCOP2R),
	        offsetof(CMIPS, m_State.nCOP2CF),
	        offsetof(CMIPS, m_State.nCOP2MF),
	        offsetof(CMIPS, m_State.nCOP2SF),
	        offsetof(CMIPS, m_State.nCOP2DF),
	        offsetof(CMIPS, m_State.nCOP2T),
	        offsetof(CMIPS, m_State.nCOP2VI),
	        offsetof(CMIPS, m_State.pipeQ),
	        offsetof(CMIPS, m_State.pipeP),
	        offsetof(CMIPS, m_State.pipeMac),
	        offsetof(CMIPS, m_State.pipeSticky),
	        offsetof(CMIPS, m_State.pipeClip),
	        offsetof(CMIPS, m_State.pipeFmacWrite),
	        offsetof(CMIPS, m_State.pipeTime),
	        offsetof(CMIPS, m_State.cmsar0),
	        offsetof(CMIPS, m_State.callMsEnabled),
	        offsetof(CMIPS, m_State.callMsAddr),
	        offsetof(CMIPS, m_State.savedIntReg),
	        offsetof(CMIPS, m_State.savedIntRegTemp),
	        offsetof(CMIPS, m_State.savedNextBlockIntRegIdx),
	        offsetof(CMIPS, m_State.savedNextBlockIntRegVal),
	        offsetof(CMIPS, m_State.savedNextBlockIntRegValTemp),
	        offsetof(CMIPS, m_State.xgkickAddress),
	        offsetof(CMIPS, m_vuMem),
	        offsetof(CMIPS, m_pageLookup),
	    };
	for(auto value : layout)
	{
		description += string_format("%d;", static_cast<int>(value));
	}
	return XXH3_64bits(description.data(), description.size());
}

BLOCK_KEY BLOCK_INFO::GetKey() const
{
	BLOCK_KEY key;
	key.category = category;
	key.size = static_cast<uint32>(code.size() * sizeof(uint32));

	auto hashData = code;
	for(const auto& reference : references)
	{
		hashData.push_back(reference.first - begin);
		hashData.push_back(reference.second);
	}
	auto hash = XXH3_128bits(hashData.data(), hashData.size() * sizeof(uint32));
	key.hash[0] = hash.low64;
	key.hash[1] = hash.high64;
	return key;
}

void Aot::WriteBlocksHeader(FILE* file)
{
	const uint32 header[2] = {BLOCKS_MAGIC, 1};
	fwrite(header, sizeof(header), 1, file);
}

void Aot::WriteBlock(FILE* file, const BLOCK_INFO& block)
{
	std::vector<uint32> data;
	data.push_back(block.category);
	data.push_back(block.begin);
	data.push_back(static_cast<uint32>(block.code.size()));
	data.push_back(static_cast<uint32>(block.references.size()));
	data.insert(std::end(data), std::begin(block.code), std::end(block.code));
	for(const auto& reference : block.references)
	{
		data.push_back(reference.first);
		data.push_back(reference.second);
	}
	fwrite(data.data(), sizeof(uint32), data.size(), file);
}

BlockInfoMap Aot::ReadBlocks(const fs::path& path)
{
	static const uint32 maxBlockInstructions = 0x1000;
	static const uint32 maxReferences = 0x10;

	auto file = fopen(path.string().c_str(), "rb");
	if(!file)
	{
		throw std::runtime_error(string_format("Failed to open '%s'.", path.string().c_str()));
	}

	BlockInfoMap blocks;
	uint32 header[2] = {};
	bool valid = (fread(header, sizeof(header), 1, file) == 1) && (header[0] == BLOCKS_MAGIC) && (header[1] == 1);
	while(valid)
	{
		//File might be truncated if it was being written to when program exited, keep what is valid
		uint32 blockHeader[4] = {};
		if(fread(blockHeader, sizeof(blockHeader), 1, file) != 1) break;
		if((blockHeader[2] == 0) || (blockHeader[2] > maxBlockInstructions) || (blockHeader[3] > maxReferences)) break;

		BLOCK_INFO block;
		block.category = blockHeader[0];
		block.begin = blockHeader[1];
		block.code.resize(blockHeader[2]);
		if(fread(block.code.data(), sizeof(uint32), block.code.size(), file) != block.code.size()) break;
		bool complete = true;
		for(uint32 i = 0; i < blockHeader[3]; i++)
		{
			uint32 reference[2] = {};
			if(fread(reference, sizeof(reference), 1, file) != 1)
			{
				complete = false;
				break;
			}
			block.references.push_back(std::make_pair(reference[0], reference[1]));
		}
		if(!complete) break;
		blocks.insert(std::make_pair(block.GetKey(), std::move(block)));
	}
	fclose(file);
	if(!valid)
	{
		throw std::runtime_error(string_format("'%s' is not a valid blocks file.", path.string().c_str()));
	}
	return blocks;
}

CLibrary& CLibrary::GetInstance()
{
	static CLibrary instance;
	return instance;
}

bool CLibrary::Load(const fs::path& path)
{
	if(m_header) return true;
#ifdef HAS_SHARED_LIBRARIES
	auto library = dlopen(path.string().c_str(), RTLD_NOW | RTLD_LOCAL);
	if(!library)
	{
		auto error = dlerror();
		m_status = error ? error : "failed to open library";
		return false;
	}
	auto header = reinterpret_cast<const LIBRARY_HEADER*>(dlsym(library, "play_aot_library"));
	if(!header || (header->magic != LIBRARY_MAGIC))
	{
		m_status = "not a block library";
		dlclose(library);
		return false;
	}
	const auto& symbols = GetSymbols();
	if((header->version != LIBRARY_VERSION) || (header->fingerprint != GetFingerprint()) || (header->symbolCount != symbols.size()))
	{
		m_status = "library was made for a different version of the emulator";
		dlclose(library);
		return false;
	}
	for(size_t i = 0; i < symbols.size(); i++)
	{
		header->symbols[i] = symbols[i].address;
	}
	m_header = header;
	m_status = string_format("%d blocks", header->blockCount);
	return true;
#else
	m_status = "not supported on this platform";
	return false;
#endif
}

bool CLibrary::IsLoaded() const
{
	return m_header != nullptr;
}

const std::string& CLibrary::GetStatus() const
{
	return m_status;
}

void CLibrary::SetMissingBlocksPath(const fs::path& path)
{
	std::lock_guard lock(m_missingBlocksMutex);
	if(m_missingBlocksFile)
	{
		fclose(m_missingBlocksFile);
		m_missingBlocksFile = nullptr;
	}
	m_missingBlocks.clear();

	BlockInfoMap blocks;
	try
	{
		if(fs::exists(path))
		{
			blocks = ReadBlocks(path);
		}
	}
	catch(const std::exception&)
	{
		//Start over if file is not valid
	}

	//Written again completely to get rid of incomplete blocks and of those that are in the library now
	m_missingBlocksFile = fopen(path.string().c_str(), "wb");
	if(!m_missingBlocksFile) return;
	WriteBlocksHeader(m_missingBlocksFile);
	for(const auto& [key, block] : blocks)
	{
		if(FindBlock(key)) continue;
		WriteBlock(m_missingBlocksFile, block);
		m_missingBlocks.insert(key);
	}
	fflush(m_missingBlocksFile);
	m_foundBlockCount = 0;
}

BlockFunction CLibrary::FindBlock(const BLOCK_KEY& key)
{
	if(!m_header) return nullptr;
	auto blocksEnd = m_header->blocks + m_header->blockCount;
	auto block = std::lower_bound(m_header->blocks, blocksEnd, key,
	                              [](const LIBRARY_BLOCK& item, const BLOCK_KEY& key) { return item.key < key; });
	if((block == blocksEnd) || !(block->key == key)) return nullptr;
	m_foundBlockCount++;
	return reinterpret_cast<BlockFunction>(const_cast<uint8*>(m_header->code + block->codeOffset));
}

void CLibrary::ReportMissingBlock(const BLOCK_KEY& key, const BLOCK_INFO& block)
{
	m_missingBlockCount++;
	std::lock_guard lock(m_missingBlocksMutex);
	if(!m_missingBlocksFile) return;
	if(!m_missingBlocks.insert(key).second) return;
	WriteBlock(m_missingBlocksFile, block);
	fflush(m_missingBlocksFile);
}

void CLibrary::SetScanOnly(bool scanOnly)
{
	m_scanOnly = scanOnly;
}

bool CLibrary::IsScanOnly() const
{
	return m_scanOnly;
}

uint32 CLibrary::GetBlockCount() const
{
	return m_header ? m_header->blockCount : 0;
}

uint32 CLibrary::GetFoundBlockCount() const
{
	return m_foundBlockCount;
}

uint32 CLibrary::GetMissingBlockCount() const
{
	return m_missingBlockCount;
}
