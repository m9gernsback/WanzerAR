#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "WanzerSplatNiagaraBuilder.generated.h"

class UNiagaraSystem;

/**
 * Editor-only programmatic builder for G1's 3DGS interactive Niagara assets:
 *   - /Game/VFX/Modules/NM_Wanzer_SplatPropDeform
 *   - /Game/VFX/Modules/NM_Wanzer_SplatDebrisEmit
 *   - /Game/VFX/Modules/NM_Wanzer_SplatDebrisSpawn
 *   - /Game/VFX/Modules/NM_Wanzer_SplatDebrisUpdate
 *   - /Game/VFX/NS_Wanzer_SplatPropDeform
 *
 * Keeps the entire Reader -> SimStage -> Writer + NiagaraSplatRenderer GPU pipeline
 * reproducible from code/Python (tools/import_3dgs_cafe_ue.py) with zero manual UI clicks.
 */
UCLASS()
class WANZERAR_API UWanzerSplatNiagaraBuilder : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Build (or rebuild), compile, and save /Game/VFX/NS_Wanzer_SplatPropDeform. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|3DGS|Editor")
	static UNiagaraSystem* BuildSplatPropDeformSystem(
		const FString& DestFolder = TEXT("/Game/VFX"),
		const FString& SystemName = TEXT("NS_Wanzer_SplatPropDeform"),
		bool bForceRebuild = true);
};
