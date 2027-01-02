#import "AppDelegate.h"
#import "EmulatorViewController.h"
#include "../gs/GSH_OpenGL/GSH_OpenGL.h"
#include "DebuggerSimulator.h"
#include "AotLibrary.h"

@interface AppDelegate ()

@end

@implementation AppDelegate

- (BOOL)application:(UIApplication*)application didFinishLaunchingWithOptions:(NSDictionary*)launchOption
{
	[EmulatorViewController registerPreferences];
	CGSH_OpenGL::RegisterPreferences();
#ifdef AOT_LIBRARY_ENABLED
	{
		//Blocks that were translated ahead of time. Needs to be signed with the app, it can't be loaded from anywhere else.
		auto& library = Aot::CLibrary::GetInstance();
		NSString* libraryPath = [[[NSBundle mainBundle] bundlePath] stringByAppendingPathComponent:@"Frameworks/PlayBlocks.dylib"];
		if(!library.Load([libraryPath fileSystemRepresentation]))
		{
			NSLog(@"Could not load block library: %s", library.GetStatus().c_str());
		}
		//This can be retrieved through the Files app
		NSString* documentsPath = [NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES) firstObject];
		library.SetMissingBlocksPath([[documentsPath stringByAppendingPathComponent:@"MissingBlocks.bin"] fileSystemRepresentation]);
	}
#endif
	return YES;
}

- (void)applicationWillResignActive:(UIApplication*)application
{
}

- (void)applicationDidEnterBackground:(UIApplication*)application
{
}

- (void)applicationWillEnterForeground:(UIApplication*)application
{
}

- (void)applicationDidBecomeActive:(UIApplication*)application
{
}

- (void)applicationWillTerminate:(UIApplication*)application
{
#ifndef CODEGEN_USE_INTERPRETER
	StopSimulateDebugger();
#endif
}

@end
