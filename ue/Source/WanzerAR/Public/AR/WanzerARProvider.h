#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "WanzerARProvider.generated.h"

class UTexture;
class UTexture2D;

UENUM(BlueprintType)
enum class EWanzerARSourceMode : uint8
{
	SyntheticSandbox UMETA(DisplayName = "Synthetic Tabletop Sandbox"),
	VideoFile        UMETA(DisplayName = "Offline Video Replay (.mp4)"),
	Webcam           UMETA(DisplayName = "Live USB Webcam"),
	ARKit            UMETA(DisplayName = "iOS ARKit / LiDAR")
};

/**
 * Pinhole camera intrinsics & pose used for 2D RGB-D <-> 3D world projection.
 * Intrinsics are in pixels for an image of size (Width, Height).
 */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerCameraIntrinsics
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Camera")
	int32 Width = 640;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Camera")
	int32 Height = 480;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Camera")
	float Fx = 525.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Camera")
	float Fy = 525.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Camera")
	float Cx = 320.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Camera")
	float Cy = 240.0f;
};

/**
 * Metric depth frame in meters (row-major, Width * Height floats, <= 0 denotes invalid pixel).
 */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerDepthFrame
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Depth")
	int32 Width = 0;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Depth")
	int32 Height = 0;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Depth")
	TArray<float> DepthMeters;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Depth")
	double TimestampSeconds = 0.0;

	bool IsValid() const
	{
		return Width > 0 && Height > 0 && DepthMeters.Num() == Width * Height;
	}
};

UINTERFACE(MinimalAPI, BlueprintType, meta = (CannotImplementInterfaceInBlueprint))
class UWanzerARProvider : public UInterface
{
	GENERATED_BODY()
};

/**
 * Cross-platform AR sensor abstraction (docs/ARCHITECTURE.md Section 2.1):
 * Desktop (WmfMedia + NNE DA3), macOS (AvfMedia + CoreML), iOS (AppleARKit + LiDAR).
 */
class WANZERAR_API IWanzerARProvider
{
	GENERATED_BODY()

public:
	virtual bool StartVideoFile(const FString& FilePath) = 0;
	virtual bool StartWebcam(const FString& CaptureUrl) = 0;
	virtual void StopSource() = 0;

	virtual EWanzerARSourceMode GetSourceMode() const = 0;
	virtual UTexture* GetCameraTexture() const = 0;
	virtual UTexture2D* GetDepthTexture() const = 0;
	virtual FWanzerCameraIntrinsics GetCameraIntrinsics() const = 0;
	virtual bool GetLatestDepthFrame(FWanzerDepthFrame& OutFrame) const = 0;
};
