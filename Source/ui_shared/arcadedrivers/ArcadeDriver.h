#pragma once

#include <string>

struct ARCADE_MACHINE_DEF;
class CPS2VM;

class CArcadeDriver
{
public:
	virtual ~CArcadeDriver() = default;
	virtual void PrepareEnvironment(CPS2VM*, const ARCADE_MACHINE_DEF&) = 0;
	virtual void Launch(CPS2VM*, const ARCADE_MACHINE_DEF&) = 0;

	//Barcode reader of the machine that's currently running (if it has one)
	virtual bool HasBarcodeReader()
	{
		return false;
	}
	virtual void SendBarcode(const std::string&)
	{
	}

	virtual void InsertCoin()
	{
	}
};
