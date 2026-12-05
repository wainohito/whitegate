// swift-tools-version: 5.9
// WhiteGate for macOS, the light version: see docs/macos-lite.md.
import PackageDescription

let package = Package(
	name: "WhiteGate",
	platforms: [.macOS(.v14)],
	products: [
		.executable(name: "whitegated", targets: ["whitegated"]),
		.executable(name: "whitegatectl", targets: ["whitegatectl"]),
	],
	targets: [
		// The private NetworkStatistics framework, through dlopen.
		.target(name: "CNStat", path: "Sources/CNStat",
			linkerSettings: [.linkedFramework("CoreFoundation")]),
		// What the daemon and the tools share: records, programs, the API.
		.target(name: "WGCore", dependencies: ["CNStat"], path: "Sources/WGCore",
			linkerSettings: [.linkedFramework("Security")]),
		.executableTarget(name: "whitegated", dependencies: ["WGCore"], path: "Sources/whitegated"),
		.executableTarget(name: "whitegatectl", dependencies: ["WGCore"], path: "Sources/whitegatectl"),
		.testTarget(name: "WGCoreTests", dependencies: ["WGCore"], path: "Tests/WGCoreTests"),
	]
)
