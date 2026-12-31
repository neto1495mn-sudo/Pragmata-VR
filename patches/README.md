# REFramework Patch for Pragmata VR

Base repository: https://github.com/praydog/REFramework  
Base commit: `186a343` (`Merge pull request #1930 from dzxrly/fix/rsz-ignore-non-reading-loops`)

## Apply
```bash
git clone https://github.com/praydog/REFramework thirdparty/REFramework
cd thirdparty/REFramework
git checkout 186a343
git apply ../../patches/reframework.patch
```

## Summary of changes
- OpenXR finger touch / analog trigger / grip actions (`Bindings.cpp`, `OpenXR.hpp`, `VR.hpp`, `VR.cpp`)
- World-anchored VR overlay for the in-headset mod menu (`OpenXR.cpp`, `OpenXR.hpp`)
- Flat-view comparison toggle (`VR.cpp`, `VR.hpp`) and D3D12/device-reset hooks for Pragmata (`D3D12Component.cpp`, `D3D12Component.hpp`)