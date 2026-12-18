import Foundation
import CViNext

/// ViNext v8.0 — Non-Invasive Phantom Launcher & Outdoor Co-Processor (iOS/macOS/tvOS).
/// Strictly sandbox-safe: it uses standard OS APIs and never accesses external app memory.
public struct PhantomLauncherConfig: Codable, Sendable {
    public let nonInvasive: Bool
    public let targetTempC: Double
    public let modemWindowMs: Int
    public let duckFloorGain: Float

    public init(targetTempC: Double = 41.0, modemWindowMs: Int = 2000, duckFloorGain: Float = 0.20) {
        self.nonInvasive = true
        self.targetTempC = targetTempC
        self.modemWindowMs = modemWindowMs
        self.duckFloorGain = duckFloorGain
    }
}

public enum PhantomDeviceClass: Int32, Sendable {
    case phone = 0
    case tablet
    case pcLaptop
    case androidTVBox
    case smartTV
    case handheldConsole
    case embeddedSmartDisplay
}

public enum PhantomInputType: Int32, Sendable {
    case touch = 0
    case mouse
    case keyboard
    case tvDpad
    case gamepad
}

public enum PhantomInputAction: Int32, Sendable {
    case move = 0
    case down
    case up
    case axis
}

public struct PhantomDeviceProfile: Sendable {
    public let gridColumns: Int
    public let minimumTargetPixels: Int
    public let safeInsetX: Int
    public let safeInsetY: Int
    public let prefersGrid: Bool
    public let prefersDpadFocus: Bool
    public let inputMask: Int
}

public struct PhantomInputEvent: Sendable {
    public let status: Int
    public let type: Int
    public let x: Int
    public let y: Int
    public let axisX: Int
    public let axisY: Int
    public let consumed: Bool
}

public struct PhantomLanguageRoute: Sendable {
    /// Language enum: VI, EN, JA, KO, ZH, AR, RU, ES are values 0 through 7.
    public let language: Int
    public let confidence: Float
    public let codepoints: Int
    public let decisiveScriptCodepoints: Int
    public let accepted: Bool
    /// Conformal p-value; zero means no calibration set was supplied.
    public let conformalPValue: Float
    public let conformalCandidates: Int
}

public enum PhantomLauncher {
    public static let isAntiCheatSafe = true
    public static var coreVersion: String { ViNextKit.version }

    /// JSON contract includes ABI, OS edition, launcher edition, and feature mask.
    public static var editionContract: String? {
        var buffer = [CChar](repeating: 0, count: 160)
        let rc = buffer.withUnsafeMutableBufferPointer { ptr -> Int32 in
            guard let base = ptr.baseAddress else { return -1 }
            return vinext_ios_phantom_contract(base, ptr.count)
        }
        return rc == 0 ? String(cString: buffer) : nil
    }

    public static func deviceProfile(_ device: PhantomDeviceClass,
                                     width: Int, height: Int) -> PhantomDeviceProfile? {
        guard (1...65_535).contains(width), (1...65_535).contains(height) else { return nil }
        var values = [Int32](repeating: 0, count: 7)
        let rc = values.withUnsafeMutableBufferPointer { ptr -> Int32 in
            guard let base = ptr.baseAddress else { return -1 }
            return vinext_ios_device_profile(device.rawValue, Int32(width), Int32(height), base)
        }
        guard rc == 0 else { return nil }
        return PhantomDeviceProfile(gridColumns: Int(values[0]),
                                    minimumTargetPixels: Int(values[1]),
                                    safeInsetX: Int(values[2]), safeInsetY: Int(values[3]),
                                    prefersGrid: values[4] != 0,
                                    prefersDpadFocus: values[5] != 0,
                                    inputMask: Int(values[6]))
    }

    public static func routeInput(_ device: PhantomDeviceClass,
                                  input: PhantomInputType,
                                  action: PhantomInputAction,
                                  code: UInt16 = 0,
                                  x: Int16 = 0, y: Int16 = 0,
                                  axisX: Int8 = 0, axisY: Int8 = 0) -> PhantomInputEvent? {
        var values = [Int32](repeating: 0, count: 7)
        let rc = values.withUnsafeMutableBufferPointer { ptr -> Int32 in
            guard let base = ptr.baseAddress else { return -1 }
            return vinext_ios_route_input(device.rawValue, input.rawValue, action.rawValue,
                                          Int32(code), Int32(x), Int32(y), Int32(axisX), Int32(axisY), base)
        }
        guard rc == 0 else { return nil }
        return PhantomInputEvent(status: Int(values[0]), type: Int(values[1]),
                                 x: Int(values[2]), y: Int(values[3]),
                                 axisX: Int(values[4]), axisY: Int(values[5]),
                                 consumed: values[6] != 0)
    }

    public static func languageRoute(_ text: String) -> PhantomLanguageRoute? {
        var values = [Int32](repeating: 0, count: 7)
        let rc = text.withCString { utf8 in
            values.withUnsafeMutableBufferPointer { ptr -> Int32 in
                guard let base = ptr.baseAddress else { return -1 }
                return vinext_ios_language_route(utf8, base)
            }
        }
        guard rc == 0 else { return nil }
        return PhantomLanguageRoute(language: Int(values[0]),
                                    confidence: Float(values[1]) / 1_000_000.0,
                                    codepoints: Int(values[2]),
                                    decisiveScriptCodepoints: Int(values[3]),
                                    accepted: values[4] != 0,
                                    conformalPValue: Float(values[5]) / 1_000_000.0,
                                    conformalCandidates: Int(values[6]))
    }
}
