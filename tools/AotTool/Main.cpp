#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include "AotLibrary.h"
#include "Compiler.h"
#include "DefaultAppConfig.h"
#include "Scanner.h"
#include "Verifier.h"

static void PrintUsage()
{
	printf("AotTool usage:\n");
	printf("\tAotTool scan [Executable] [BlocksFile] [ArcadeDefinition...]\n");
	printf("\tAotTool scan-iop [BlocksFile] [Image...]\n");
	printf("\tAotTool compile [arm64|x86_64] [OutputDirectory] [BlocksFile...]\n");
	printf("\tAotTool verify [Library] [MaxBlockCount] [BlocksFile...]\n");
}

static Aot::BlockInfoMap ReadAllBlocks(int argc, const char** argv, int firstIndex)
{
	Aot::BlockInfoMap result;
	for(int i = firstIndex; i < argc; i++)
	{
		auto blocks = Aot::ReadBlocks(fs::path(argv[i]));
		printf("%s: %zu blocks.\n", argv[i], blocks.size());
		result.merge(blocks);
	}
	return result;
}

int main(int argc, const char** argv)
{
	if(argc < 4)
	{
		PrintUsage();
		return 1;
	}

	try
	{
		if(!strcmp(argv[1], "scan"))
		{
			ScanExecutable(argv[2], std::vector<fs::path>(argv + 4, argv + argc), argv[3]);
		}
		else if(!strcmp(argv[1], "scan-iop"))
		{
			ScanIopImages(std::vector<fs::path>(argv + 3, argv + argc), argv[2]);
		}
		else if(!strcmp(argv[1], "compile") && (argc >= 5))
		{
			CompileBlocks(ReadAllBlocks(argc, argv, 4), argv[2], argv[3]);
		}
		else if(!strcmp(argv[1], "verify") && (argc >= 5))
		{
			auto& library = Aot::CLibrary::GetInstance();
			if(!library.Load(argv[2]))
			{
				throw std::runtime_error("Failed to load library: " + library.GetStatus());
			}
			printf("Library: %s.\n", library.GetStatus().c_str());
			if(!VerifyBlocks(ReadAllBlocks(argc, argv, 4), atoi(argv[3]))) return 2;
		}
		else
		{
			PrintUsage();
			return 1;
		}
	}
	catch(const std::exception& exception)
	{
		printf("Error: %s\n", exception.what());
		return 1;
	}
	return 0;
}
