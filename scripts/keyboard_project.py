"""Add a native keyboard target and its shared sources to the workspace generator."""
import re


def sources(folder, uid, entries, refs, paths, first_id, file_types):
    build_files = []
    for index, path in enumerate(paths):
        ref, build = uid(first_id + index * 2), uid(first_id + index * 2 + 1)
        relative = path.relative_to(folder).as_posix()
        assert re.fullmatch(r"[A-Za-z0-9_./-]+", relative), "Unsafe keyboard resource path"
        file_type = file_types[path.suffix]
        refs.append(ref)
        build_files.append(build)
        entries.extend([
            f'{ref} = {{isa = PBXFileReference; lastKnownFileType = {file_type}; path = "{relative}"; sourceTree = "<group>"; }};',
            f'{build} = {{isa = PBXBuildFile; fileRef = {ref}; }};'
        ])
    return build_files


def keyboard(folder, config, uid, entries, refs, host_builds):
    app = config["name"]
    product = app + "Keyboard"
    target_id = uid(20)
    product_id = uid(21)
    embed_id = uid(26)
    dependency_id = uid(28)
    assert (folder / "Keyboard/Info.plist").is_file()
    assert (folder / f"{app}.entitlements").is_file()
    swift_type = {".swift": "sourcecode.swift"}
    shared = sorted((folder / "Core").rglob("*.swift")) + sorted((folder / "Shared").rglob("*.swift"))
    shared_builds = sources(folder, uid, entries, refs, shared, 20000, swift_type)
    host_builds.extend(shared_builds)
    extension_shared = []
    for i, build in enumerate(shared_builds):
        extension_build = uid(26000 + i)
        entries.append(f'{extension_build} = {{isa = PBXBuildFile; fileRef = {uid(20000 + i * 2)}; }};')
        extension_shared.append(extension_build)
    extension_sources = sorted((folder / "Keyboard").rglob("*.swift"))
    assert extension_sources, "No keyboard sources"
    keyboard_builds = sources(folder, uid, entries, refs, extension_sources, 22000, swift_type)
    resource_types = {".graylex": "file", ".txt": "text"}
    resources = sorted(p for p in (folder / "Keyboard/Resources").glob("*") if p.suffix in resource_types)
    keyboard_resources = sources(folder, uid, entries, refs, resources, 24000, resource_types)
    assert any(p.suffix == ".graylex" for p in resources), "Keyboard lexicon missing"

    signing = f'CODE_SIGN_STYLE = Automatic; CODE_SIGN_ENTITLEMENTS = "{app}.entitlements";'
    settings = f'''
        {signing}
        PRODUCT_BUNDLE_IDENTIFIER = "{config['bundleId']}.keyboard"; PRODUCT_NAME = "{product}";
        SDKROOT = iphoneos; SUPPORTED_PLATFORMS = "iphoneos iphonesimulator";
        IPHONEOS_DEPLOYMENT_TARGET = {config['deploymentTarget']}; TARGETED_DEVICE_FAMILY = 1;
        SWIFT_VERSION = 5.0; SWIFT_OPTIMIZATION_LEVEL = "-O";
        APPLICATION_EXTENSION_API_ONLY = YES; SKIP_INSTALL = YES;
        LD_RUNPATH_SEARCH_PATHS = "$(inherited) @executable_path/Frameworks @executable_path/../../Frameworks";
        GENERATE_INFOPLIST_FILE = YES; INFOPLIST_FILE = "Keyboard/Info.plist";
        INFOPLIST_KEY_CFBundleDisplayName = "Gray-IME";
        MARKETING_VERSION = {config['version']}; CURRENT_PROJECT_VERSION = {config.get('buildNumber', 1)};
'''
    entries.extend([
        f'{target_id} = {{isa = PBXNativeTarget; buildConfigurationList = {uid(29)}; buildPhases = ({uid(22)},{uid(23)},{uid(24)},); buildRules = (); dependencies = (); name = "{product}"; productName = "{product}"; productReference = {product_id}; productType = "com.apple.product-type.app-extension"; }};',
        f'{product_id} = {{isa = PBXFileReference; explicitFileType = "wrapper.app-extension"; path = "{product}.appex"; sourceTree = BUILT_PRODUCTS_DIR; }};',
        f'{uid(22)} = {{isa = PBXSourcesBuildPhase; buildActionMask = 2147483647; files = ({",".join(extension_shared + keyboard_builds)},); runOnlyForDeploymentPostprocessing = 0; }};',
        f'{uid(23)} = {{isa = PBXFrameworksBuildPhase; buildActionMask = 2147483647; files = (); runOnlyForDeploymentPostprocessing = 0; }};',
        f'{uid(24)} = {{isa = PBXResourcesBuildPhase; buildActionMask = 2147483647; files = ({",".join(keyboard_resources)},); runOnlyForDeploymentPostprocessing = 0; }};',
        f'{uid(25)} = {{isa = PBXBuildFile; fileRef = {product_id}; settings = {{ATTRIBUTES = (RemoveHeadersOnCopy,); }}; }};',
        f'{embed_id} = {{isa = PBXCopyFilesBuildPhase; buildActionMask = 2147483647; dstPath = ""; dstSubfolderSpec = 13; files = ({uid(25)},); name = "Embed App Extensions"; runOnlyForDeploymentPostprocessing = 0; }};',
        f'{uid(27)} = {{isa = PBXContainerItemProxy; containerPortal = {uid(1)}; proxyType = 1; remoteGlobalIDString = {target_id}; remoteInfo = "{product}"; }};',
        f'{dependency_id} = {{isa = PBXTargetDependency; target = {target_id}; targetProxy = {uid(27)}; }};',
        f'{uid(29)} = {{isa = XCConfigurationList; buildConfigurations = ({uid(30)},); defaultConfigurationIsVisible = 0; defaultConfigurationName = Release; }};',
        f'{uid(30)} = {{isa = XCBuildConfiguration; buildSettings = {{{settings}}}; name = Release; }};'
    ])
    return target_id, product_id, embed_id, dependency_id, signing
