#pragma once

#include "BasicBlock.h"

class CEeBasicBlock : public CBasicBlock
{
public:
	using CBasicBlock::CBasicBlock;

	void SetFpRoundingMode(Jitter::CJitter::ROUNDINGMODE);
	void SetIsIdleLoopBlock();

	enum EE_COMPILE_VARIANT : uint32
	{
		COMPILE_VARIANT_ROUNDING_MODE_MASK = 0x07,
		COMPILE_VARIANT_IDLE_LOOP = (1 << 3),
		COMPILE_VARIANT_ACCURATE_ADD_SUB = (1 << 4),
		COMPILE_VARIANT_TLB = (1 << 6),
	};

protected:
	uint32 GetCompileVariant() const override;
	void CompileProlog(CMipsJitter*) override;
	void CompileEpilog(CMipsJitter*, bool) override;

private:
	bool IsCodeIdleLoopBlock() const;

	static constexpr auto DEFAULT_FP_ROUNDING_MODE = Jitter::CJitter::ROUND_TRUNCATE;
	Jitter::CJitter::ROUNDINGMODE m_fpRoundingMode = DEFAULT_FP_ROUNDING_MODE;

	bool m_isIdleLoopBlock = false;
};
