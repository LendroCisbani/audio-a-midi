#define Artefacts "..\build\AudioAMidi_artefacts\Release"

[Setup]
AppName=Audio a MIDI
AppVersion=0.1.0
AppPublisher=Lendro Cisbani
DefaultDirName={autopf}\Audio a MIDI
DefaultGroupName=Audio a MIDI
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=AudioAMidi-Instalador
Compression=lzma2
SolidCompression=yes

[Files]
Source: "{#Artefacts}\Standalone\Audio a MIDI.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Artefacts}\Standalone\onnxruntime.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Artefacts}\VST3\Audio a MIDI.vst3\*"; DestDir: "{commoncf64}\VST3\Audio a MIDI.vst3"; Flags: ignoreversion recursesubdirs
Source: "..\THIRD_PARTY.md"; DestDir: "{app}"
Source: "..\models\LICENSE-basic-pitch.txt"; DestDir: "{app}"

[Icons]
Name: "{group}\Audio a MIDI"; Filename: "{app}\Audio a MIDI.exe"
