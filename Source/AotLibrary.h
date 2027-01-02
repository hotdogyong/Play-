#pragma once

#include <atomic>
#include <cstdio>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
#include "filesystem_def.h"
#include "Types.h"

class CMIPS;

//Blocks that were translated to native code ahead of time, loaded from a shared library.
//Meant to be used on systems where code can't be generated at runtime. Blocks that are
//not available are written to a file that can be given to the tool that generates the library.

namespace Aot
{
	typedef void (*BlockFunction)(void*);

	struct BLOCK_KEY
	{
		uint32 category = 0; //Block category in upper bits, variant in lower bits
		uint32 size = 0;
		uint64 hash[2] = {};

		bool operator==(const BLOCK_KEY& rhs) const
		{
			return (category == rhs.category) && (size == rhs.size) && (hash[0] == rhs.hash[0]) && (hash[1] == rhs.hash[1]);
		}

		bool operator<(const BLOCK_KEY& rhs) const
		{
			return std::tie(category, size, hash[0], hash[1]) < std::tie(rhs.category, rhs.size, rhs.hash[0], rhs.hash[1]);
		}
	};
	static_assert(sizeof(BLOCK_KEY) == 0x18);

	//Everything needed to translate a block
	struct BLOCK_INFO
	{
		uint32 category = 0;
		uint32 begin = 0;
		std::vector<uint32> code;
		//Instructions outside of the block that have an effect on the generated code (address, opcode)
		std::vector<std::pair<uint32, uint32>> references;

		BLOCK_KEY GetKey() const;
	};
	typedef std::map<BLOCK_KEY, BLOCK_INFO> BlockInfoMap;

	struct LIBRARY_BLOCK
	{
		BLOCK_KEY key;
		uint32 codeOffset = 0;
		uint32 reserved = 0;
	};
	static_assert(sizeof(LIBRARY_BLOCK) == 0x20);

	enum
	{
		LIBRARY_MAGIC = 0x544F4150, //PAOT
		BLOCKS_MAGIC = 0x4B424150,  //PABK

		//Needs to be changed if generated code for a block changes
		LIBRARY_VERSION = 1,
	};

	//Exported by the library as 'play_aot_library'
	struct LIBRARY_HEADER
	{
		uint32 magic;
		uint32 version;
		uint64 fingerprint;
		uint32 blockCount;
		uint32 symbolCount;
		const LIBRARY_BLOCK* blocks;
		const uint8* code;
		void** symbols; //Filled by the loader
	};
	static_assert((sizeof(void*) != 8) || (sizeof(LIBRARY_HEADER) == 0x30));

	struct SYMBOL
	{
		const char* name;
		void* address;
	};

	//Functions that can be called by generated code
	const std::vector<SYMBOL>& GetSymbols();

	//Identifies the layout of structures and the functions used by generated code
	uint64 GetFingerprint();

	BlockInfoMap ReadBlocks(const fs::path&);
	void WriteBlock(FILE*, const BLOCK_INFO&);
	void WriteBlocksHeader(FILE*);

	class CLibrary
	{
	public:
		static CLibrary& GetInstance();

		//Returns false and sets status if library can't be used
		bool Load(const fs::path&);
		bool IsLoaded() const;
		const std::string& GetStatus() const;

		//Blocks that are not in the library will be added to that file
		void SetMissingBlocksPath(const fs::path&);

		BlockFunction FindBlock(const BLOCK_KEY&);
		void ReportMissingBlock(const BLOCK_KEY&, const BLOCK_INFO&);

		//Only report blocks without making them executable, used by the tool that looks for blocks
		void SetScanOnly(bool);
		bool IsScanOnly() const;

		uint32 GetBlockCount() const;
		uint32 GetFoundBlockCount() const;
		uint32 GetMissingBlockCount() const;

	private:
		CLibrary() = default;

		const LIBRARY_HEADER* m_header = nullptr;
		std::string m_status = "not loaded";
		bool m_scanOnly = false;

		std::mutex m_missingBlocksMutex;
		std::set<BLOCK_KEY> m_missingBlocks;
		FILE* m_missingBlocksFile = nullptr;

		std::atomic<uint32> m_foundBlockCount = 0;
		std::atomic<uint32> m_missingBlockCount = 0;
	};
}
