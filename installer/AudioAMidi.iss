#define Artefacts "..\build\AudioAMidi_artefacts\Release"

[Setup]
AppId=Audio a MIDI
AppName=ATM
AppVersion={#AppVer}
AppPublisher=Lendro Cisbani
DefaultDirName={autopf}\ATM
DefaultGroupName=ATM
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=ATM-Instalador
Compression=lzma2
SolidCompression=yes

[InstallDelete]
; the first version was called "Audio a MIDI"
Type: filesandordirs; Name: "{commoncf64}\VST3\Audio a MIDI.vst3"
Type: files; Name: "{app}\Audio a MIDI.exe"
Type: filesandordirs; Name: "{commonprograms}\Audio a MIDI"

[Files]
Source: "{#Artefacts}\Standalone\ATM.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Artefacts}\Standalone\onnxruntime.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Artefacts}\VST3\ATM.vst3\*"; DestDir: "{commoncf64}\VST3\ATM.vst3"; Flags: ignoreversion recursesubdirs
Source: "..\THIRD_PARTY.md"; DestDir: "{app}"
Source: "..\models\LICENSE-basic-pitch.txt"; DestDir: "{app}"

[Icons]
Name: "{group}\ATM"; Filename: "{app}\ATM.exe"
