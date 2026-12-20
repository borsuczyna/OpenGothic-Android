# Local patches of the submodules

`lib/ZenKit` is the upstream GothicKit/ZenKit, OpenGothic needs three changes that are not in it yet:

- `DaedalusVm::invoke_function` - a call of a function with the arguments already on the stack (`AI_Function`, `debug.call`);
- `DaedalusVm::pop_int` accepts an instance and returns the index of its symbol, as the original engine does (the destructor
  `Bar_Delete(var int)` of LeGo is called with an instance);
- `INpc::compat_focus_vob` / `compat_interact_mob` - the members of oCNpc that C_NPC does not have.

CMake applies the patch by itself (`cmake/zenkitpatch.cmake`, before ZenKit is added): a clean clone, the Android build and the CI need nothing more. A tree that has it already is left alone. By hand (the patch fails when it was applied already):

```bash
git -C lib/ZenKit apply --ignore-whitespace ../../patches/zenkit-opengothic.patch
```

Make the patch again after a change in the submodule: `git -C lib/ZenKit diff > patches/zenkit-opengothic.patch`.

## Tempest

`lib/Tempest` is the upstream Try/Tempest. `patches/tempest-opengothic.patch` is about the creation of the Vulkan pipelines, a crash on Mali (Pixel 9, `hardened_malloc: detected write after free` in `vkCreateComputePipelines`):

- `VCompPipeline` destroyed the pipeline layout when the driver refused the pipeline, but the layout belongs to `VPsoLayoutCache` and the other pipelines use it: it was freed and handed out again;
- no pipeline derivatives (`ALLOW_DERIVATIVES`, `DERIVATIVE_BIT`): the bindless variants (update-after-bind) were derived from a base pipeline, Arm advises against it and it brings nothing;
- `VDevice::pipelineSync`: one pipeline is compiled at a time (the compilation of the shaders runs on a thread of its own while the others create objects).

A second change is about null descriptors (a crash of the intro on Mali-G720, `vkUpdateDescriptorSets` in `VDescriptorArray::populate`): `DrawBuckets::updateBindlessArrays` rounds the arrays up to 1024 and the rest is `nullptr`, and Tempest wrote `VK_NULL_HANDLE` for them. That is allowed with the feature `nullDescriptor` of VK_EXT_robustness2 only, but `hasRobustness2` was set by the presence of the extension. Now `props.nullDescriptor` is the feature itself, and without it the empty slots (of textures and of buffers) get a real 1x1 image (`VDevice::dummyTexture`) or the dummy buffer.

CMake applies it (`cmake/tempestpatch.cmake`, before Tempest is added), as for ZenKit. By hand: `git -C lib/Tempest apply --ignore-whitespace ../../patches/tempest-opengothic.patch`; make it again with `git -C lib/Tempest diff > patches/tempest-opengothic.patch`.

`patches/tempest-gpu-driver.patch` comes after it, a patch of its own so that a tree with the first one only gets it too: on Android Vulkan goes through volk (`lib/volk`, the tag of the Vulkan SDK of the headers), so `VulkanApi` picks the `libvulkan.so` at run time. When the application names a custom driver in the environment (`TEMPEST_VK_DRIVER_DIR`, `TEMPEST_VK_DRIVER_NAME`, `TEMPEST_VK_HOOK_DIR`, set by `GpuDriver.java`), libadrenotools (`lib/libadrenotools`, arm64) loads it, Turnip on Adreno; otherwise, or when it fails, the driver of the phone. The driver that answers is written to `TEMPEST_VK_DRIVER_STATUS`. The pointers of volk are hidden, so the `libvulkan.so` that hwui loads into the process never takes their place. The same patch goes to the Tempest of New Balance (`nb/lib/Tempest`, the same commit), from `CMakeLists.txt` before the `nb-engine` project; without it New Balance keeps the phone's driver. Make it again with the four files of the change: `Engine/CMakeLists.txt`, `Engine/gapi/vulkanapi.cpp`, `Engine/gapi/vulkan/vulkan_sdk.h` and the new `Engine/gapi/vulkan/vvolk.cpp`.

## New Balance installer

`nb-installer.py` is a self-contained patch with the unpacker of the New Balance installer (`docs/NB_INSTALLER.md`): it carries
its files inside and applies them to another checkout of an OpenGothic Android launcher without git. It is not applied by CMake.

```bash
python3 patches/nb-installer.py path/to/project            # or without the path, in the project folder
python3 patches/nb-installer.py path/to/project --dry-run  # only tells what it would change
```

After a change of those files, `python3 tools/make_nb_installer_patch.py` refreshes the files inside it.
