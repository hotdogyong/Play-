#pragma once

#include <memory>
#include <vector>
#include "AotLibrary.h"
#include "BasicBlock.h"
#include "COP_FPU.h"
#include "COP_SCU.h"
#include "MIPS.h"
#include "ee/COP_VU.h"
#include "ee/MA_EE.h"
#include "ee/MA_VU.h"

//Minimal environment in which blocks can be compiled and executed without the rest of the emulator.
//All of RAM is mapped to a small buffer, what would be an access to some hardware register is only logged.

class CBlockContext
{
public:
	enum PROCESSOR
	{
		PROCESSOR_EE,
		PROCESSOR_IOP,
		PROCESSOR_VU0,
		PROCESSOR_VU1,
		PROCESSOR_MAX,
	};

	enum
	{
		WORK_RAM_SIZE = 0x40000,
	};

	CBlockContext(PROCESSOR);
	CBlockContext(const CBlockContext&) = delete;
	~CBlockContext();

	static PROCESSOR GetProcessor(const Aot::BLOCK_INFO&);

	//Throws if the block that is created doesn't match the description
	std::unique_ptr<CBasicBlock> CreateBlock(const Aot::BLOCK_INFO&);

	CMIPS& GetCpu();
	uint8* GetWorkRam();
	uint8* GetVuMem();

	uint64 GetAccessHash() const;
	void ResetAccessHash();

private:
	struct FREE_DELETER
	{
		void operator()(void*) const;
	};
	typedef std::unique_ptr<uint8, FREE_DELETER> BufferPtr;
	static BufferPtr MakeBuffer(size_t);

	void WriteInstruction(uint32, uint32);
	uint32 HandleRead(uint32);
	uint32 HandleWrite(uint32, uint32);

	PROCESSOR m_processor;
	BufferPtr m_code;
	BufferPtr m_biosCode;
	BufferPtr m_workRam;
	BufferPtr m_vuMem;
	uint64 m_accessHash = 0;

	std::unique_ptr<CMIPS> m_cpu;
	std::unique_ptr<CMIPSArchitecture> m_arch;
	CCOP_SCU m_copScu;
	CCOP_FPU m_copFpu;
	CCOP_VU m_copVu;
};
