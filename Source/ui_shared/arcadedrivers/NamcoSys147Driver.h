#pragma once

#include <memory>
#include <mutex>
#include "ArcadeDriver.h"

namespace Iop
{
	namespace Namco
	{
		class CSys147;
	}
}

class CNamcoSys147Driver : public CArcadeDriver
{
public:
	void PrepareEnvironment(CPS2VM*, const ARCADE_MACHINE_DEF&) override;
	void Launch(CPS2VM*, const ARCADE_MACHINE_DEF&) override;

	bool HasBarcodeReader() override;
	void SendBarcode(const std::string&) override;
	void InsertCoin() override;

private:
	std::shared_ptr<Iop::Namco::CSys147> GetSys147Module();

	//Set from the emulation thread when the game reloads its executable, read from the UI thread
	std::mutex m_sys147ModuleMutex;
	std::weak_ptr<Iop::Namco::CSys147> m_sys147Module;
};
