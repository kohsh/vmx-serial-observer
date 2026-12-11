// swift-tools-version: 6.2
//
// The VSO menu bar app for macOS. It binds to the C++ AppCore through
// Swift's C++ interop. Build the C++ side first:
//
//   cmake --preset macos-app && cmake --build --preset macos-app
//
// which puts libvso_app_core.dylib and its headers in build/macos-app/app_sdk
// (override with the VSO_APP_SDK environment variable). Then `swift build`,
// `swift test`, or tools/macos/build_app.sh for the signed .app bundle.

import Foundation
import PackageDescription

let packageDir = URL(fileURLWithPath: #filePath).deletingLastPathComponent().path
let sdkDir =
    Context.environment["VSO_APP_SDK"]
    ?? URL(fileURLWithPath: packageDir + "/../../build/macos-app/app_sdk").standardized.path

let cxxInterop: [SwiftSetting] = [
    .interoperabilityMode(.Cxx),
    .unsafeFlags(["-Xcc", "-I\(sdkDir)/include"]),
]
let sdkLink: [LinkerSetting] = [
    .unsafeFlags(["-L\(sdkDir)/lib", "-lvso_app_core", "-Xlinker", "-rpath", "-Xlinker", "\(sdkDir)/lib"])
]

// The Command Line Tools keep swift-testing's macro plugin in a folder
// SwiftPM does not search; Xcode's toolchain needs no help.
let cltTestingPlugins = "/Library/Developer/CommandLineTools/usr/lib/swift/host/plugins/testing"
let testingSettings: [SwiftSetting] =
    FileManager.default.fileExists(atPath: cltTestingPlugins)
    ? [.unsafeFlags(["-plugin-path", cltTestingPlugins])] : []

let package = Package(
    name: "VsoMenuBar",
    platforms: [.macOS("26.0")],
    products: [
        .executable(name: "VsoMenuBar", targets: ["VsoMenuBar"])
    ],
    targets: [
        // The C++ module Swift imports: AppCore.h and small helpers.
        .target(
            name: "CVsoAppCore",
            cxxSettings: [.unsafeFlags(["-I\(sdkDir)/include"])],
            linkerSettings: sdkLink
        ),
        // Swift-side model over AppCore: plain Swift types, @Observable.
        .target(
            name: "VsoKit",
            dependencies: ["CVsoAppCore"],
            swiftSettings: cxxInterop
        ),
        .executableTarget(
            name: "VsoMenuBar",
            dependencies: ["VsoKit"],
            swiftSettings: cxxInterop
        ),
        .testTarget(
            name: "VsoKitTests",
            dependencies: ["VsoKit"],
            swiftSettings: cxxInterop + testingSettings
        ),
    ],
    cxxLanguageStandard: .cxx20
)
