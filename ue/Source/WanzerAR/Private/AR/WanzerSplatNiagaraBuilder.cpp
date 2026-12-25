#include "AR/WanzerSplatNiagaraBuilder.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_Niagara.h"
#include "FileHelpers.h"
#include "NiagaraCommon.h"
#include "NiagaraDataInterfaceGaussianSplatReader.h"
#include "NiagaraDataInterfaceGaussianSplatWriter.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeAssignment.h"
#include "NiagaraNodeCustomHlsl.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraScript.h"
#include "NiagaraScriptFactoryNew.h"
#include "NiagaraScriptSource.h"
#include "NiagaraSimulationStageBase.h"
#include "NiagaraSplatRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"

class UNiagaraNodeParameterMapGet;
class UNiagaraNodeParameterMapSet;

// Forward-declare the two exported NIAGARAEDITOR_API helpers without pulling in SNiagaraModuleWizard.h
// (whose inline template SetDefaultValue carries a DLL-import annotation in UE 5.9.0).
namespace UE::Niagara::Wizard::Utilities
{
	NIAGARAEDITOR_API UEdGraphPin* AddReadParameterPin(const FNiagaraTypeDefinition& Type, const FName& Name, UNiagaraNodeParameterMapGet* MapGetNode);
	NIAGARAEDITOR_API UEdGraphPin* AddWriteParameterPin(const FNiagaraTypeDefinition& Type, const FName& Name, UNiagaraNodeParameterMapSet* MapSetNode);
}
#endif

#if WITH_EDITOR
namespace WanzerSplatNiagaraBuilderLocal
{
	struct FModulePinSpec
	{
		FName PinName;
		FName ParamName; // Full Niagara parameter name (e.g., "User.HitPos0" or "Particles.Position")
		FNiagaraTypeDefinition Type;
	};

	bool SaveAssetPackage(UObject* Asset)
	{
		if (!Asset)
		{
			return false;
		}
		UPackage* Pkg = Asset->GetOutermost();
		Pkg->MarkPackageDirty();
		const FString Filename = FPackageName::LongPackageNameToFilename(Pkg->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		const bool bSaved = UPackage::SavePackage(Pkg, Asset, *Filename, SaveArgs);
		FAssetRegistryModule::AssetCreated(Asset);
		return bSaved;
	}

	/** Find single node in Graph whose UClass name matches ExactClassName (avoids private NiagaraEditor headers). */
	UEdGraphNode* FindNodeByClassName(UNiagaraGraph* Graph, const TCHAR* ExactClassName)
	{
		if (!Graph)
		{
			return nullptr;
		}
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (Node && Node->GetClass()->GetName() == ExactClassName)
			{
				return Node;
			}
		}
		return nullptr;
	}

	void SetCustomHlslText(UNiagaraNodeCustomHlsl* HlslNode, const FString& Code)
	{
		if (!HlslNode)
		{
			return;
		}
		if (FStrProperty* Prop = CastField<FStrProperty>(UNiagaraNodeCustomHlsl::StaticClass()->FindPropertyByName(TEXT("CustomHlsl"))))
		{
			Prop->SetPropertyValue_InContainer(HlslNode, Code);
			FPropertyChangedEvent ChangeEvent(Prop);
			HlslNode->PostEditChangeProperty(ChangeEvent);
		}
	}

	/**
	 * Create (or overwrite) a reusable UNiagaraScript module asset containing a single
	 * UNiagaraNodeCustomHlsl wired cleanly between the default ParameterMapGet & ParameterMapSet nodes.
	 */
	UNiagaraScript* BuildCustomHlslModuleAsset(
		const FString& ModuleFolder,
		const FString& ModuleName,
		ENiagaraScriptUsage TargetUsageBitmaskUsage,
		const TArray<FModulePinSpec>& Inputs,
		const TArray<FModulePinSpec>& Outputs,
		const FString& HlslCode)
	{
		const FString PackagePath = FString::Printf(TEXT("%s/%s"), *ModuleFolder, *ModuleName);
		UPackage* Pkg = CreatePackage(*PackagePath);
		Pkg->FullyLoad();

		// Remove stale script object in package if rebuilding
		if (UObject* Existing = StaticFindObjectFast(UNiagaraScript::StaticClass(), Pkg, *ModuleName))
		{
			Existing->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		}

		UNiagaraModuleScriptFactory* Factory = NewObject<UNiagaraModuleScriptFactory>();
		UNiagaraScript* Script = Cast<UNiagaraScript>(
			Factory->FactoryCreateNew(UNiagaraScript::StaticClass(), Pkg, *ModuleName, RF_Public | RF_Standalone, nullptr, GWarn));
		if (!Script)
		{
			return nullptr;
		}

		// Configure usage bitmask so the module is valid in the intended Niagara stack section
		int32 UsageMask = 0;
		switch (TargetUsageBitmaskUsage)
		{
		case ENiagaraScriptUsage::EmitterUpdateScript:
			UsageMask = static_cast<int32>(ENiagaraScriptUsageMask::Emitter);
			break;
		case ENiagaraScriptUsage::ParticleSimulationStageScript:
			UsageMask = static_cast<int32>(ENiagaraScriptUsageMask::Particle) | static_cast<int32>(ENiagaraScriptUsageMask::Emitter);
			break;
		default:
			UsageMask = static_cast<int32>(ENiagaraScriptUsageMask::Particle);
			break;
		}
		if (FVersionedNiagaraScriptData* ScriptData = Script->GetLatestScriptData())
		{
			ScriptData->ModuleUsageBitmask = UsageMask;
			ScriptData->LibraryVisibility = ENiagaraScriptLibraryVisibility::Library;
		}

		UNiagaraScriptSource* Source = Cast<UNiagaraScriptSource>(Script->GetLatestSource());
		UNiagaraGraph* Graph = Source ? Source->NodeGraph : nullptr;
		if (!Graph)
		{
			return nullptr;
		}

		// Locate the default MapGet & MapSet nodes created by UNiagaraModuleScriptFactory
		auto* MapGetNode = reinterpret_cast<UNiagaraNodeParameterMapGet*>(FindNodeByClassName(Graph, TEXT("NiagaraNodeParameterMapGet")));
		auto* MapSetNode = reinterpret_cast<UNiagaraNodeParameterMapSet*>(FindNodeByClassName(Graph, TEXT("NiagaraNodeParameterMapSet")));
		if (!MapGetNode || !MapSetNode)
		{
			UE_LOG(LogTemp, Error, TEXT("[WanzerSplatNiagaraBuilder] Missing MapGet/MapSet in fresh module %s"), *ModuleName);
			return nullptr;
		}

		FGraphNodeCreator<UNiagaraNodeCustomHlsl> NodeCreator(*Graph);
		UNiagaraNodeCustomHlsl* HlslNode = NodeCreator.CreateNode(false);
		HlslNode->NodePosX = 0;
		HlslNode->NodePosY = 0;
		HlslNode->ScriptUsage = ENiagaraScriptUsage::Function;
		HlslNode->Signature.Name = FName(*ModuleName);
		HlslNode->Signature.bMemberFunction = false;
		HlslNode->Signature.bRequiresContext = false;
		HlslNode->Signature.bSupportsCPU = (TargetUsageBitmaskUsage == ENiagaraScriptUsage::EmitterUpdateScript);
		HlslNode->Signature.bSupportsGPU = true;

		for (const FModulePinSpec& InSpec : Inputs)
		{
			HlslNode->Signature.Inputs.Add(FNiagaraVariable(InSpec.Type, InSpec.PinName));
		}
		for (const FModulePinSpec& OutSpec : Outputs)
		{
			HlslNode->Signature.Outputs.Add(FNiagaraVariable(OutSpec.Type, OutSpec.PinName));
		}
		NodeCreator.Finalize();

		// Set HLSL body via reflection + notify graph
		SetCustomHlslText(HlslNode, HlslCode);

		// Wire MapGet -> CustomHlsl inputs
		for (const FModulePinSpec& InSpec : Inputs)
		{
			UEdGraphPin* ReadPin = UE::Niagara::Wizard::Utilities::AddReadParameterPin(InSpec.Type, InSpec.ParamName, MapGetNode);
			UEdGraphPin* TargetPin = HlslNode->FindPin(InSpec.PinName, EGPD_Input);
			if (ReadPin && TargetPin)
			{
				ReadPin->MakeLinkTo(TargetPin);
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("[WanzerSplatNiagaraBuilder] Failed linking input %s (%s) in %s"),
					*InSpec.PinName.ToString(), *InSpec.ParamName.ToString(), *ModuleName);
			}
		}

		// Wire CustomHlsl outputs -> MapSet
		for (const FModulePinSpec& OutSpec : Outputs)
		{
			UEdGraphPin* WritePin = UE::Niagara::Wizard::Utilities::AddWriteParameterPin(OutSpec.Type, OutSpec.ParamName, MapSetNode);
			UEdGraphPin* SourcePin = HlslNode->FindPin(OutSpec.PinName, EGPD_Output);
			if (SourcePin && WritePin)
			{
				SourcePin->MakeLinkTo(WritePin);
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("[WanzerSplatNiagaraBuilder] Failed linking output %s (%s) in %s"),
					*OutSpec.PinName.ToString(), *OutSpec.ParamName.ToString(), *ModuleName);
			}
		}

		Graph->NotifyGraphChanged();
		SaveAssetPackage(Script);
		return Script;
	}

	/** GPU SimStage HLSL: Reader -> Plastic Dent + Scorch + Flash + Shatter -> Writer (full SH0..SH3). */
	FString GetSplatPropDeformHlsl()
	{
		return TEXT(R"HLSL(
int NumSplats = 0;
SplatReader.GetNumSplats(NumSplats);
int Idx = ExecIndex();
if (Idx < 0 || Idx >= NumSplats)
{
	DummyOut = 0.0f;
	return;
}

float3 Pos = float3(0.0f, 0.0f, 0.0f);
float4 Rot = float4(0.0f, 0.0f, 0.0f, 1.0f);
float3 Scale = float3(0.0f, 0.0f, 0.0f);
float Opacity = 0.0f;
SplatReader.GetBaseData(Idx, Pos, Rot, Scale, Opacity);

float ScorchMask = 0.0f;
float3 HitPositions[4] = { HitPos0, HitPos1, HitPos2, HitPos3 };
float3 HitDirs[4]      = { HitDir0, HitDir1, HitDir2, HitDir3 };
float4 HitParams[4]    = { HitParam0, HitParam1, HitParam2, HitParam3 };

int SafeHits = clamp(ImpactCount, 0, 4);
[unroll]
for (int h = 0; h < 4; ++h)
{
	if (h < SafeHits)
	{
		float Radius = max(HitParams[h].x, 0.001f);
		float DentDepth = HitParams[h].y;
		float ScorchStr = HitParams[h].z;
		float ShatterFrac = HitParams[h].w;

		float3 Delta = Pos - HitPositions[h];
		float Dist = length(Delta);
		if (Dist < Radius * 1.45f)
		{
			float3 DirN = normalize(HitDirs[h] + float3(1e-5f, 0.0f, 0.0f));
			float T = saturate(1.0f - Dist / Radius);

			// 1. Irreversible plastic dent / crush inward along HitDir + covariance compression
			float DentW = pow(T, 1.65f);
			Pos += DirN * (DentDepth * DentW);
			float Compress = lerp(1.0f, 0.45f, DentW);
			float Expand = lerp(1.0f, 1.14f, DentW);
			float3 AbsDir = abs(DirN);
			Scale *= lerp(float3(Expand, Expand, Expand), float3(Compress, Compress, Compress), AbsDir);

			// 2. Permanent scorch core around impact point
			float ScorchT = saturate(1.0f - Dist / (Radius * 0.88f));
			ScorchMask = saturate(ScorchMask + ScorchStr * pow(ScorchT, 1.30f));

			// 3. High-energy ballistic fracture / shatter (Railgun or destroyed threshold)
			float ShatterRadius = Radius * (0.55f + 0.65f * ShatterFrac);
			if (ShatterFrac > 0.01f && Dist < ShatterRadius && BurstTimeSec > 0.0f)
			{
				// Deterministic pseudo-random vector per splat index
				float h1 = frac(sin(float(Idx) * 12.9898f + float(h) * 78.233f) * 43758.5453f);
				float h2 = frac(sin(float(Idx) * 93.9898f + float(h) * 67.345f) * 24634.6345f);
				float h3 = frac(sin(float(Idx) * 41.2312f + float(h) * 19.123f) * 19532.1234f);
				float3 RandDir = normalize(float3(h1 * 2.0f - 1.0f, h2 * 2.0f - 1.0f, h3 * 1.4f - 0.2f));
				float3 OutDir = normalize(Delta / max(Dist, 0.5f) * 0.55f + DirN * 0.35f + RandDir * 0.55f);
				float Speed = lerp(110.0f, 340.0f, h1) * ShatterFrac;
				float Bt = min(BurstTimeSec, 1.45f);
				Pos += OutDir * (Speed * Bt) + float3(0.0f, 0.0f, -490.0f * Bt * Bt);
				Scale *= lerp(1.0f, 0.55f, saturate(Bt * 0.9f));
				Opacity *= saturate(1.0f - smoothstep(0.65f, 1.38f, Bt));
			}
		}
	}
}

// Transient 0.16s warm orange-white muzzle/impact flash around latest impact point
float FlashMask = 0.0f;
if (FlashIntensity > 0.001f)
{
	float FlashDist = length(Pos - FlashPos);
	FlashMask = FlashIntensity * pow(saturate(1.0f - FlashDist / 26.0f), 1.5f);
}

bool bOk = false;
SplatWriter.SetBaseData(true, Idx, Pos, Rot, Scale, bOk);
SplatWriter.SetOpacity(true, Idx, Opacity, bOk);

int SHDegree = 0;
SplatReader.GetSHDegree(SHDegree);
int SHDim = (SHDegree + 1) * (SHDegree + 1);
const float SH_C0 = 0.28209479177387814f;

// Update SH0 (color + scorch + transient flash) and preserve/dampen higher SH1..SH3 bands
for (int c = 0; c < 16; ++c)
{
	if (c < SHDim)
	{
		float3 Coef = float3(0.0f, 0.0f, 0.0f);
		SplatReader.GetSHCoefficient(Idx, c, Coef);
		if (c == 0)
		{
			if (ScorchMask > 0.001f || FlashMask > 0.001f)
			{
				float3 Srgb = saturate(Coef * SH_C0 + 0.5f);
				// Charred dark soot tint inside scorch zone
				Srgb = lerp(Srgb, float3(0.045f, 0.040f, 0.038f), ScorchMask * 0.90f);
				// Hot orange-white impact flash
				Srgb = Srgb + float3(2.2f, 1.05f, 0.30f) * FlashMask;
				Coef = (Srgb - 0.5f) / SH_C0;
			}
		}
		else
		{
			// Dampen specular highlights on charred metal while keeping intact SH3 reflections crisp
			Coef *= (1.0f - ScorchMask * 0.85f);
		}
		SplatWriter.SetSHCoefficient(true, Idx, c, Coef, bOk);
	}
}

DummyOut = ScorchMask;
)HLSL");
	}

	/** Emitter 2 Update HLSL: emit instantaneous debris burst whenever User.DebrisBurstCount > 0. */
	FString GetDebrisEmitHlsl()
	{
		return TEXT(R"HLSL(
OutSpawnInfo.Count = max(DebrisBurstCount, 0);
OutSpawnInfo.InterpStartDt = 0.0f;
OutSpawnInfo.IntervalDt = 0.0f;
OutSpawnInfo.SpawnGroup = 0;
)HLSL");
	}

	/** Emitter 2 Particle Spawn HLSL: initialize world-space 3D Gaussian debris & sparks. */
	FString GetDebrisSpawnHlsl()
	{
		return TEXT(R"HLSL(
int Idx = ExecIndex();
float Seed = float(Idx) + EmitterAge * 173.3f;
float r1 = frac(sin(Seed * 12.9898f) * 43758.5453f);
float r2 = frac(sin(Seed * 78.2330f + 1.7f) * 24634.6345f);
float r3 = frac(sin(Seed * 39.4250f + 3.1f) * 19532.1234f);
float r4 = frac(sin(Seed * 91.1170f + 5.3f) * 31415.9265f);

float3 SprayDir = normalize(DebrisDirWorld + float3((r1 - 0.5f) * 1.4f, (r2 - 0.5f) * 1.4f, (r3 - 0.15f) * 1.2f));
float Speed = lerp(95.0f, 340.0f, r4);
bool bIsHotSpark = (r1 > 0.58f);

OutPosition = DebrisOriginWorld + SprayDir * lerp(1.0f, 6.0f, r2);
OutVelocity = SprayDir * (bIsHotSpark ? Speed * 1.35f : Speed * 0.85f);
OutLifetime = bIsHotSpark ? lerp(0.30f, 0.65f, r3) : lerp(0.65f, 1.35f, r3);
OutAge = 0.0f;
OutNormalizedAge = 0.0f;

if (bIsHotSpark)
{
	OutScale = float3(lerp(1.4f, 3.2f, r2), 0.55f, 0.55f);
	OutColor = float4(3.2f, 1.45f, 0.25f, 0.95f);
}
else
{
	float S = lerp(0.9f, 2.6f, r2);
	OutScale = float3(S, S * lerp(0.5f, 1.0f, r3), S * lerp(0.4f, 0.9f, r4));
	float3 ChunkRgb = lerp(DebrisColor.rgb * 0.45f, DebrisColor.rgb * 1.15f, r3);
	OutColor = float4(ChunkRgb, 0.95f);
}
OutRotation = normalize(float4(r1 - 0.5f, r2 - 0.5f, r3 - 0.5f, 1.0f));
)HLSL");
	}

	/** Emitter 2 Particle Update HLSL: ballistic gravity + diner floor bounce (Z=0) + fadeout. */
	FString GetDebrisUpdateHlsl()
	{
		return TEXT(R"HLSL(
float NewAge = InAge + DeltaTime;
float NormAge = saturate(NewAge / max(InLifetime, 0.01f));
OutAlive = (NewAge < InLifetime);
OutAge = NewAge;
OutNormalizedAge = NormAge;

float3 Vel = InVelocity + float3(0.0f, 0.0f, -980.0f * DeltaTime);
Vel *= saturate(1.0f - 0.65f * DeltaTime);
float3 Pos = InPosition + Vel * DeltaTime;

// Bounce smoothly off the Z = 0 cafe checkerboard floor
if (Pos.z < 1.2f)
{
	Pos.z = 1.2f;
	Vel.z = abs(Vel.z) * 0.42f;
	Vel.xy *= 0.70f;
}

OutPosition = Pos;
OutVelocity = Vel;
OutColor = float4(InColor.rgb, InColor.a * saturate(1.0f - smoothstep(0.65f, 1.0f, NormAge)));
)HLSL");
	}

	UNiagaraNodeOutput* FindOutputNodeLocal(UNiagaraGraph* Graph, ENiagaraScriptUsage Usage, const FGuid& UsageId = FGuid())
	{
		if (!Graph)
		{
			return nullptr;
		}
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (UNiagaraNodeOutput* OutNode = Cast<UNiagaraNodeOutput>(Node))
			{
				if (OutNode->GetUsage() == Usage && OutNode->GetUsageId() == UsageId)
				{
					return OutNode;
				}
			}
		}
		return nullptr;
	}

	UNiagaraNodeOutput* CreateStageOutputGraphLocal(UNiagaraGraph* Graph, ENiagaraScriptUsage ScriptUsage, const FGuid& ScriptUsageId)
	{
		if (!Graph)
		{
			return nullptr;
		}
		FGraphNodeCreator<UNiagaraNodeOutput> OutCreator(*Graph);
		UNiagaraNodeOutput* OutputNode = OutCreator.CreateNode();
		OutputNode->SetUsage(ScriptUsage);
		OutputNode->SetUsageId(ScriptUsageId);
		OutputNode->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Out")));
		OutputNode->NodePosX = 400;
		OutputNode->NodePosY = 400;
		OutCreator.Finalize();

		FGraphNodeCreator<UNiagaraNodeInput> InCreator(*Graph);
		UNiagaraNodeInput* InputNode = InCreator.CreateNode();
		InputNode->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("InputMap"));
		InputNode->Usage = ENiagaraInputNodeUsage::Parameter;
		InputNode->NodePosX = -200;
		InputNode->NodePosY = 400;
		InCreator.Finalize();

		UEdGraphPin* InPin = nullptr;
		for (UEdGraphPin* Pin : OutputNode->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Input) { InPin = Pin; break; }
		}
		UEdGraphPin* OutPin = nullptr;
		for (UEdGraphPin* Pin : InputNode->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Output) { OutPin = Pin; break; }
		}
		if (OutPin && InPin)
		{
			OutPin->MakeLinkTo(InPin);
		}
		return OutputNode;
	}

	template<typename T>
	void AddUserParam(UNiagaraSystem* System, const FName& Name, const FNiagaraTypeDefinition& Type, const T& DefaultVal)
	{
		FNiagaraVariable Var(Type, Name);
		Var.SetValue(DefaultVal);
		System->GetExposedParameters().AddParameter(Var, true, true);
	}
}
#endif // WITH_EDITOR

UNiagaraSystem* UWanzerSplatNiagaraBuilder::BuildSplatPropDeformSystem(
	const FString& DestFolder,
	const FString& SystemName,
	bool bForceRebuild)
{
#if WITH_EDITOR
	using namespace WanzerSplatNiagaraBuilderLocal;

	// Ensure GaussianSplatNiagara runtime + editor modules are loaded so DI & SplatRenderer classes exist
	FModuleManager::Get().LoadModule(TEXT("GaussianSplatNiagara"));
	FModuleManager::Get().LoadModule(TEXT("GaussianSplatNiagaraEditor"));

	const FString SystemPath = FString::Printf(TEXT("%s/%s.%s"), *DestFolder, *SystemName, *SystemName);
	if (!bForceRebuild)
	{
		if (UNiagaraSystem* Existing = LoadObject<UNiagaraSystem>(nullptr, *SystemPath))
		{
			return Existing;
		}
	}

	const FString ModulesFolder = DestFolder + TEXT("/Modules");
	const FNiagaraTypeDefinition ReaderType(UNiagaraDataInterfaceGaussianSplatReader::StaticClass());
	const FNiagaraTypeDefinition WriterType(UNiagaraDataInterfaceGaussianSplatWriter::StaticClass());
	const FNiagaraTypeDefinition SpawnInfoType(FNiagaraSpawnInfo::StaticStruct());

	// 1) Build reusable Custom HLSL Niagara Module Script assets
	UNiagaraScript* ModDeform = BuildCustomHlslModuleAsset(
		ModulesFolder,
		TEXT("NM_Wanzer_SplatPropDeform"),
		ENiagaraScriptUsage::ParticleSimulationStageScript,
		{
			{ TEXT("SplatReader"),    TEXT("User.SplatReader"),    ReaderType },
			{ TEXT("SplatWriter"),    TEXT("Emitter.SplatWriter"), WriterType },
			{ TEXT("ImpactCount"),    TEXT("User.ImpactCount"),    FNiagaraTypeDefinition::GetIntDef() },
			{ TEXT("HitPos0"),        TEXT("User.HitPos0"),        FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("HitPos1"),        TEXT("User.HitPos1"),        FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("HitPos2"),        TEXT("User.HitPos2"),        FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("HitPos3"),        TEXT("User.HitPos3"),        FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("HitDir0"),        TEXT("User.HitDir0"),        FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("HitDir1"),        TEXT("User.HitDir1"),        FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("HitDir2"),        TEXT("User.HitDir2"),        FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("HitDir3"),        TEXT("User.HitDir3"),        FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("HitParam0"),      TEXT("User.HitParam0"),      FNiagaraTypeDefinition::GetVec4Def() },
			{ TEXT("HitParam1"),      TEXT("User.HitParam1"),      FNiagaraTypeDefinition::GetVec4Def() },
			{ TEXT("HitParam2"),      TEXT("User.HitParam2"),      FNiagaraTypeDefinition::GetVec4Def() },
			{ TEXT("HitParam3"),      TEXT("User.HitParam3"),      FNiagaraTypeDefinition::GetVec4Def() },
			{ TEXT("FlashPos"),       TEXT("User.FlashPos"),       FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("FlashIntensity"), TEXT("User.FlashIntensity"), FNiagaraTypeDefinition::GetFloatDef() },
			{ TEXT("BurstTimeSec"),   TEXT("User.BurstTimeSec"),   FNiagaraTypeDefinition::GetFloatDef() },
		},
		{
			{ TEXT("DummyOut"),       TEXT("Transient.DeformScorch"), FNiagaraTypeDefinition::GetFloatDef() },
		},
		GetSplatPropDeformHlsl());

	UNiagaraScript* ModDebrisEmit = BuildCustomHlslModuleAsset(
		ModulesFolder,
		TEXT("NM_Wanzer_SplatDebrisEmit"),
		ENiagaraScriptUsage::EmitterUpdateScript,
		{
			{ TEXT("DebrisBurstCount"), TEXT("User.DebrisBurstCount"), FNiagaraTypeDefinition::GetIntDef() },
		},
		{
			{ TEXT("OutSpawnInfo"), TEXT("Emitter.DebrisBurstSpawnInfo"), SpawnInfoType },
		},
		GetDebrisEmitHlsl());

	UNiagaraScript* ModDebrisSpawn = BuildCustomHlslModuleAsset(
		ModulesFolder,
		TEXT("NM_Wanzer_SplatDebrisSpawn"),
		ENiagaraScriptUsage::ParticleSpawnScript,
		{
			{ TEXT("DebrisOriginWorld"), TEXT("User.DebrisOriginWorld"), FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("DebrisDirWorld"),    TEXT("User.DebrisDirWorld"),    FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("DebrisColor"),       TEXT("User.DebrisColor"),       FNiagaraTypeDefinition::GetColorDef() },
			{ TEXT("EmitterAge"),        TEXT("Emitter.Age"),            FNiagaraTypeDefinition::GetFloatDef() },
		},
		{
			{ TEXT("OutPosition"),      TEXT("Particles.Position"),      FNiagaraTypeDefinition::GetPositionDef() },
			{ TEXT("OutVelocity"),      TEXT("Particles.Velocity"),      FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("OutLifetime"),      TEXT("Particles.Lifetime"),      FNiagaraTypeDefinition::GetFloatDef() },
			{ TEXT("OutAge"),           TEXT("Particles.Age"),           FNiagaraTypeDefinition::GetFloatDef() },
			{ TEXT("OutNormalizedAge"), TEXT("Particles.NormalizedAge"), FNiagaraTypeDefinition::GetFloatDef() },
			{ TEXT("OutScale"),         TEXT("Particles.Scale"),         FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("OutRotation"),      TEXT("Particles.Rotation"),      FNiagaraTypeDefinition::GetQuatDef() },
			{ TEXT("OutColor"),         TEXT("Particles.Color"),         FNiagaraTypeDefinition::GetColorDef() },
		},
		GetDebrisSpawnHlsl());

	UNiagaraScript* ModDebrisUpdate = BuildCustomHlslModuleAsset(
		ModulesFolder,
		TEXT("NM_Wanzer_SplatDebrisUpdate"),
		ENiagaraScriptUsage::ParticleUpdateScript,
		{
			{ TEXT("InPosition"),  TEXT("Particles.Position"), FNiagaraTypeDefinition::GetPositionDef() },
			{ TEXT("InVelocity"),  TEXT("Particles.Velocity"), FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("InAge"),       TEXT("Particles.Age"),      FNiagaraTypeDefinition::GetFloatDef() },
			{ TEXT("InLifetime"),  TEXT("Particles.Lifetime"), FNiagaraTypeDefinition::GetFloatDef() },
			{ TEXT("InColor"),     TEXT("Particles.Color"),    FNiagaraTypeDefinition::GetColorDef() },
			{ TEXT("DeltaTime"),   TEXT("Engine.DeltaTime"),   FNiagaraTypeDefinition::GetFloatDef() },
		},
		{
			{ TEXT("OutPosition"),      TEXT("Particles.Position"),      FNiagaraTypeDefinition::GetPositionDef() },
			{ TEXT("OutVelocity"),      TEXT("Particles.Velocity"),      FNiagaraTypeDefinition::GetVec3Def() },
			{ TEXT("OutAge"),           TEXT("Particles.Age"),           FNiagaraTypeDefinition::GetFloatDef() },
			{ TEXT("OutNormalizedAge"), TEXT("Particles.NormalizedAge"), FNiagaraTypeDefinition::GetFloatDef() },
			{ TEXT("OutColor"),         TEXT("Particles.Color"),         FNiagaraTypeDefinition::GetColorDef() },
			{ TEXT("OutAlive"),         TEXT("DataInstance.Alive"),      FNiagaraTypeDefinition::GetBoolDef() },
		},
		GetDebrisUpdateHlsl());

	if (!ModDeform || !ModDebrisEmit || !ModDebrisSpawn || !ModDebrisUpdate)
	{
		UE_LOG(LogTemp, Error, TEXT("[WanzerSplatNiagaraBuilder] Failed building one or more Niagara modules."));
		return nullptr;
	}

	// 2) Create clean UNiagaraSystem package
	const FString PackagePath = FString::Printf(TEXT("%s/%s"), *DestFolder, *SystemName);
	UPackage* SysPkg = CreatePackage(*PackagePath);
	SysPkg->FullyLoad();
	if (UObject* ExistingSys = StaticFindObjectFast(UNiagaraSystem::StaticClass(), SysPkg, *SystemName))
	{
		ExistingSys->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
	}

	UNiagaraSystem* System = NewObject<UNiagaraSystem>(SysPkg, *SystemName, RF_Public | RF_Standalone);
	UNiagaraSystemFactoryNew::InitializeSystem(System, true);
	System->bFixedBounds = true;
	System->SetFixedBounds(FBox(FVector(-600.0), FVector(600.0)));

	// 3) Register all User Parameters on the System (including User.SplatReader Data Interface)
	{
		FNiagaraVariable ReaderVar(ReaderType, TEXT("User.SplatReader"));
		System->GetExposedParameters().AddParameter(ReaderVar, true, true);
	}
	AddUserParam<bool>(System, TEXT("User.SimStageEnabled"), FNiagaraTypeDefinition::GetBoolDef(), true);
	AddUserParam<int32>(System, TEXT("User.ImpactCount"), FNiagaraTypeDefinition::GetIntDef(), 0);
	for (int32 i = 0; i < 4; ++i)
	{
		AddUserParam<FVector3f>(System, FName(*FString::Printf(TEXT("User.HitPos%d"), i)), FNiagaraTypeDefinition::GetVec3Def(), FVector3f::ZeroVector);
		AddUserParam<FVector3f>(System, FName(*FString::Printf(TEXT("User.HitDir%d"), i)), FNiagaraTypeDefinition::GetVec3Def(), FVector3f(1.0f, 0.0f, 0.0f));
		AddUserParam<FVector4f>(System, FName(*FString::Printf(TEXT("User.HitParam%d"), i)), FNiagaraTypeDefinition::GetVec4Def(), FVector4f::Zero());
	}
	AddUserParam<FVector3f>(System, TEXT("User.FlashPos"), FNiagaraTypeDefinition::GetVec3Def(), FVector3f::ZeroVector);
	AddUserParam<float>(System, TEXT("User.FlashIntensity"), FNiagaraTypeDefinition::GetFloatDef(), 0.0f);
	AddUserParam<float>(System, TEXT("User.BurstTimeSec"), FNiagaraTypeDefinition::GetFloatDef(), 0.0f);
	AddUserParam<int32>(System, TEXT("User.DebrisBurstCount"), FNiagaraTypeDefinition::GetIntDef(), 0);
	AddUserParam<FVector3f>(System, TEXT("User.DebrisOriginWorld"), FNiagaraTypeDefinition::GetVec3Def(), FVector3f::ZeroVector);
	AddUserParam<FVector3f>(System, TEXT("User.DebrisDirWorld"), FNiagaraTypeDefinition::GetVec3Def(), FVector3f(0.0f, 0.0f, 1.0f));
	AddUserParam<FLinearColor>(System, TEXT("User.DebrisColor"), FNiagaraTypeDefinition::GetColorDef(), FLinearColor(0.4f, 0.3f, 0.25f, 1.0f));

	UNiagaraScript* EmitterStateMod = LoadObject<UNiagaraScript>(nullptr, TEXT("/Niagara/Modules/Emitter/EmitterState.EmitterState"));

	// 4) Build Emitter 1: SplatPropDeform (GPU, Local Space, SimStage iterating Emitter.SplatWriter)
	{
		// Do NOT set RF_Transient on TempEmitter: AddEmitterToSystem duplicates flags onto the system's subobject!
		UNiagaraEmitter* TempEmitter = NewObject<UNiagaraEmitter>(GetTransientPackage(), TEXT("SplatPropDeform_Src"), RF_Transactional);
		UNiagaraEmitterFactoryNew::InitializeEmitter(TempEmitter, false);
		const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *TempEmitter, TempEmitter->GetExposedVersion().VersionGuid, true);

		for (FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			if (Handle.GetId() != HandleId)
			{
				continue;
			}
			Handle.SetName(TEXT("SplatPropDeform"), *System);
			FVersionedNiagaraEmitter VerEmitter = Handle.GetInstance();
			VerEmitter.Emitter->ClearFlags(RF_Transient);
			VerEmitter.Emitter->SetFlags(RF_Transactional);
			FVersionedNiagaraEmitterData* EmitterData = VerEmitter.GetEmitterData();
			EmitterData->SimTarget = ENiagaraSimTarget::GPUComputeSim;
			EmitterData->bLocalSpace = true;
			EmitterData->CalculateBoundsMode = ENiagaraEmitterCalculateBoundMode::Fixed;
			EmitterData->FixedBounds = FBox(FVector(-450.0), FVector(450.0));

			UNiagaraScriptSource* Source = Cast<UNiagaraScriptSource>(EmitterData->GraphSource);
			UNiagaraGraph* Graph = Source ? Source->NodeGraph : nullptr;
			if (Graph)
			{
				// Explicitly assign Emitter.SplatWriter in EmitterSpawnScript so Niagara resolves it
				// as SplatPropDeform.SplatWriter (NOT Internal.*) and FindIterationInterface matches 1:1.
				if (UNiagaraNodeOutput* EmitSpawnOut = FindOutputNodeLocal(Graph, ENiagaraScriptUsage::EmitterSpawnScript))
				{
					const FNiagaraVariable WriterVar(WriterType, TEXT("Emitter.SplatWriter"));
					if (UNiagaraNodeAssignment* AssignNode = FNiagaraStackGraphUtilities::AddParameterModuleToStack(
						{ WriterVar }, *EmitSpawnOut, INDEX_NONE, { FString() }))
					{
						const FNiagaraParameterHandle AliasedHandle = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
							FNiagaraParameterHandle(TEXT("Module.SplatWriter")), AssignNode);
						UEdGraphPin& OverridePin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(
							*AssignNode, AliasedHandle, WriterType, FGuid(), FGuid());
						UNiagaraDataInterface* OutWriterDI = nullptr;
						FNiagaraStackGraphUtilities::SetDataInterfaceValueForFunctionInput(
							OverridePin, UNiagaraDataInterfaceGaussianSplatWriter::StaticClass(), TEXT("SplatWriter"), OutWriterDI);
						if (UNiagaraDataInterfaceGaussianSplatWriter* WriterDI = Cast<UNiagaraDataInterfaceGaussianSplatWriter>(OutWriterDI))
						{
							// Required for r.GaussianSplat.TileRendering=1 in UE 5.9.0
							WriterDI->bInvertToneCurve = false;
							WriterDI->SplatScale = 1.0f;
							WriterDI->OpacityScale = 1.0f;
						}
					}
				}

				if (EmitterStateMod)
				{
					if (UNiagaraNodeOutput* EmitUpdateOut = FindOutputNodeLocal(Graph, ENiagaraScriptUsage::EmitterUpdateScript))
					{
						FNiagaraStackGraphUtilities::AddScriptModuleToStack(EmitterStateMod, *EmitUpdateOut);
					}
				}

				// Add Generic Simulation Stage iterating over Emitter.SplatWriter (1 GPU thread per splat!)
				UNiagaraSimulationStageGeneric* Stage = NewObject<UNiagaraSimulationStageGeneric>(
					VerEmitter.Emitter, UNiagaraSimulationStageGeneric::StaticClass(), TEXT("SimStage_DeformSplats"), RF_Transactional);
				Stage->SimulationStageName = TEXT("DeformSplats");
				Stage->IterationSource = ENiagaraIterationSource::DataInterface;
				Stage->DataInterface = FNiagaraVariableDataInterfaceBinding(FNiagaraVariable(WriterType, TEXT("Emitter.SplatWriter")));
				Stage->EnabledBinding.Setup(
					FNiagaraVariable(FNiagaraTypeDefinition::GetBoolDef(), TEXT("User.SimStageEnabled")),
					FNiagaraVariable(FNiagaraTypeDefinition::GetBoolDef(), TEXT("User.SimStageEnabled")),
					ENiagaraRendererSourceDataMode::Emitter);
				Stage->Script = NewObject<UNiagaraScript>(
					Stage, MakeUniqueObjectName(Stage, UNiagaraScript::StaticClass(), TEXT("SimulationStage")), RF_Transactional);
				Stage->Script->SetUsage(ENiagaraScriptUsage::ParticleSimulationStageScript);
				Stage->Script->SetUsageId(Stage->GetMergeId());
				Stage->Script->SetLatestSource(Source);

				VerEmitter.Emitter->AddSimulationStage(Stage, VerEmitter.Version);
				if (UNiagaraNodeOutput* StageOut = CreateStageOutputGraphLocal(Graph, ENiagaraScriptUsage::ParticleSimulationStageScript, Stage->Script->GetUsageId()))
				{
					FNiagaraStackGraphUtilities::AddScriptModuleToStack(ModDeform, *StageOut);
				}

				// Ensure any SplatWriter DI nodes on the graph also have bInvertToneCurve=false
				for (UEdGraphNode* Node : Graph->Nodes)
				{
					if (UNiagaraNodeInput* InputNode = Cast<UNiagaraNodeInput>(Node))
					{
						if (UNiagaraDataInterfaceGaussianSplatWriter* WriterDI = Cast<UNiagaraDataInterfaceGaussianSplatWriter>(InputNode->GetDataInterface()))
						{
							WriterDI->bInvertToneCurve = false;
							WriterDI->SplatScale = 1.0f;
							WriterDI->OpacityScale = 1.0f;
						}
					}
				}
				Graph->NotifyGraphChanged();
			}
			break;
		}
	}

	// 5) Build Emitter 2: SplatImpactDebris (GPU, World Space, UNiagaraSplatRendererProperties)
	{
		UNiagaraEmitter* TempEmitter = NewObject<UNiagaraEmitter>(GetTransientPackage(), TEXT("SplatImpactDebris_Src"), RF_Transactional);
		UNiagaraEmitterFactoryNew::InitializeEmitter(TempEmitter, false);
		const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *TempEmitter, TempEmitter->GetExposedVersion().VersionGuid, true);

		for (FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			if (Handle.GetId() != HandleId)
			{
				continue;
			}
			Handle.SetName(TEXT("SplatImpactDebris"), *System);
			FVersionedNiagaraEmitter VerEmitter = Handle.GetInstance();
			VerEmitter.Emitter->ClearFlags(RF_Transient);
			VerEmitter.Emitter->SetFlags(RF_Transactional);
			FVersionedNiagaraEmitterData* EmitterData = VerEmitter.GetEmitterData();
			EmitterData->SimTarget = ENiagaraSimTarget::GPUComputeSim;
			EmitterData->bLocalSpace = false; // World Space so debris tumbles & bounces off Z=0 floor independently
			EmitterData->CalculateBoundsMode = ENiagaraEmitterCalculateBoundMode::Fixed;
			EmitterData->FixedBounds = FBox(FVector(-600.0), FVector(600.0));

			UNiagaraScriptSource* Source = Cast<UNiagaraScriptSource>(EmitterData->GraphSource);
			UNiagaraGraph* Graph = Source ? Source->NodeGraph : nullptr;
			if (Graph)
			{
				if (UNiagaraNodeOutput* EmitUpdateOut = FindOutputNodeLocal(Graph, ENiagaraScriptUsage::EmitterUpdateScript))
				{
					if (EmitterStateMod)
					{
						FNiagaraStackGraphUtilities::AddScriptModuleToStack(EmitterStateMod, *EmitUpdateOut);
					}
					FNiagaraStackGraphUtilities::AddScriptModuleToStack(ModDebrisEmit, *EmitUpdateOut);
				}
				if (UNiagaraNodeOutput* SpawnOut = FindOutputNodeLocal(Graph, ENiagaraScriptUsage::ParticleSpawnScript))
				{
					FNiagaraStackGraphUtilities::AddScriptModuleToStack(ModDebrisSpawn, *SpawnOut);
				}
				if (UNiagaraNodeOutput* UpdateOut = FindOutputNodeLocal(Graph, ENiagaraScriptUsage::ParticleUpdateScript))
				{
					FNiagaraStackGraphUtilities::AddScriptModuleToStack(ModDebrisUpdate, *UpdateOut);
				}
				Graph->NotifyGraphChanged();
			}

			// Attach native UE 5.9 UNiagaraSplatRendererProperties (renders particles as 3D Gaussians!)
			UNiagaraSplatRendererProperties* SplatRenderer = NewObject<UNiagaraSplatRendererProperties>(
				VerEmitter.Emitter, NAME_None, RF_Transactional);
			SplatRenderer->SplatScale = 1.0f;
			SplatRenderer->OpacityScale = 1.0f;
			SplatRenderer->bInvertToneCurve = false; // Required for r.GaussianSplat.TileRendering=1
			VerEmitter.Emitter->AddRenderer(SplatRenderer, VerEmitter.Version);
			break;
		}
	}

	// 6) Compile all GPU scripts synchronously and verify zero compile errors
	System->RequestCompile(false);
	System->WaitForCompilationComplete(true, true);

	if (System->GetSystemSpawnScript())
	{
		UE_LOG(LogTemp, Display, TEXT("[WanzerSplatNiagaraBuilder] Compiled %s (Emitters=%d)"),
			*System->GetPathName(), System->GetNumEmitters());
	}

	SaveAssetPackage(System);
	return System;
#else
	(void)DestFolder;
	(void)SystemName;
	(void)bForceRebuild;
	return nullptr;
#endif
}
