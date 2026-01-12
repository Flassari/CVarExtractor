# CVar Extractor
Collects a list of all Unreal Engine cvars for your project, their help text, default value, current value, and history of overrides, and saves it to a JSON file.

# Installation
Copy this plugin to either your PRROJECT_DIR/Plugins or ENGINE_DIR/Plugins folder.

# Usage
Run:

    .\Engine\Binaries\Win64\UnrealEditor-Cmd.exe "ProjectPath" -run=CvarExtractor -AllowCommandletRendering -AllowCommandletAudio

Results will be saved into `Saved/CvarExtract.json`, unless overridden with `-OutputPath=YourNewPath`.
