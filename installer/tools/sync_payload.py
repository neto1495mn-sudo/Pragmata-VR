# Syncs the latest built VR runtime files into installer/payload/ before building.
import hashlib, os, shutil, sys

installer_dir = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
repo_dir = os.path.dirname(installer_dir)
game_dir = os.environ.get('PRAGMATA_DIR', r'C:\Program Files (x86)\Steam\steamapps\common\PRAGMATA')
payload_dir = os.path.join(installer_dir, 'payload')
os.makedirs(payload_dir, exist_ok=True)

sources = {
    'dinput8.dll': [
        os.path.join(repo_dir, 'thirdparty', 'REFramework', 'build', 'bin', 'REFramework', 'dinput8.dll'),
        os.path.join(game_dir, 'dinput8.dll'),
    ],
    'openxr_loader.dll': [
        os.path.join(game_dir, 'openxr_loader.dll'),
        os.path.join(repo_dir, 'thirdparty', 'REFramework', 'build', '_deps', 'openxr-build', 'src', 'loader', 'Release', 'openxr_loader.dll'),
    ],
    'pragmata_vr.dll': [
        os.path.join(repo_dir, 'plugin', 'build', 'pragmata_vr.dll'),
        os.path.join(game_dir, 'reframework', 'plugins', 'pragmata_vr.dll'),
    ],
    'hand_fade_finger.tex.251111100': [
        os.path.join(repo_dir, 'mod', 'natives', 'STM', 'PragmataVR', 'hand_fade_finger.tex.251111100'),
        os.path.join(game_dir, 'natives', 'STM', 'PragmataVR', 'hand_fade_finger.tex.251111100'),
    ],
    're2_fw_config.txt': [
        os.path.join(game_dir, 're2_fw_config.txt'),
    ],
    'pragmata_vr.json': [
        os.path.join(game_dir, 'reframework', 'data', 'pragmata_vr.json'),
    ],
}

for name, candidates in sources.items():
    src = next((p for p in candidates if os.path.isfile(p)), None)
    if not src:
        sys.exit(f'missing source for {name}: checked {candidates}')
    dst = os.path.join(payload_dir, name)
    shutil.copy2(src, dst)
    sha = hashlib.sha256(open(dst, 'rb').read()).hexdigest()[:16]
    size = os.path.getsize(dst)
    print(f'synced {name:34s} {size:10d} bytes  sha256={sha}...  <- {src}')
