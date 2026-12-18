// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "ViNextKit",
    platforms: [.iOS(.v15), .macOS(.v13), .tvOS(.v15)],
    products: [.library(name: "ViNextKit", targets: ["ViNextKit"])],
    targets: [
        .target(name: "CViNext", path: ".", sources: ["vinext_ios.c"], publicHeadersPath: ".", cSettings: [.unsafeFlags(["-std=c11", "-O2"])]),
        .target(name: "ViNextKit", dependencies: ["CViNext"], path: ".", sources: ["ViNextKit.swift", "PhantomLauncher.swift"])
    ]
)
