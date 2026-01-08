#include "CVarExtractorCommandlet.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ConfigCacheIni.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Dom/JsonObject.h"

UCVarExtractorCommandlet::UCVarExtractorCommandlet()
{
	IsServer = false;
	IsClient = true;
	IsEditor = true;
	LogToConsole = true;
}

int32 UCVarExtractorCommandlet::Main(const FString& Params)
{
	UE_LOG(LogTemp, Display, TEXT("CVarExtractor Commandlet Starting..."));

	// Determine output path
	FString OutputPath = FPaths::ProjectSavedDir() / TEXT("CVarExtract.json");

	// Parse output path from parameters if provided
	FString CustomPath;
	if (FParse::Value(*Params, TEXT("OutputPath="), CustomPath))
	{
		OutputPath = CustomPath;
	}

	UE_LOG(LogTemp, Display, TEXT("Output path: %s"), *OutputPath);

	// Extract CVars to JSON
	if (ExtractCVarsToJSON(OutputPath))
	{
		UE_LOG(LogTemp, Display, TEXT("CVarExtractor Commandlet Completed Successfully"));
		UE_LOG(LogTemp, Display, TEXT("JSON file written to: %s"), *OutputPath);
		return 0;
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("CVarExtractor Commandlet Failed"));
		return 1;
	}
}

// Helper function to normalize value strings (remove trailing zeros from float representations)
FString NormalizeValueString(const FString& Value)
{
	// Try to parse as a number
	if (Value.IsNumeric())
	{
		float FloatValue = FCString::Atof(*Value);
		int32 IntValue = FCString::Atoi(*Value);

		// If it's effectively an integer, format as integer
		if (FMath::IsNearlyEqual(FloatValue, (float)IntValue, KINDA_SMALL_NUMBER))
		{
			return FString::FromInt(IntValue);
		}

		// Otherwise format as float but remove trailing zeros
		FString FormattedFloat = FString::SanitizeFloat(FloatValue);
		return FormattedFloat;
	}

	// Not a number, return as-is
	return Value;
}

// Helper function to find ALL INI layer files that contain a CVar override
// SectionRestrictList: If provided, only search sections matching these names (case-insensitive)
// SectionExcludeList: If provided, exclude sections matching these names (case-insensitive)
// If both are empty, searches all sections
TArray<FString> FindAllIniLayersForCVar(const FString& CVarName, const TArray<FString>& SectionRestrictList = TArray<FString>(), const TArray<FString>& SectionExcludeList = TArray<FString>())
{
	TArray<FString> FoundLayers;

	if (!GConfig)
	{
		return FoundLayers;
	}

	// Use ENUMERATE_KNOWN_INI_FILES macro to get all known config branches
	// This matches the same list used by FKnownConfigFiles in ConfigCacheIni.h
#define KNOWN_INI_NAME(IniName) TEXT(#IniName),
	static const FName KnownConfigNames[] = {
		ENUMERATE_KNOWN_INI_FILES(KNOWN_INI_NAME)
	};
#undef KNOWN_INI_NAME

	// Search through each known branch
	for (const FName& BranchName : KnownConfigNames)
	{
		FConfigBranch* Branch = GConfig->FindBranch(BranchName, FString());
		if (!Branch)
		{
			continue;
		}

		// Iterate through static layers (these are the individual config files like BaseEngine.ini, DefaultEngine.ini, etc.)
		for (const auto& LayerPair : Branch->StaticLayers)
		{
			const FString& LayerFileName = LayerPair.Key;
			const FConfigCommandStream& Layer = LayerPair.Value;

			// Check sections based on the filter
			for (const auto& SectionPair : Layer)
			{
				const FString& SectionName = SectionPair.Key;
				const FConfigCommandStreamSection& Section = SectionPair.Value;

				// Apply section filtering
				bool bIncludeSection = true;

				// If restrict list is provided, section must be in it
				if (SectionRestrictList.Num() > 0)
				{
					bIncludeSection = false;
					for (const FString& AllowedSection : SectionRestrictList)
					{
						if (SectionName.Equals(AllowedSection, ESearchCase::IgnoreCase))
						{
							bIncludeSection = true;
							break;
						}
					}
				}

				// If exclude list is provided, section must NOT be in it
				if (bIncludeSection && SectionExcludeList.Num() > 0)
				{
					for (const FString& ExcludedSection : SectionExcludeList)
					{
						if (SectionName.Equals(ExcludedSection, ESearchCase::IgnoreCase))
						{
							bIncludeSection = false;
							break;
						}
					}
				}

				if (!bIncludeSection)
				{
					continue;
				}

				// Check if this section contains the CVar
				if (Section.Contains(*CVarName))
				{
					FoundLayers.Add(LayerFileName);
					break; // Found in this layer, move to next layer
				}
			}
		}
	}

	return FoundLayers;
}

bool UCVarExtractorCommandlet::ExtractCVarsToJSON(const FString& OutputPath)
{
	TArray<FString> CVarNames;

	// Collect all console variable names
	auto VisitConsoleObject = [&CVarNames](const TCHAR* Name, IConsoleObject* Object)
	{
		if (!Object->TestFlags(ECVF_Unregistered) && Object->AsVariable())
		{
			CVarNames.Add(Name);
		}
	};

	IConsoleManager::Get().ForEachConsoleObjectThatStartsWith(
		FConsoleObjectVisitor::CreateLambda(VisitConsoleObject)
	);

	// Sort names for consistent output
	CVarNames.Sort();

	UE_LOG(LogTemp, Display, TEXT("Found %d console variables"), CVarNames.Num());

	TArray<TSharedPtr<FJsonValue>> CVarArray;
	for (const FString& Name : CVarNames)
	{
		IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name);
		if (!CVar)
		{
			continue;
		}

		TSharedPtr<FJsonObject> CVarObject = MakeShared<FJsonObject>();
		CVarObject->SetStringField(TEXT("name"), Name);
		CVarObject->SetStringField(TEXT("currentValue"), NormalizeValueString(CVar->GetString()));
		CVarObject->SetStringField(TEXT("defaultValue"), NormalizeValueString(CVar->GetDefaultValue()));
		CVarObject->SetStringField(TEXT("help"), CVar->GetHelp());

		// Get history by logging to a string output device
		FString HistoryText;
		{
			class FStringOutputDevice : public FOutputDevice
			{
			public:
				FString& OutputString;

				FStringOutputDevice(FString& InString) : OutputString(InString) {}

				virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
				{
					OutputString += V;
					OutputString += TEXT("\n");
				}
			};

			FStringOutputDevice HistoryOutput(HistoryText);
			CVar->LogHistory(HistoryOutput);
		}
		TArray<TSharedPtr<FJsonValue>> HistoryArray;
		if (!HistoryText.IsEmpty())
		{
			TArray<FString> HistoryLines;
			HistoryText.ParseIntoArrayLines(HistoryLines);

			for (const FString& Line : HistoryLines)
			{
				if (Line.TrimStartAndEnd().Equals(TEXT("HISTORY")) || Line.TrimStartAndEnd().IsEmpty())
				{
					continue;
				}

				// Parse history entry: "SetBy: Value [Tag]"
				TSharedPtr<FJsonObject> HistoryEntry = MakeShared<FJsonObject>();

				FString TrimmedLine = Line.TrimStartAndEnd();
				int32 ColonIndex;
				if (TrimmedLine.FindChar(TEXT(':'), ColonIndex))
				{
					FString SetBy = TrimmedLine.Left(ColonIndex).TrimStartAndEnd();
					FString ValueAndTag = TrimmedLine.Mid(ColonIndex + 1).TrimStartAndEnd();

					// Check for tag in brackets
					FString Value = ValueAndTag;
					FString Tag;
					int32 BracketIndex;
					if (ValueAndTag.FindChar(TEXT('['), BracketIndex))
					{
						Value = ValueAndTag.Left(BracketIndex).TrimEnd();
						int32 CloseBracketIndex;
						if (ValueAndTag.FindChar(TEXT(']'), CloseBracketIndex))
						{
							Tag = ValueAndTag.Mid(BracketIndex + 1, CloseBracketIndex - BracketIndex - 1);
						}
					}

					HistoryEntry->SetStringField(TEXT("setBy"), SetBy);
					HistoryEntry->SetStringField(TEXT("value"), NormalizeValueString(Value));
					if (!Tag.IsEmpty())
					{
						HistoryEntry->SetStringField(TEXT("tag"), Tag);
					}

					// If this was set by any INI-based priority, find ALL INI layer files that contain this CVar
					// From ENUMERATE_SET_BY macro in IConsoleManager.h - excluding Constructor, Commandline, Code, Console (non-INI sources)

					TArray<FString> RestrictSections;
					TArray<FString> ExcludeSections;
					bool bShouldSearchIniFiles = false;

					// SystemSettingsIni: only look in [ConsoleVariables] section
					if (SetBy.Contains(TEXT("SystemSettingsIni")))
					{
						RestrictSections = { TEXT("ConsoleVariables") };
						bShouldSearchIniFiles = true;
					}
					// Other INI-based categories: look in all sections EXCEPT [ConsoleVariables]
					else if (SetBy.Contains(TEXT("Scalability")) ||
						SetBy.Contains(TEXT("ProjectSetting")) ||
						SetBy.Contains(TEXT("PluginLowPriority")) ||
						SetBy.Contains(TEXT("DeviceProfile")) ||
						SetBy.Contains(TEXT("PluginHighPriority")) ||
						SetBy.Contains(TEXT("GameOverride")) ||
						SetBy.Contains(TEXT("Hotfix")) ||
						SetBy.Contains(TEXT("Preview")))
					{
						// TODO: These are not all probably configured in "known configs", some of them might need to be handled differently
						ExcludeSections = { TEXT("ConsoleVariables") };
						bShouldSearchIniFiles = true;
					}

					// Search for INI files if applicable
					if (bShouldSearchIniFiles)
					{
						TArray<FString> IniLayerFiles = FindAllIniLayersForCVar(Name, RestrictSections, ExcludeSections);
						if (IniLayerFiles.Num() > 0)
						{
							TArray<TSharedPtr<FJsonValue>> IniFilesArray;
							for (const FString& IniFile : IniLayerFiles)
							{
								IniFilesArray.Add(MakeShared<FJsonValueString>(IniFile));
							}
							HistoryEntry->SetArrayField(TEXT("iniFiles"), IniFilesArray);
						}
					}

					HistoryArray.Add(MakeShared<FJsonValueObject>(HistoryEntry));
				}
			}
		}

		CVarObject->SetArrayField(TEXT("history"), HistoryArray);

		// Add to main array
		CVarArray.Add(MakeShared<FJsonValueObject>(CVarObject));
	}

	// Create root JSON object
	TSharedPtr<FJsonObject> RootObject = MakeShared<FJsonObject>();
	RootObject->SetArrayField(TEXT("cvars"), CVarArray);
	RootObject->SetNumberField(TEXT("count"), CVarNames.Num());

	// Serialize to string
	FString OutputString;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutputString);
	if (!FJsonSerializer::Serialize(RootObject.ToSharedRef(), Writer))
	{
		UE_LOG(LogTemp, Error, TEXT("Failed to serialize JSON"));
		return false;
	}

	// Write to file
	if (FFileHelper::SaveStringToFile(OutputString, *OutputPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogTemp, Display, TEXT("Successfully wrote JSON file"));
		return true;
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("Failed to write JSON file to: %s"), *OutputPath);
		return false;
	}
}
