// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "ViNextKit",
    platforms: [.iOS(.v15), .macOS(.v13), .tvOS(.v15)],
    products: [.library(name: "ViNextKit", targets: ["ViNextKit"])],
    targets: [
        .target(
            name: "CViNext",
            path: ".",
            sources: [
                "vinext_ios.c",
                "ios_tts_formant.c", "ios_audio_codec.c", "ios_net_url.c", "ios_net_tls.c", "ios_emit_backends.c",
                "ios_phantom_launcher.c", "ios_phantom_voice.c", "ios_phantom_media.c",
                "ios_phantom_device.c", "ios_phantom_language.c", "ios_mem_defrag.c",
                "ios_hdc.c", "ios_hdc_memory.c", "ios_kolmogorov_pager.c", "ios_seal_bitnet.c",
                "ios_bitnet.c", "ios_entropy.c", "ios_layout_flex.c", "ios_ntc.c", "ios_pino.c", "ios_sdf.c", "ios_sdf_wasm.c",
                "ios_sha3.c", "ios_caps_mtd_mfotl_tt.c", "ios_mfotl_media.c", "ios_crash_telemetry.c",
                "ios_omni_num.c", "ios_soma_interoception.c"
            ],
            publicHeadersPath: ".",
            cSettings: [.unsafeFlags(["-std=c11", "-O2", "-Wall", "-Wextra", "-Werror"])],
            linkerSettings: [.linkedLibrary("m")]
        ),
        .target(name: "ViNextKit", dependencies: ["CViNext"], path: ".", sources: ["ViNextKit.swift", "PhantomLauncher.swift"])
    ]
)
