#!/bin/bash
# Packs mod/pragmata_vr.lua and mod/pv_bridge.lua into plugin/build/pragmata_vr.dll. "install" also puts it in the game.
cd "$(dirname "$0")/.." || exit 1
B=plugin/build; L=thirdparty/REFramework/dependencies/lua/src; mkdir -p $B/lua
python - <<'P' || exit 1
import time
out = ['#pragma once', '#include <cstddef>', 'struct Script { const char* name; const unsigned char* data; size_t size; };',
       'static const char* BUILD = "%s";' % time.strftime('%Y-%m-%d %H:%M')]
import os; names = [n for n in ['pragmata_vr.lua', 'pv_bridge.lua'] if os.path.isfile('mod/' + n)]
for i, n in enumerate(names):
    d = open('mod/' + n, 'rb').read()
    out.append('static const unsigned char S%d[] = {%s};' % (i, ','.join(map(str, d))))
out.append('static const Script SCRIPTS[] = {%s};' % ','.join('{"%s", S%d, sizeof(S%d)}' % (n, i, i) for i, n in enumerate(names)))
open('plugin/build/scripts.h', 'w').write('\n'.join(out) + '\n')
P
V=$(cygpath -w "/c/Program Files/Microsoft Visual Studio/2022/Community/VC/Auxiliary/Build/vcvars64.bat")
SRC=$(ls $L/*.c | grep -v '/lua\.c\|/luac\.c' | sed 's#/#\\#g' | tr '\n' ' ')
cat > $B/build.bat <<B
@echo off
set "PATH=C:\\Windows\\System32;C:\\Windows;C:\\Windows\\System32\\Wbem"
call "$V" >nul
if not exist plugin\\build\\lua\\lua.lib (
  cl /nologo /c /O2 /MT /Foplugin\\build\\lua\\ $SRC >nul || exit /b 1
  lib /nologo /out:plugin\\build\\lua\\lua.lib plugin\\build\\lua\\*.obj >nul || exit /b 1
)
cl /nologo /LD /O2 /MT /EHsc /std:c++20 /utf-8 /Iplugin\\build /Ithirdparty\\REFramework\\include /I$(echo $L | sed 's#/#\\#g') /Foplugin\\build\\ plugin\\pragmata_vr.cpp plugin\\pv_native.cpp plugin\\build\\lua\\lua.lib /Fe:plugin\\build\\pragmata_vr.dll || exit /b 1
cl /nologo /LD /O2 /MT /EHsc /std:c++20 /utf-8 /Ithirdparty\\REFramework\\include /I$(echo $L | sed 's#/#\\#g') /Foplugin\\build\\ plugin\\pv_native_dev.cpp plugin\\pv_native.cpp plugin\\build\\lua\\lua.lib /Fe:plugin\\build\\pv_native_dev.dll || exit /b 1
B
cmd //c "plugin\\build\\build.bat" || { echo "ERRO na compilacao"; exit 1; }
ls -la --time-style=long-iso $B/pragmata_vr.dll
if [ "$1" = install ]; then
  GAME_DIR=""
  P="$GAME_DIR/reframework/plugins"
  # The game keeps the loaded DLL open: rename it, the new one is used from the next start.
  [ -f "$P/pragmata_vr.dll" ] && { rm -f "$P/pragmata_vr.old"; mv "$P/pragmata_vr.dll" "$P/pragmata_vr.old"; }
  cp "$B/pragmata_vr.dll" "$P/" && cmp "$B/pragmata_vr.dll" "$P/pragmata_vr.dll" && echo "instalada"
  # The see-through hand of the hack: a texture made by tools/hand_fade.py, read by REFramework's loose texture loader.
  mkdir -p "$GAME_DIR/natives/STM/PragmataVR" && cp mod/natives/STM/PragmataVR/* "$GAME_DIR/natives/STM/PragmataVR/" || echo "ERRO: textura da mao nao copiada"
fi
