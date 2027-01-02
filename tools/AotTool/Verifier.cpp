#include "Verifier.h"
#include <cfenv>
#include <cstring>
#include <map>
#include <random>
#include <setjmp.h>
#include <signal.h>
#include "BlockContext.h"
#include "FpUtils.h"
#include "Jitter_CodeGenFactory.h"
#include "MemStream.h"
#include "MipsJitter.h"
#include "Ps2Const.h"

static sigjmp_buf g_crashJump;

static void CrashHandler(int)
{
	siglongjmp(g_crashJump, 1);
}

static float MakeFloat(std::mt19937& random)
{
	//Mostly reasonable numbers, with some special ones
	switch(random() % 12)
	{
	case 0:
		return 0;
	case 1:
		return -0.f;
	default:
	{
		uint32 value = (random() & 0x807FFFFF) | (((random() % 40) + 107) << 23);
		float result = 0;
		memcpy(&result, &value, sizeof(float));
		return result;
	}
	}
}

static void RandomizeState(CBlockContext& context, CBlockContext::PROCESSOR processor, uint32 begin, std::mt19937& random)
{
	auto& cpu = context.GetCpu();
	auto& state = cpu.m_State;
	memset(&state, 0, sizeof(MIPSSTATE));
	state.nPC = begin;
	state.nDelayedJumpAddr = MIPS_INVALID_PC;
	state.cycleQuota = 0x2000;

	bool isVu = (processor == CBlockContext::PROCESSOR_VU0) || (processor == CBlockContext::PROCESSOR_VU1);
	if(!isVu)
	{
		for(uint32 i = 1; i < 32; i++)
		{
			bool isAddress = (random() % 4) != 0;
			if(isAddress)
			{
				uint32 address = 0x01000000 + (random() & 0x003FFFF0);
				state.nGPR[i].nV[0] = address;
			}
			else
			{
				state.nGPR[i].nV[0] = random() >> (random() % 32);
				state.nGPR[i].nV[1] = (state.nGPR[i].nV[0] & 0x80000000) ? ~0U : 0;
			}
			state.nGPR[i].nV[2] = random();
			state.nGPR[i].nV[3] = random();
		}
		for(auto registers : {state.nHI, state.nLO, state.nHI1, state.nLO1})
		{
			registers[0] = random();
			registers[1] = (registers[0] & 0x80000000) ? ~0U : 0;
		}
		state.nSA = (random() % 16);
		for(auto& value : state.nCOP1)
		{
			float number = MakeFloat(random);
			memcpy(&value, &number, sizeof(float));
		}
		auto workRam = reinterpret_cast<uint32*>(context.GetWorkRam());
		for(uint32 i = 0; i < CBlockContext::WORK_RAM_SIZE / 4; i++)
		{
			workRam[i] = (i & 1) ? (0x01000000 + (random() & 0x003FFFF0)) : (random() >> (random() % 32));
		}
	}

	for(uint32 i = 0; i < 32; i++)
	{
		for(auto& value : state.nCOP2[i].nV)
		{
			float number = MakeFloat(random);
			memcpy(&value, &number, sizeof(float));
		}
	}
	for(auto& value : state.nCOP2A.nV)
	{
		float number = MakeFloat(random);
		memcpy(&value, &number, sizeof(float));
	}
	state.nCOP2[0].nD0 = 0;
	state.nCOP2[0].nV2 = 0;
	state.nCOP2[0].nV3 = 0x3F800000;
	for(uint32 i = 1; i < 16; i++)
	{
		state.nCOP2VI[i] = random() & ((random() & 1) ? 0x3F : 0xFFFF);
	}
	{
		float number = MakeFloat(random);
		memcpy(&state.nCOP2Q, &number, sizeof(float));
		number = MakeFloat(random);
		memcpy(&state.nCOP2I, &number, sizeof(float));
		number = MakeFloat(random);
		memcpy(&state.nCOP2P, &number, sizeof(float));
	}
	state.nCOP2R = 0x3F800000 | (random() & 0x7FFFFF);

	if(auto vuMem = context.GetVuMem())
	{
		uint32 vuMemSize = (processor == CBlockContext::PROCESSOR_VU1) ? PS2::VUMEM1SIZE : PS2::VUMEM0SIZE;
		for(uint32 i = 0; i < vuMemSize; i += 4)
		{
			float number = MakeFloat(random);
			memcpy(vuMem + i, &number, sizeof(float));
		}
	}
}

struct RESULT
{
	bool crashed = false;
	MIPSSTATE state;
	std::vector<uint8> memory;
	uint64 accessHash = 0;
};

static RESULT Execute(CBlockContext& context, CBlockContext::PROCESSOR processor, uint32 begin, uint32 seed, const std::function<void(CMIPS*)>& function)
{
	RESULT result;
	std::mt19937 random(seed);
	RandomizeState(context, processor, begin, random);
	context.ResetAccessHash();
	if(sigsetjmp(g_crashJump, 1) == 0)
	{
		function(&context.GetCpu());
	}
	else
	{
		result.crashed = true;
	}
	result.state = context.GetCpu().m_State;
	result.accessHash = context.GetAccessHash();
	if(auto workRam = context.GetWorkRam())
	{
		result.memory.insert(std::end(result.memory), workRam, workRam + CBlockContext::WORK_RAM_SIZE);
	}
	if(auto vuMem = context.GetVuMem())
	{
		uint32 vuMemSize = (processor == CBlockContext::PROCESSOR_VU1) ? PS2::VUMEM1SIZE : PS2::VUMEM0SIZE;
		result.memory.insert(std::end(result.memory), vuMem, vuMem + vuMemSize);
	}
	return result;
}

static bool IsSameData(const void* libraryData, const void* interpreterData, size_t size)
{
	assert((size & 3) == 0);
	auto libraryWords = reinterpret_cast<const uint32*>(libraryData);
	auto interpreterWords = reinterpret_cast<const uint32*>(interpreterData);
	for(size_t i = 0; i < (size / 4); i++)
	{
		if(libraryWords[i] == interpreterWords[i]) continue;
#if defined(__x86_64__)
		//This CPU gives a different result when a float that's too large is converted to an integer
		if((libraryWords[i] == 0x80000000) && (interpreterWords[i] == 0x7FFFFFFF)) continue;
#endif
		return false;
	}
	return true;
}

bool VerifyBlocks(const Aot::BlockInfoMap& blocks, uint32 maxBlockCount)
{
	static const char* processorNames[CBlockContext::PROCESSOR_MAX] = {"EE", "IOP", "VU0", "VU1"};
	static const uint32 runCount = 3;

	fesetround(FE_TOWARDZERO);
	FpUtils::SetDenormalHandlingMode();
	for(int signalId : {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE})
	{
		signal(signalId, &CrashHandler);
	}

	auto& library = Aot::CLibrary::GetInstance();

	std::vector<const Aot::BLOCK_INFO*> processorBlocks[CBlockContext::PROCESSOR_MAX];
	for(const auto& blockPair : blocks)
	{
		processorBlocks[CBlockContext::GetProcessor(blockPair.second)].push_back(&blockPair.second);
	}

	bool success = true;
	for(uint32 processorIndex = 0; processorIndex < CBlockContext::PROCESSOR_MAX; processorIndex++)
	{
		auto processor = static_cast<CBlockContext::PROCESSOR>(processorIndex);
		auto& candidates = processorBlocks[processorIndex];
		if(candidates.empty()) continue;
		std::shuffle(std::begin(candidates), std::end(candidates), std::mt19937(1));
		if(candidates.size() > maxBlockCount) candidates.resize(maxBlockCount);

		CBlockContext context(processor);
		CMipsJitter jitter(Jitter::CreateCodeGen());
		uint32 missingCount = 0;
		uint32 crashedCount = 0;
		uint32 differentCount = 0;
		uint32 reportedCount = 0;
		for(size_t blockIndex = 0; blockIndex < candidates.size(); blockIndex++)
		{
			const auto& blockInfo = *candidates[blockIndex];
			auto libraryFunction = library.FindBlock(blockInfo.GetKey());
			if(!libraryFunction)
			{
				missingCount++;
				continue;
			}

			CMemoryFunction interpreterFunction;
			{
				auto block = context.CreateBlock(blockInfo);
				Framework::CMemStream stream;
				jitter.SetStream(&stream);
				jitter.Begin();
				block->CompileRange(&jitter);
				jitter.End();
				interpreterFunction = CMemoryFunction(stream.GetBuffer(), stream.GetSize());
			}

			for(uint32 run = 0; run < runCount; run++)
			{
				uint32 seed = static_cast<uint32>((blockIndex * runCount) + run);
				auto libraryResult = Execute(context, processor, blockInfo.begin, seed, libraryFunction);
				auto interpreterResult = Execute(context, processor, blockInfo.begin, seed, [&](CMIPS* cpu) { interpreterFunction(cpu); });
				if(libraryResult.crashed && interpreterResult.crashed)
				{
					crashedCount++;
					continue;
				}
				bool isSame = (libraryResult.crashed == interpreterResult.crashed) &&
				              IsSameData(&libraryResult.state, &interpreterResult.state, sizeof(MIPSSTATE)) &&
				              IsSameData(libraryResult.memory.data(), interpreterResult.memory.data(), libraryResult.memory.size()) &&
				              (libraryResult.accessHash == interpreterResult.accessHash);
				if(isSame) continue;
				differentCount++;
				if(reportedCount++ < 8)
				{
					printf("%s block at 0x%08X (0x%08X, %zu instructions) is different:", processorNames[processorIndex],
					       blockInfo.begin, blockInfo.category, blockInfo.code.size());
					if(libraryResult.crashed) printf(" library crashed");
					if(interpreterResult.crashed) printf(" interpreter crashed");
					auto words1 = reinterpret_cast<const uint32*>(&libraryResult.state);
					auto words2 = reinterpret_cast<const uint32*>(&interpreterResult.state);
					uint32 printedCount = 0;
					for(uint32 i = 0; i < sizeof(MIPSSTATE) / 4; i++)
					{
						if(words1[i] == words2[i]) continue;
						if(printedCount++ >= 6) break;
						printf(" +0x%X(%08X, %08X)", i * 4, words1[i], words2[i]);
					}
					for(uint32 i = 0, printedCount = 0; (i < libraryResult.memory.size()) && (printedCount < 6); i += 4)
					{
						auto word1 = *reinterpret_cast<const uint32*>(libraryResult.memory.data() + i);
						auto word2 = *reinterpret_cast<const uint32*>(interpreterResult.memory.data() + i);
						if(word1 == word2) continue;
						printf(" memory+0x%X(%08X, %08X)", i, word1, word2);
						printedCount++;
					}
					if(libraryResult.accessHash != interpreterResult.accessHash) printf(" accesses");
					printf("\n");
				}
				break;
			}
		}
		printf("%s: %zu blocks checked, %d not in library, %d different, %d runs not completed.\n", processorNames[processorIndex],
		       candidates.size(), missingCount, differentCount, crashedCount);
		success = success && (missingCount == 0) && (differentCount == 0);
	}
	return success;
}
