import Foundation
import CommonCrypto
import Security

// Ported from dsh-ximalaya/lib/xmly.js (MIT). Only decodes an URL returned
// for a track that the current account is authorized to play.
enum XimalayaPlaybackCodec {
    private static let box: [UInt8] = [183, 174, 108, 16, 131, 159, 250, 5, 239, 110, 193, 202, 153, 137, 251, 176, 119, 150, 47, 204, 97, 237, 1, 71, 177, 42, 88, 218, 166, 82, 87, 94, 14, 195, 69, 127, 215, 240, 225, 197, 238, 142, 123, 44, 219, 50, 190, 29, 181, 186, 169, 98, 139, 185, 152, 13, 141, 76, 6, 157, 200, 132, 182, 49, 20, 116, 136, 43, 155, 194, 101, 231, 162, 242, 151, 213, 53, 60, 26, 134, 211, 56, 28, 223, 107, 161, 199, 15, 229, 61, 96, 41, 66, 158, 254, 21, 165, 253, 103, 89, 3, 168, 40, 246, 81, 95, 58, 31, 172, 78, 99, 45, 148, 187, 222, 124, 55, 203, 235, 64, 68, 149, 180, 35, 113, 207, 118, 111, 91, 38, 247, 214, 7, 212, 209, 189, 241, 18, 115, 173, 25, 236, 121, 249, 75, 57, 216, 10, 175, 112, 234, 164, 70, 206, 198, 255, 140, 230, 12, 32, 83, 46, 245, 0, 62, 227, 72, 191, 156, 138, 248, 114, 220, 90, 84, 170, 128, 19, 24, 122, 146, 80, 39, 37, 8, 34, 22, 11, 93, 130, 63, 154, 244, 160, 144, 79, 23, 133, 92, 54, 102, 210, 65, 67, 27, 196, 201, 106, 143, 52, 74, 100, 217, 179, 48, 233, 126, 117, 184, 226, 85, 171, 167, 86, 2, 147, 17, 135, 228, 252, 105, 30, 192, 129, 178, 120, 36, 145, 51, 163, 77, 205, 73, 4, 188, 125, 232, 33, 243, 109, 224, 104, 208, 221, 59, 9]
    private static let keyA: [UInt8] = [204, 53, 135, 197, 39, 73, 58, 160, 79, 24, 12, 83, 180, 250, 101, 60, 206, 30, 10, 227, 36, 95, 161, 16, 135, 150, 235, 116, 242, 116, 165, 171]
    private static let alphabet = Array("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ")
    private static let cipherKey = Array("y3hbnr8d4s2ztjbc".utf8)

    static func sign(time: Int64 = Int64(Date().timeIntervalSince1970 * 1000)) -> String? {
        guard time >= 0 else { return nil }
        var random = [UInt8](repeating: 0, count: 6)
        guard SecRandomCopyBytes(kSecRandomDefault, random.count, &random) == errSecSuccess else { return nil }
        let hex = random.map { String(format: "%02x", $0) }.joined()
        var number = UInt64(time)
        var digits = ""
        repeat {
            digits.insert(alphabet[Int(number % 62)], at: digits.startIndex)
            number /= 62
        } while number > 0
        let head = hex + String(repeating: "0", count: max(0, 8 - digits.count)) + digits + "0202"
        var crc: UInt32 = 0xffff_ffff
        for byte in head.utf8 {
            crc ^= UInt32(byte)
            for _ in 0..<8 { crc = (crc >> 1) ^ ((crc & 1) == 1 ? 0xedb8_8320 : 0) }
        }
        crc ^= 0xffff_ffff
        let input = Array((head + String(format: "%08x", crc)).utf8)
        var output = [UInt8](repeating: 0, count: input.count + kCCBlockSizeAES128)
        var used = 0
        let capacity = output.count
        let status = input.withUnsafeBytes { source in
            cipherKey.withUnsafeBytes { key in
                cipherKey.withUnsafeBytes { iv in
                    output.withUnsafeMutableBytes { target in
                        CCCrypt(CCOperation(kCCEncrypt), CCAlgorithm(kCCAlgorithmAES), CCOptions(kCCOptionPKCS7Padding),
                                key.baseAddress, kCCKeySizeAES128, iv.baseAddress, source.baseAddress,
                                input.count, target.baseAddress, capacity, &used)
                    }
                }
            }
        }
        guard status == kCCSuccess else { return nil }
        let token = Data(output.prefix(used)).base64EncodedString()
            .replacingOccurrences(of: "+", with: "-")
            .replacingOccurrences(of: "/", with: "_")
            .replacingOccurrences(of: "=", with: "")
        return "&&" + token + "_2"
    }

    static func decode(_ value: String) -> String? {
        if value.hasPrefix("https://") || value.hasPrefix("http://") { return value }
        var encoded = value.replacingOccurrences(of: "_", with: "/").replacingOccurrences(of: "-", with: "+")
        encoded += String(repeating: "=", count: (4 - encoded.count % 4) % 4)
        guard let bytes = Data(base64Encoded: encoded), bytes.count >= 16 else { return nil }
        let iv = Array(bytes.suffix(16))
        var payload = Array(bytes.dropLast(16)).map { box[Int($0)] }
        for i in payload.indices { payload[i] ^= iv[i % 16] }
        for i in payload.indices { payload[i] ^= keyA[i % 32] }
        return String(bytes: payload, encoding: .utf8)
    }
}
