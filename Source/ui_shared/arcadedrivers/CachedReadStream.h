#pragma once

#include <list>
#include <memory>
#include <vector>
#include "Stream.h"

//Read only stream that fetches big blocks from its base stream and keeps the most recently used ones.
//Useful when reading from the base stream has a high fixed cost.
class CCachedReadStream : public Framework::CStream
{
public:
	enum
	{
		DEFAULT_BLOCK_SIZE = 0x40000,
		DEFAULT_MAX_BLOCKS = 8,
	};

	CCachedReadStream(std::unique_ptr<Framework::CStream>, uint32 blockSize = DEFAULT_BLOCK_SIZE, uint32 maxBlocks = DEFAULT_MAX_BLOCKS);
	virtual ~CCachedReadStream() = default;

	void Seek(int64, Framework::STREAM_SEEK_DIRECTION) override;
	uint64 Tell() override;
	uint64 Read(void*, uint64) override;
	uint64 Write(const void*, uint64) override;
	bool IsEOF() override;

private:
	struct BLOCK
	{
		uint64 index = 0;
		std::vector<uint8> data;
	};

	const BLOCK& GetBlock(uint64);

	std::unique_ptr<Framework::CStream> m_baseStream;
	uint32 m_blockSize = 0;
	uint32 m_maxBlocks = 0;
	uint64 m_length = 0;
	uint64 m_position = 0;
	std::list<BLOCK> m_blocks;
};
