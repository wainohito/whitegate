// swift-tools-version: 5.9
// Spike: how much can libproc tell about every process's sockets?
// See docs/macos-lite.md, "先に確かめること" 1.
import PackageDescription

let package = Package(
	name: "sockets",
	platforms: [.macOS(.v14)],
	targets: [
		.executableTarget(name: "sockspike", path: "Sources"),
	]
)
