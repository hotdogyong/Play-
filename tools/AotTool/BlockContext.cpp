#include "BlockContext.h"
#include <cstdlib>
#include <stdexcept>
#include "AlignedAlloc.h"
#include "Ps2Const.h"
#include "ee/EeBasicBlock.h"
#include "ee/PS2OS.h"
#include "ee/VuBasicBlock.h"
#include "string_format.h"

static const uint32 g_categoryMasks[] = {0xFFFF0000, 0xFFFFF000};

void CBlockContext::FREE_DELETER::operator()(void* buffer) const
{
	framework_aligned_free(buffer);
}

CBlockContext::BufferPtr CBlockContext::MakeBuffer(size_t size)
{
	auto buffer = BufferPtr(reinterpret_cast<uint8*>(framework_aligned_alloc(size, 0x1000)));
	memset(buffer.get(), 0, size);
	return buffer;
}

CBlockContext::CBlockContext(PROCESSOR processor)
    : m_processor(processor)
    , m_copScu((processor == PROCESSOR_IOP) ? MIPS_REGSIZE_32 : MIPS_REGSIZE_64)
    , m_copFpu(MIPS_REGSIZE_64)
    , m_copVu(MIPS_REGSIZE_64)
{
	using namespace std::placeholders;

	bool isVu = (processor == PROCESSOR_VU0) || (processor == PROCESSOR_VU1);
	m_cpu = std::make_unique<CMIPS>(MEMORYMAP_ENDIAN_LSBF, !isVu);

	auto readHandler = std::bind(&CBlockContext::HandleRead, this, _1);
	auto writeHandler = std::bind(&CBlockContext::HandleWrite, this, _1, _2);

	if(isVu)
	{
		uint32 microMemSize = (processor == PROCESSOR_VU1) ? PS2::MICROMEM1SIZE : PS2::MICROMEM0SIZE;
		uint32 vuMemSize = (processor == PROCESSOR_VU1) ? PS2::VUMEM1SIZE : PS2::VUMEM0SIZE;
		m_code = MakeBuffer(microMemSize);
		m_vuMem = MakeBuffer(vuMemSize);
		m_arch = std::make_unique<CMA_VU>(vuMemSize - 1);
		m_cpu->m_pMemoryMap->InsertInstructionMap(0, microMemSize - 1, m_code.get(), 0);
		m_cpu->m_pMemoryMap->InsertReadMap(0, 0xFFFFFFFF, readHandler, 0);
		m_cpu->m_pMemoryMap->InsertWriteMap(0, 0xFFFFFFFF, writeHandler, 0);
		m_cpu->m_pAddrTranslator = CMIPS::TranslateAddress64;
	}
	else
	{
		uint32 ramSize = (processor == PROCESSOR_EE) ? PS2::EE_RAM_SIZE : (PS2::IOP_RAM_SIZE * 4);
		m_code = MakeBuffer(ramSize);
		m_vuMem = MakeBuffer(PS2::VUMEM0SIZE);
		m_workRam = MakeBuffer(WORK_RAM_SIZE);
		m_cpu->m_pMemoryMap->InsertInstructionMap(0, ramSize - 1, m_code.get(), 0);
		//RAM will only be read through this to analyze instructions, generated code will use the page table
		m_cpu->m_pMemoryMap->InsertReadMap(0, ramSize - 1, m_code.get(), 0);
		m_cpu->m_pMemoryMap->InsertReadMap(ramSize, 0xFFFFFFFF, readHandler, 1);
		m_cpu->m_pMemoryMap->InsertWriteMap(0, 0xFFFFFFFF, writeHandler, 0);
		for(uint32 address = 0; address < ramSize; address += WORK_RAM_SIZE)
		{
			for(uint32 base : {0x00000000U, 0x80000000U, 0xA0000000U})
			{
				m_cpu->MapPages(base | address, WORK_RAM_SIZE, m_workRam.get());
			}
		}
		m_cpu->m_pCOP[0] = &m_copScu;
		if(processor == PROCESSOR_EE)
		{
			m_biosCode = MakeBuffer(PS2::EE_BIOS_SIZE);
			m_cpu->m_pMemoryMap->InsertInstructionMap(PS2::EE_BIOS_ADDR, PS2::EE_BIOS_ADDR + PS2::EE_BIOS_SIZE - 1, m_biosCode.get(), 1);
			m_arch = std::make_unique<CMA_EE>();
			m_cpu->m_pCOP[1] = &m_copFpu;
			m_cpu->m_pCOP[2] = &m_copVu;
			m_cpu->m_pAddrTranslator = CPS2OS::TranslateAddress;
		}
		else
		{
			m_arch = std::make_unique<CMA_MIPSIV>(MIPS_REGSIZE_32);
			m_cpu->m_pAddrTranslator = CMIPS::TranslateAddress64;
		}
	}
	m_cpu->m_vuMem = m_vuMem.get();
	m_cpu->m_pArch = m_arch.get();
}

CBlockContext::~CBlockContext() = default;

CBlockContext::PROCESSOR CBlockContext::GetProcessor(const Aot::BLOCK_INFO& blockInfo)
{
	for(auto mask : g_categoryMasks)
	{
		switch(blockInfo.category & mask)
		{
		case BLOCK_CATEGORY_PS2_EE:
			return PROCESSOR_EE;
		case BLOCK_CATEGORY_PS2_IOP:
			return PROCESSOR_IOP;
		case BLOCK_CATEGORY_PS2_VU:
			return (blockInfo.category & CVuBasicBlock::COMPILE_VARIANT_VU1) ? PROCESSOR_VU1 : PROCESSOR_VU0;
		}
	}
	throw std::runtime_error("Unknown block category.");
}

std::unique_ptr<CBasicBlock> CBlockContext::CreateBlock(const Aot::BLOCK_INFO& blockInfo)
{
	assert(GetProcessor(blockInfo) == m_processor);

	uint32 begin = blockInfo.begin;
	uint32 end = begin + static_cast<uint32>(blockInfo.code.size() * 4) - 4;
	for(const auto& reference : blockInfo.references)
	{
		WriteInstruction(reference.first, reference.second);
	}
	for(size_t i = 0; i < blockInfo.code.size(); i++)
	{
		WriteInstruction(begin + static_cast<uint32>(i * 4), blockInfo.code[i]);
	}

	std::unique_ptr<CBasicBlock> result;
	switch(m_processor)
	{
	case PROCESSOR_EE:
	{
		auto block = std::make_unique<CEeBasicBlock>(*m_cpu, begin, end, BLOCK_CATEGORY_PS2_EE);
		block->SetFpRoundingMode(static_cast<Jitter::CJitter::ROUNDINGMODE>(blockInfo.category & CEeBasicBlock::COMPILE_VARIANT_ROUNDING_MODE_MASK));
		if(blockInfo.category & CEeBasicBlock::COMPILE_VARIANT_IDLE_LOOP)
		{
			block->SetIsIdleLoopBlock();
		}
		if(blockInfo.category & CEeBasicBlock::COMPILE_VARIANT_ACCURATE_ADD_SUB)
		{
			block->AddBlockCompileHints(CMA_EE::COMPILEHINT_FPU_USE_ACCURATE_ADD_SUB);
		}
		bool useTlb = (blockInfo.category & CEeBasicBlock::COMPILE_VARIANT_TLB) != 0;
		m_cpu->m_pAddrTranslator = useTlb ? CPS2OS::TranslateAddressTLB : CPS2OS::TranslateAddress;
		m_cpu->m_TLBExceptionChecker = useTlb ? CPS2OS::CheckTLBExceptions : nullptr;
		result = std::move(block);
	}
	break;
	case PROCESSOR_IOP:
		result = std::make_unique<CBasicBlock>(*m_cpu, begin, end, BLOCK_CATEGORY_PS2_IOP);
		break;
	default:
	{
		auto block = std::make_unique<CVuBasicBlock>(*m_cpu, begin, end, BLOCK_CATEGORY_PS2_VU);
		block->AddBlockCompileHints(blockInfo.category & CVuBasicBlock::COMPILE_VARIANT_HINTS_MASK);
		result = std::move(block);
	}
	break;
	}

	if(!(result->GetAotBlockInfo().GetKey() == blockInfo.GetKey()))
	{
		throw std::runtime_error(string_format("Block at 0x%08X (0x%08X) can't be reproduced.", begin, blockInfo.category));
	}
	return result;
}

CMIPS& CBlockContext::GetCpu()
{
	return *m_cpu;
}

uint8* CBlockContext::GetWorkRam()
{
	return m_workRam.get();
}

uint8* CBlockContext::GetVuMem()
{
	return m_vuMem.get();
}

uint64 CBlockContext::GetAccessHash() const
{
	return m_accessHash;
}

void CBlockContext::ResetAccessHash()
{
	m_accessHash = 0;
}

void CBlockContext::WriteInstruction(uint32 address, uint32 opcode)
{
	auto map = m_cpu->m_pMemoryMap->GetInstructionMap(address);
	if(!map || ((address & 3) != 0))
	{
		//Something that's not backed by memory reads as an invalid instruction
		if(opcode == 0xCCCCCCCC) return;
		throw std::runtime_error(string_format("Invalid instruction address 0x%08X.", address));
	}
	*reinterpret_cast<uint32*>(reinterpret_cast<uint8*>(map->pPointer) + (address - map->nStart)) = opcode;
}

uint32 CBlockContext::HandleRead(uint32 address)
{
	m_accessHash = (m_accessHash ^ address) * 0x9E3779B97F4A7C15ULL;
	return (address * 0x01000193) ^ 0x1234567;
}

uint32 CBlockContext::HandleWrite(uint32 address, uint32 value)
{
	m_accessHash = (m_accessHash ^ address) * 0x9E3779B97F4A7C15ULL;
	m_accessHash = (m_accessHash ^ value) * 0x9E3779B97F4A7C15ULL;
	return 0;
}
