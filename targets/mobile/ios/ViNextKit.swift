import Foundation
import CViNext

/// Swift wrapper around ViNext 6.0.0 Omega C11 core (iOS / macOS / tvOS).
/// Crash telemetry is strictly opt-in (optIn = false by default).
public enum ViNextKit {
    public static var version: String { String(cString: vinext_ios_version()) }

    public static func synthesizeTTS(_ text: String, f0Hz: Float = 138, speed: Float = 1.0) -> [Int16] {
        var buf = [Int16](repeating: 0, count: 16000 * 10)
        let n = text.withCString { cstr in
            buf.withUnsafeMutableBufferPointer { ptr in
                vinext_ios_tts(cstr, f0Hz, speed, ptr.baseAddress, ptr.count)
            }
        }
        return Array(buf.prefix(n))
    }

    public static func crashTelemetryJSON(optIn: Bool = false, detail: String) -> String? {
        guard optIn else { return nil }
        var out = [CChar](repeating: 0, count: 4096)
        let rc = detail.withCString { vinext_ios_crash_json(1, $0, &out, out.count) }
        return rc == 0 ? String(cString: out) : nil
    }
}
