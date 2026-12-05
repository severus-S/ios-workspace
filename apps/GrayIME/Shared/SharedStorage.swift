import Foundation
import Security

struct SharedStorage {
    enum Failure: LocalizedError {
        case missingGroup
        case lockedKeychain(OSStatus)

        var errorDescription: String? {
            switch self {
            case .missingGroup: return "共享容器不可用，请检查主应用和键盘的 App Groups 签名。"
            case .lockedKeychain(let status):
                if status == errSecMissingEntitlement {
                    return "签名缺少 Gray-IME 共享组权限（\(status)）。请检查主应用与键盘扩展的 App Groups 描述文件。"
                }
                if status == errSecInteractionNotAllowed {
                    return "钥匙串暂不可用（\(status)）。请先解锁设备，再打开 Gray-IME。"
                }
                return "共享钥匙串访问失败（\(status)）。请检查签名和设备状态。"
            }
        }
    }

    static let appGroup = "group.com.sjx13.ios.grayime"
    private let keychainIdentifier = "com.sjx13.ios.grayime.api"
    private let keychainAccount = "default"
    private var url: URL? {
        FileManager.default.containerURL(forSecurityApplicationGroupIdentifier: Self.appGroup)?
            .appendingPathComponent("ranking.json")
    }

    func load() -> RankingConfiguration {
        guard let url, let data = try? Data(contentsOf: url),
              let settings = try? JSONDecoder().decode(RankingConfiguration.self, from: data) else {
            return RankingConfiguration()
        }
        return settings.validated
    }

    func save(_ settings: RankingConfiguration) throws {
        guard let url else { throw Failure.missingGroup }
        try JSONEncoder().encode(settings.validated).write(to: url, options: [.atomic, .completeFileProtectionUntilFirstUserAuthentication])
    }

    func readKey() throws -> String {
        var query = keychainQuery()
        query[kSecReturnData as String] = true
        query[kSecMatchLimit as String] = kSecMatchLimitOne
        var output: CFTypeRef?
        let status = SecItemCopyMatching(query as CFDictionary, &output)
        if status == errSecItemNotFound { return "" }
        guard status == errSecSuccess, let data = output as? Data else { throw Failure.lockedKeychain(status) }
        return String(decoding: data, as: UTF8.self)
    }

    func saveKey(_ key: String) throws {
        let query = keychainQuery()
        if key.isEmpty {
            let status = SecItemDelete(query as CFDictionary)
            guard status == errSecSuccess || status == errSecItemNotFound else { throw Failure.lockedKeychain(status) }
            return
        }
        let data = Data(key.utf8)
        let update = [kSecValueData as String: data]
        let status = SecItemUpdate(query as CFDictionary, update as CFDictionary)
        if status == errSecItemNotFound {
            var item = query
            item[kSecValueData as String] = data
            item[kSecAttrAccessible as String] = kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly
            let added = SecItemAdd(item as CFDictionary, nil)
            guard added == errSecSuccess else { throw Failure.lockedKeychain(added) }
        } else if status != errSecSuccess {
            throw Failure.lockedKeychain(status)
        }
    }

    func reset() throws {
        guard let url else { throw Failure.missingGroup }
        if FileManager.default.fileExists(atPath: url.path) { try FileManager.default.removeItem(at: url) }
        try saveKey("")
    }

    private func keychainQuery() -> [String: Any] {
        return [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: keychainIdentifier,
            kSecAttrAccount as String: keychainAccount,
            kSecAttrAccessGroup as String: Self.appGroup
        ]
    }
}
