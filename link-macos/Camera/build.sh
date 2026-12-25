#!/bin/sh
# Build and sign "Wrappy Camera Test.app", which contains the camera, for this Mac.
#
# Syntax: WRAPPY_TEAM=<Apple team> link-macos/Camera/build.sh
#
# The team must be a paid one: the others can not sign a system extension. Xcode creates what is missing in its
# account. The app must then be in /Applications. Without a team, it is only compiled.
#
# WRAPPY_LINK_TEAM is the team which signs Wrappy Link, if it is another one: the camera only accepts its pictures.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
OUT="$ROOT/build/camera"
mkdir -p "$OUT/Try.xcodeproj"
# macOS only replaces an installed camera by one with another version
python3 -I - "$ROOT" "$(date +%s)" "${WRAPPY_LINK_TEAM:-}" > "$OUT/Try.xcodeproj/project.pbxproj" <<'PY'
import sys

root, version, link_team = sys.argv[1:]
camera, sources = f"{root}/link-macos/Camera", f"{root}/link-macos/Sources"
FILES = {
    "app": [f"{camera}/Try/{n}.swift" for n in ("TryApp", "Installer", "PhoneCamera")]
           + [f"{sources}/{n}.swift" for n in ("Identity", "Connection", "Cable", "Webcam", "Framing")],
    "extension": [f"{camera}/Extension/{n}.swift" for n in ("main", "IdlePicture", "Signature")],
    "resources": [f"{root}/app/data/wrappy.png"],
}
ids, objects = {}, []


def ref(name):
    return ids.setdefault(name, f"{len(ids) + 1:024X}")


def add(name, isa, /, **values):
    def text(value):
        if isinstance(value, (list, tuple)):
            return "(" + ", ".join(value) + ")"
        if isinstance(value, dict):
            return "{" + " ".join(f"{k} = {text(v)};" for k, v in value.items()) + "}"
        return value if value in ids.values() else f'"{value}"'
    objects.append(f"{ref(name)} = {{isa = {isa}; " + " ".join(f"{k} = {text(v)};" for k, v in values.items()) + "};")
    return ref(name)


for part, files in FILES.items():
    for file in files:
        add(f"file {file}", "PBXFileReference", path=file, sourceTree="<absolute>",
            lastKnownFileType="image.png" if file.endswith("png") else "sourcecode.swift")
        add(f"build {file}", "PBXBuildFile", fileRef=ref(f"file {file}"))
    add(f"phase {part}", "PBXResourcesBuildPhase" if part == "resources" else "PBXSourcesBuildPhase",
        files=[ref(f"build {file}") for file in files])
add("app product", "PBXFileReference", explicitFileType="wrapper.application", path="Wrappy Camera Test.app",
    sourceTree="BUILT_PRODUCTS_DIR")
add("extension product", "PBXFileReference", explicitFileType="wrapper.system-extension",
    path="com.wrappy.link.cameratest.camera.systemextension", sourceTree="BUILT_PRODUCTS_DIR")
add("embedded", "PBXBuildFile", fileRef=ref("extension product"))
add("phase embed", "PBXCopyFilesBuildPhase", dstPath="$(SYSTEM_EXTENSIONS_FOLDER_PATH)", dstSubfolderSpec="16",
    files=[ref("embedded")])
add("group", "PBXGroup", sourceTree="<group>", children=[ref(f"file {f}") for files in FILES.values() for f in files]
    + [ref("app product"), ref("extension product")])


def settings(name, /, **values):
    add(f"release {name}", "XCBuildConfiguration", name="Release", buildSettings=values)
    return add(f"settings {name}", "XCConfigurationList", buildConfigurations=[ref(f"release {name}")],
               defaultConfigurationName="Release")


settings("project", SDKROOT="macosx", MACOSX_DEPLOYMENT_TARGET="15.0", SWIFT_VERSION="5.0", CODE_SIGN_STYLE="Automatic",
         CODE_SIGN_IDENTITY="Apple Development", SWIFT_OPTIMIZATION_LEVEL="-O", CURRENT_PROJECT_VERSION=version,
         MARKETING_VERSION="1.0")
settings("app", PRODUCT_NAME="Wrappy Camera Test", PRODUCT_BUNDLE_IDENTIFIER="com.wrappy.link.cameratest",
         GENERATE_INFOPLIST_FILE="YES", CODE_SIGN_ENTITLEMENTS=f"{camera}/Try/Try.entitlements",
         INFOPLIST_KEY_NSCameraUsageDescription="Shows Wrappy Camera, to check it.",
         INFOPLIST_KEY_NSLocalNetworkUsageDescription="Connects to the phone you paired, on your local network.")
settings("extension", PRODUCT_NAME="$(PRODUCT_BUNDLE_IDENTIFIER)", SKIP_INSTALL="YES",
         PRODUCT_BUNDLE_IDENTIFIER="com.wrappy.link.cameratest.camera", INFOPLIST_FILE=f"{camera}/Extension/Info.plist",
         WRAPPY_LINK_TEAM=link_team,
         CODE_SIGN_ENTITLEMENTS=f"{camera}/Extension/Extension.entitlements")
add("proxy", "PBXContainerItemProxy", containerPortal=ref("project"), proxyType="1",
    remoteGlobalIDString=ref("extension"), remoteInfo="Camera")
add("dependency", "PBXTargetDependency", target=ref("extension"), targetProxy=ref("proxy"))
add("app", "PBXNativeTarget", name="Try", productName="Try", productType="com.apple.product-type.application",
    productReference=ref("app product"), buildConfigurationList=ref("settings app"), buildRules=[],
    buildPhases=[ref("phase app"), ref("phase embed")], dependencies=[ref("dependency")])
add("extension", "PBXNativeTarget", name="Camera", productName="Camera",
    productType="com.apple.product-type.system-extension", productReference=ref("extension product"),
    buildConfigurationList=ref("settings extension"), buildRules=[],
    buildPhases=[ref("phase extension"), ref("phase resources")], dependencies=[])
add("project", "PBXProject", buildConfigurationList=ref("settings project"), mainGroup=ref("group"),
    targets=[ref("app"), ref("extension")], compatibilityVersion="Xcode 14.0", developmentRegion="en",
    knownRegions=["en", "Base"])
print("// !$*UTF8*$!\n{archiveVersion = 1; classes = {}; objectVersion = 56; objects = {\n" + "\n".join(objects)
      + f"\n}}; rootObject = {ref('project')}; }}")
PY
if [ -n "${WRAPPY_TEAM:-}" ]; then
    set -- DEVELOPMENT_TEAM="$WRAPPY_TEAM" -allowProvisioningUpdates -allowProvisioningDeviceRegistration
else
    set -- CODE_SIGNING_ALLOWED=NO
fi
if ! xcodebuild -project "$OUT/Try.xcodeproj" -scheme Try -configuration Release \
        -destination "platform=macOS,arch=$(uname -m)" -derivedDataPath "$OUT/work" "$@" build > "$OUT/build.log" 2>&1; then
    grep -E 'error:' "$OUT/build.log" | sort -u >&2
    exit 1
fi
printf '%s\n' "$OUT/work/Build/Products/Release/Wrappy Camera Test.app"
