#include "WanzerARModule.h"

DEFINE_LOG_CATEGORY(LogWanzerAR);

void FWanzerARModule::StartupModule()
{
	UE_LOG(LogWanzerAR, Log, TEXT("WanzerAR module initialized (Primary target: Zenith HW2 / wap002)."));
}

void FWanzerARModule::ShutdownModule()
{
}

IMPLEMENT_PRIMARY_GAME_MODULE(FWanzerARModule, WanzerAR, "WanzerAR");
