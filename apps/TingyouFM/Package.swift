// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "TingyouCore",
    targets: [
        .target(name: "TingyouCore", path: "Sources/Models"),
        .testTarget(name: "TingyouCoreTests", dependencies: ["TingyouCore"], path: "Tests")
    ]
)
