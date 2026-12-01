import Foundation
import Security

enum Credentials {
    private static let service = "com.xnu.typetide"
    private static let cloudAPIKeyAccount = "cloud-api-key"
    /// 名词解释专用 Key（与翻译 Key 分开存放）
    private static let explainAPIKeyAccount = "explain-api-key"
    /// 解释联网搜索服务 Key
    private static let tavilyAPIKeyAccount = "tavily-api-key"
    private static let bochaAPIKeyAccount = "bocha-api-key"

    static func tavilyAPIKey() -> String { read(account: tavilyAPIKeyAccount) }
    @discardableResult
    static func saveTavilyAPIKey(_ value: String) -> Bool { save(value, account: tavilyAPIKeyAccount) }
    static func bochaAPIKey() -> String { read(account: bochaAPIKeyAccount) }
    @discardableResult
    static func saveBochaAPIKey(_ value: String) -> Bool { save(value, account: bochaAPIKeyAccount) }

    static func cloudAPIKey() -> String { read(account: cloudAPIKeyAccount) }

    @discardableResult
    static func saveCloudAPIKey(_ value: String) -> Bool { save(value, account: cloudAPIKeyAccount) }

    static func explainAPIKey() -> String { read(account: explainAPIKeyAccount) }

    @discardableResult
    static func saveExplainAPIKey(_ value: String) -> Bool { save(value, account: explainAPIKeyAccount) }

    private static func read(account: String) -> String {
        let query: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: account,
            kSecReturnData as String: true,
            kSecMatchLimit as String: kSecMatchLimitOne
        ]
        var result: CFTypeRef?
        guard SecItemCopyMatching(query as CFDictionary, &result) == errSecSuccess,
              let data = result as? Data else { return "" }
        return String(data: data, encoding: .utf8) ?? ""
    }

    private static func save(_ value: String, account: String) -> Bool {
        let base: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: account
        ]
        if value.isEmpty {
            let status = SecItemDelete(base as CFDictionary)
            return status == errSecSuccess || status == errSecItemNotFound
        }
        let data = Data(value.utf8)
        let updateStatus = SecItemUpdate(base as CFDictionary,
                                         [kSecValueData as String: data] as CFDictionary)
        if updateStatus == errSecSuccess { return true }
        guard updateStatus == errSecItemNotFound else { return false }
        var add = base
        add[kSecValueData as String] = data
        add[kSecAttrAccessible as String] = kSecAttrAccessibleAfterFirstUnlock
        return SecItemAdd(add as CFDictionary, nil) == errSecSuccess
    }
}
