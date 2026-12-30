#include "CachedReadStream.h"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <stdexcept>

CCachedReadStream::CCachedReadStream(std::unique_ptr<Framework::CStream> baseStream, uint32 blockSize, uint32 maxBlocks)
    : m_baseStream(std::move(baseStream))
    , m_blockSize(blockSize)
    , m_maxBlocks(maxBlocks)
{
	assert((m_blockSize != 0) && (m_maxBlocks != 0));
	m_baseStream->Seek(0, Framework::STREAM_SEEK_END);
	m_length = m_baseStream->Tell();
}

void CCachedReadStream::Seek(int64 position, Framework::STREAM_SEEK_DIRECTION whence)
{
	switch(whence)
	{
	case Framework::STREAM_SEEK_SET:
		m_position = position;
		break;
	case Framework::STREAM_SEEK_CUR:
		m_position += position;
		break;
	case Framework::STREAM_SEEK_END:
		m_position = m_length + position;
		break;
	}
}

uint64 CCachedReadStream::Tell()
{
	return m_position;
}

uint64 CCachedReadStream::Read(void* buffer, uint64 size)
{
	auto output = reinterpret_cast<uint8*>(buffer);
	uint64 totalRead = 0;
	while((totalRead != size) && (m_position < m_length))
	{
		const auto& block = GetBlock(m_position / m_blockSize);
		uint64 blockOffset = m_position % m_blockSize;
		uint64 toCopy = std::min<uint64>(size - totalRead, block.data.size() - blockOffset);
		memcpy(output + totalRead, block.data.data() + blockOffset, toCopy);
		totalRead += toCopy;
		m_position += toCopy;
	}
	return totalRead;
}

uint64 CCachedReadStream::Write(const void*, uint64)
{
	throw std::runtime_error("Not supported.");
}

bool CCachedReadStream::IsEOF()
{
	return m_position >= m_length;
}

const CCachedReadStream::BLOCK& CCachedReadStream::GetBlock(uint64 index)
{
	auto blockIterator = std::find_if(m_blocks.begin(), m_blocks.end(), [&](const auto& block) { return block.index == index; });
	if(blockIterator != m_blocks.end())
	{
		m_blocks.splice(m_blocks.begin(), m_blocks, blockIterator);
		return m_blocks.front();
	}

	BLOCK block;
	block.index = index;
	uint64 blockPosition = index * m_blockSize;
	block.data.resize(std::min<uint64>(m_blockSize, m_length - blockPosition));
	m_baseStream->Seek(blockPosition, Framework::STREAM_SEEK_SET);
	uint64 readAmount = m_baseStream->Read(block.data.data(), block.data.size());
	if(readAmount != block.data.size())
	{
		throw std::runtime_error("Failed to read from base stream.");
	}

	m_blocks.push_front(std::move(block));
	if(m_blocks.size() > m_maxBlocks)
	{
		m_blocks.pop_back();
	}
	return m_blocks.front();
}
