#include "Modules/ModuleManager.h"

class FVRoidImporterEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// Make sure the mesh utilities used by the importer are available.
		FModuleManager::Get().LoadModule(TEXT("MeshUtilities"));
	}
};

IMPLEMENT_MODULE(FVRoidImporterEditorModule, VRoidImporterEditor)
