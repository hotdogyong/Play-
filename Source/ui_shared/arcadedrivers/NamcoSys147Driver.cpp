#include "NamcoSys147Driver.h"
#include "string_format.h"
#include "AppConfig.h"
#include "PS2VM.h"
#include "PS2VM_Preferences.h"
#include "../ArcadeDefinition.h"

#include "iop/namco_sys147/Iop_NamcoNANDDevice.h"
#include "iop/namco_sys147/Iop_NamcoSys147.h"

#ifdef __EMSCRIPTEN__
#include "Js_DiscImageDeviceStream.h"
#include "CachedReadStream.h"
#endif

static std::unique_ptr<Framework::CStream> CreateNandImageStream(const fs::path& nandPath)
{
#ifdef __EMSCRIPTEN__
	//The image is a file picked by the user in the browser. Every read is a round trip to
	//the browser's main thread, so, avoid doing that for every single sector.
	return std::make_unique<CCachedReadStream>(std::make_unique<CJsDiscImageDeviceStream>());
#else
	return std::make_unique<Framework::CStdStream>(nandPath.string().c_str(), "rb");
#endif
}

void CNamcoSys147Driver::PrepareEnvironment(CPS2VM* virtualMachine, const ARCADE_MACHINE_DEF& def)
{
	auto baseId = def.parent.empty() ? def.id : def.parent;
	fs::path arcadeRomPath = CAppConfig::GetInstance().GetPreferencePath(PREF_PS2_ARCADEROMS_DIRECTORY);

	fs::path nandPath = arcadeRomPath / baseId / def.nandFileName;
#ifndef __EMSCRIPTEN__
	if(!fs::exists(nandPath))
	{
		throw std::runtime_error(string_format("Failed to find '%s' in game's directory.", def.nandFileName.c_str()));
	}
#endif

	auto iopBios = dynamic_cast<CIopBios*>(virtualMachine->m_iop->m_bios.get());
	for(const auto& mount : def.nandMounts)
	{
		iopBios->GetIoman()->RegisterDevice(mount.first.c_str(), std::make_shared<Iop::Namco::CNamcoNANDDevice>(CreateNandImageStream(nandPath), mount.second));
	}

	{
		auto sys147Module = std::make_shared<Iop::Namco::CSys147>(*iopBios->GetSifman(), def.id);
		switch(def.ioMode)
		{
		case ARCADE_MACHINE_DEF::IO_MODE::SYS147_AI:
			sys147Module->SetIoMode(Iop::Namco::CSys147::IO_MODE::AI);
			break;
		default:
			assert(false);
			break;
		}
		iopBios->RegisterModule(sys147Module);
		iopBios->RegisterHleModuleReplacement("S147LINK", sys147Module);
		virtualMachine->m_pad->InsertListener(sys147Module.get());
		for(const auto& button : def.buttons)
		{
			sys147Module->SetButton(button.first, button.second.first, button.second.second);
		}
		{
			std::unique_lock moduleMutexLock(m_sys147ModuleMutex);
			m_sys147Module = sys147Module;
		}
	}
}

void CNamcoSys147Driver::Launch(CPS2VM* virtualMachine, const ARCADE_MACHINE_DEF& def)
{
	virtualMachine->m_ee->m_os->BootFromVirtualPath(def.boot.c_str(), {});
}

std::shared_ptr<Iop::Namco::CSys147> CNamcoSys147Driver::GetSys147Module()
{
	std::unique_lock moduleMutexLock(m_sys147ModuleMutex);
	return m_sys147Module.lock();
}

bool CNamcoSys147Driver::HasBarcodeReader()
{
	return GetSys147Module() != nullptr;
}

void CNamcoSys147Driver::SendBarcode(const std::string& barcode)
{
	if(auto sys147Module = GetSys147Module())
	{
		sys147Module->SetBarcode(barcode);
	}
}

void CNamcoSys147Driver::InsertCoin()
{
	if(auto sys147Module = GetSys147Module())
	{
		sys147Module->InsertCoin();
	}
}
