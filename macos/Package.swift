// swift-tools-version: 5.9
// WhiteGate Lite, the light version for macOS: see docs/macos-lite.md.
import PackageDescription

let package = Package(
	name: "WhiteGate",
	platforms: [.macOS(.v14)],
	products: [
		.executable(name: "whitegated", targets: ["whitegated"]),
		.executable(name: "whitegatectl", targets: ["whitegatectl"]),
		.executable(name: "WhiteGate", targets: ["WhiteGate"]),
	],
	targets: [
		// The private NetworkStatistics framework, through dlopen.
		.target(name: "CNStat", path: "Sources/CNStat",
			linkerSettings: [.linkedFramework("CoreFoundation")]),
		// The names of the other ends, from DNS answers and TLS (libpcap).
		.target(name: "CNames", path: "Sources/CNames",
			linkerSettings: [.linkedLibrary("pcap")]),
		// What the daemon and the tools share: records, programs, the API.
		.target(name: "WGCore", dependencies: ["CNStat"], path: "Sources/WGCore",
			linkerSettings: [.linkedFramework("Security"), .linkedFramework("SystemConfiguration")]),
		.executableTarget(name: "whitegated", dependencies: ["WGCore", "CNames"], path: "Sources/whitegated"),
		.executableTarget(name: "whitegatectl", dependencies: ["WGCore"], path: "Sources/whitegatectl"),
		// The window (SwiftUI); `make app` puts it in "WhiteGate Lite.app".
		.executableTarget(name: "WhiteGate", dependencies: ["WGCore"], path: "Sources/WhiteGate"),
		.testTarget(name: "WGCoreTests", dependencies: ["WGCore", "CNames"], path: "Tests/WGCoreTests"),
	]
)
