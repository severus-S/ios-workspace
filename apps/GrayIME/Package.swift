// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "GrayIME",
    platforms: [.macOS(.v13), .iOS(.v17)],
    products: [.library(name: "GrayIMECore", targets: ["GrayIMECore"])],
    targets: [
        .target(name: "GrayIMECore", path: "Core"),
        .testTarget(name: "GrayIMECoreTests", dependencies: ["GrayIMECore"], path: "Tests")
    ]
)
