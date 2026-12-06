#include "VRoidImporterSettings.h"

UVRoidImporterSettings::UVRoidImporterSettings()
{
	BaseAssetFolder.Path = TEXT("/Game/VRoid/Base");
}

FString UVRoidImporterSettings::GetBaseFolder() const
{
	FString Path = BaseAssetFolder.Path;
	if (Path.IsEmpty())
	{
		Path = TEXT("/Game/VRoid/Base");
	}
	if (!Path.StartsWith(TEXT("/")))
	{
		Path = TEXT("/Game/") + Path;
	}
	Path.RemoveFromEnd(TEXT("/"));
	return Path;
}

void UVRoidImporterSettings::SaveSettings()
{
	SaveConfig();
	UpdateDefaultConfigFile();
}
