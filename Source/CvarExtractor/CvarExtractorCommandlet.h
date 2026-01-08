#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "CVarExtractorCommandlet.generated.h"

/**
 * Commandlet to extract console variables and their history to a JSON file.
 *
 * Usage: UnrealEditor-Cmd.exe ProjectPath -run=CVarExtractor
 */
UCLASS()
class CVAREXTRACTOR_API UCVarExtractorCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UCVarExtractorCommandlet();

	//~ Begin UCommandlet Interface
	virtual int32 Main(const FString& Params) override;
	//~ End UCommandlet Interface

private:
	/**
	 * Extracts all console variables and their history to a JSON file
	 * @param OutputPath The path to write the JSON file to
	 * @return true if successful, false otherwise
	 */
	bool ExtractCVarsToJSON(const FString& OutputPath);
};
